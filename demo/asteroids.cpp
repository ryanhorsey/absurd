// Absurd Engine demo — ASTEROIDS
//
// This is the engine's proof of life: a complete, playable game in one file.
// It exercises every subsystem — ECS views, all rasterizer primitives, the
// bitmap font, edge-triggered input, deterministic RNG, and headless
// screenshot capture.
//
// Controls:  Left/Right (or A/D) rotate · Up (or W) thrust · Space fire
//            Enter start/restart · Escape quit
//
// Headless:  ./asteroids --headless --frames 300 --shot-every 60 --shot-dir build
//            Runs the simulation with an autopilot bot (so frames show real
//            gameplay) and dumps numbered PNGs. Deterministic: same flags,
//            same images.
//
// Architecture notes for readers:
//  * Components are plain structs; ALL behavior lives in the update systems.
//  * Systems are just private methods called in a fixed order from update().
//    Absurd doesn't impose a scheduler — explicit call order in your own code
//    is simpler and more debuggable than a framework deciding for you.
//  * render() never mutates game state (the engine's loop contract); the
//    only state it reads beyond components is for HUD text.
#include "../engine/absurd.h"

#include <cstdlib>
#include <cstring>
#include <cstdio>

using namespace absurd;

// ── Components ──────────────────────────────────────────────────────────────
struct Transform {
    Vec2 pos;
    f32 rot = 0; // radians; 0 points +x, grows clockwise on screen (y-down)
};

struct Physics {
    Vec2 vel;
    f32 angular = 0; // rad/s
    f32 drag = 0;    // fraction of velocity shed per second
};

struct Collider {
    f32 radius = 0;
};

struct Ship {
    f32 cooldown = 0; // seconds until next shot allowed
    f32 invuln = 0;   // post-respawn grace period
};

struct Asteroid {
    i32 tier = 3;       // 3 = big, splits down to 1
    Vec2 shape[12];     // lumpy outline, local space
    i32 npts = 0;
};

struct Bullet {
    f32 ttl = 0;
};

struct Particle {
    f32 ttl = 0, ttl0 = 1;
    Color color;
};

// ── Tuning constants ────────────────────────────────────────────────────────
namespace tune {
constexpr f32 SHIP_TURN = 4.2f;        // rad/s
constexpr f32 SHIP_THRUST = 220.0f;    // px/s²
constexpr f32 SHIP_DRAG = 0.6f;
constexpr f32 SHIP_RADIUS = 7.0f;
constexpr f32 FIRE_COOLDOWN = 0.22f;
constexpr f32 BULLET_SPEED = 380.0f;
constexpr f32 BULLET_TTL = 1.1f;
constexpr f32 INVULN_TIME = 2.5f;
constexpr i32 START_LIVES = 3;
constexpr f32 ASTEROID_BASE_RADIUS = 9.0f; // * tier
} // namespace tune

class AsteroidsGame final : public Game {
public:
    struct Options {
        i64 shot_every = 0;        // dump a PNG every N frames (0 = off)
        const char* shot_dir = ".";
        bool autopilot = false;
    };

    explicit AsteroidsGame(Options opts) : opts_(opts), rng_(20260610) {}

    void init(Engine& engine) override {
        w_ = (f32)engine.framebuffer().width();
        h_ = (f32)engine.framebuffer().height();

        // Static starfield, generated once from a fixed seed.
        Rng star_rng(1337);
        for (auto& s : stars_) {
            s.pos = {star_rng.range(0, w_), star_rng.range(0, h_)};
            s.brightness = (u8)star_rng.range_i32(60, 180);
        }

        if (opts_.autopilot) start_game();
        else state_ = State::Title;
    }

    void update(Engine& engine, f32 dt) override {
        const Input& in = engine.input();
        if (in.was_pressed(Key::Escape)) engine.quit();

        switch (state_) {
            case State::Title:
            case State::GameOver:
                if (in.was_pressed(Key::Enter)) start_game();
                break;
            case State::Playing:
                sys_ship_control(in, dt);
                break;
        }

        // Simulation systems run in every state so the title screen has
        // drifting asteroids behind the logo.
        sys_physics(dt);
        sys_wrap();
        sys_lifetimes(dt);
        if (state_ == State::Playing) {
            sys_collisions();
            sys_wave_spawner();
        } else if (reg_.alive_count() == 0) {
            spawn_wave(4); // title screen backdrop
        }
        time_ += dt;
    }

    void render(Engine& engine, Framebuffer& fb, f32) override {
        fb.clear({8, 8, 16}); // near-black space blue

        for (const auto& s : stars_)
            fb.set((i32)s.pos.x, (i32)s.pos.y, {s.brightness, s.brightness, (u8)min(255, s.brightness + 30)});

        draw_particles(fb);
        draw_asteroids(fb);
        draw_bullets(fb);
        if (state_ == State::Playing) draw_ship(fb);
        draw_hud(fb);

        if (opts_.shot_every > 0 && engine.frame() % (u64)opts_.shot_every == 0) {
            char path[512];
            std::snprintf(path, sizeof(path), "%s/frame_%04llu.png", opts_.shot_dir,
                          (unsigned long long)engine.frame());
            image::write_png(path, fb);
        }
    }

private:
    enum class State { Title, Playing, GameOver };

    struct Star { Vec2 pos; u8 brightness; };

    // ── game flow ───────────────────────────────────────────────────────────
    void start_game() {
        // Clear the world by destroying everything.
        reg_.view<Transform>([&](Entity e, Transform&) { reg_.destroy(e); });
        state_ = State::Playing;
        score_ = 0;
        lives_ = tune::START_LIVES;
        wave_ = 0;
        spawn_ship();
    }

    void spawn_ship() {
        ship_ = reg_.create();
        reg_.add<Transform>(ship_, {{w_ / 2, h_ / 2}, -PI / 2});
        reg_.add<Physics>(ship_, {{0, 0}, 0, tune::SHIP_DRAG});
        reg_.add<Collider>(ship_, {tune::SHIP_RADIUS});
        reg_.add<Ship>(ship_, {0, tune::INVULN_TIME});
    }

    void spawn_wave(i32 count) {
        wave_++;
        for (i32 i = 0; i < count; i++) {
            // Spawn on the screen edge so nothing materializes on the ship.
            Vec2 pos = rng_.next_f32() < 0.5f
                           ? Vec2{rng_.range(0, w_), rng_.next_f32() < 0.5f ? 0.0f : h_}
                           : Vec2{rng_.next_f32() < 0.5f ? 0.0f : w_, rng_.range(0, h_)};
            spawn_asteroid(pos, 3);
        }
    }

    void spawn_asteroid(Vec2 pos, i32 tier) {
        Entity e = reg_.create();
        f32 radius = tune::ASTEROID_BASE_RADIUS * (f32)tier;
        reg_.add<Transform>(e, {pos, rng_.range(0, TWO_PI)});
        f32 speed = rng_.range(25, 60) * (4.0f - (f32)tier) * 0.6f; // small = fast
        reg_.add<Physics>(e, {rng_.unit_vec() * speed, rng_.range(-1.2f, 1.2f), 0});
        reg_.add<Collider>(e, {radius * 0.85f}); // forgiving hitbox

        // Lumpy outline: points around a circle at randomized radii. Stored
        // in local space; render rotates+translates per frame.
        Asteroid a;
        a.tier = tier;
        a.npts = rng_.range_i32(8, 11);
        for (i32 i = 0; i < a.npts; i++) {
            f32 angle = TWO_PI * (f32)i / (f32)a.npts;
            a.shape[i] = Vec2::from_angle(angle) * radius * rng_.range(0.72f, 1.18f);
        }
        reg_.add<Asteroid>(e, a);
    }

    void spawn_explosion(Vec2 pos, Color color, i32 count, f32 oomph) {
        for (i32 i = 0; i < count; i++) {
            Entity e = reg_.create();
            reg_.add<Transform>(e, {pos, 0});
            reg_.add<Physics>(e, {rng_.unit_vec() * rng_.range(20, 90) * oomph, 0, 1.5f});
            f32 ttl = rng_.range(0.25f, 0.9f);
            reg_.add<Particle>(e, {ttl, ttl, color});
        }
    }

    void fire_bullet(const Transform& ship_t, const Physics& ship_p) {
        Entity e = reg_.create();
        Vec2 dir = Vec2::from_angle(ship_t.rot);
        reg_.add<Transform>(e, {ship_t.pos + dir * 10.0f, ship_t.rot});
        // Bullets inherit ship velocity — classic Asteroids feel.
        reg_.add<Physics>(e, {ship_p.vel + dir * tune::BULLET_SPEED, 0, 0});
        reg_.add<Collider>(e, {2.0f});
        reg_.add<Bullet>(e, {tune::BULLET_TTL});
    }

    // ── systems (run in this order from update) ─────────────────────────────
    void sys_ship_control(const Input& in, f32 dt) {
        if (!reg_.is_alive(ship_)) return;
        auto& t = reg_.get<Transform>(ship_);
        auto& p = reg_.get<Physics>(ship_);
        auto& s = reg_.get<Ship>(ship_);

        bool left = in.is_down(Key::Left) || in.is_down(Key::A);
        bool right = in.is_down(Key::Right) || in.is_down(Key::D);
        bool thrust = in.is_down(Key::Up) || in.is_down(Key::W);
        bool fire = in.is_down(Key::Space);

        if (opts_.autopilot) {
            // Deterministic bot for headless captures: spin, burst thrust,
            // fire on cooldown. Dumb but produces lively screenshots.
            left = false; right = true;
            thrust = std::fmod(time_, 1.6f) < 0.7f;
            fire = true;
        }

        if (left) t.rot -= tune::SHIP_TURN * dt;
        if (right) t.rot += tune::SHIP_TURN * dt;
        if (thrust) {
            p.vel += Vec2::from_angle(t.rot) * tune::SHIP_THRUST * dt;
            thrusting_ = true;
            // Exhaust particles stream opposite the nose.
            if (rng_.next_f32() < 0.55f) {
                Entity e = reg_.create();
                Vec2 back = t.pos - Vec2::from_angle(t.rot) * 8.0f;
                reg_.add<Transform>(e, {back, 0});
                reg_.add<Physics>(e, {-Vec2::from_angle(t.rot + rng_.range(-0.4f, 0.4f)) * 70.0f, 0, 2.0f});
                reg_.add<Particle>(e, {0.35f, 0.35f, colors::ORANGE});
            }
        } else {
            thrusting_ = false;
        }

        s.cooldown -= dt;
        s.invuln = max(0.0f, s.invuln - dt);
        if (fire && s.cooldown <= 0) {
            fire_bullet(t, p);
            s.cooldown = tune::FIRE_COOLDOWN;
        }
    }

    void sys_physics(f32 dt) {
        reg_.view<Transform, Physics>([&](Entity, Transform& t, Physics& p) {
            t.pos += p.vel * dt;
            t.rot += p.angular * dt;
            if (p.drag > 0) p.vel *= max(0.0f, 1.0f - p.drag * dt);
        });
    }

    void sys_wrap() {
        // Everything wraps with a margin so shapes fully exit before
        // reappearing on the other side.
        constexpr f32 M = 24;
        reg_.view<Transform>([&](Entity, Transform& t) {
            t.pos.x = wrap(t.pos.x + M, w_ + 2 * M) - M;
            t.pos.y = wrap(t.pos.y + M, h_ + 2 * M) - M;
        });
    }

    void sys_lifetimes(f32 dt) {
        reg_.view<Bullet>([&](Entity e, Bullet& b) {
            b.ttl -= dt;
            if (b.ttl <= 0) reg_.destroy(e);
        });
        reg_.view<Particle>([&](Entity e, Particle& p) {
            p.ttl -= dt;
            if (p.ttl <= 0) reg_.destroy(e);
        });
    }

    void sys_collisions() {
        // Bullets vs asteroids. O(bullets * asteroids) brute force: with
        // tens of each, a spatial structure would be pure overhead. The
        // nested-view pattern relies on the ECS's snapshot iteration to
        // stay safe while we destroy entities mid-loop.
        reg_.view<Bullet, Transform, Collider>([&](Entity be, Bullet&, Transform& bt, Collider& bc) {
            reg_.view<Asteroid, Transform, Collider>([&](Entity ae, Asteroid& a, Transform& at, Collider& ac) {
                if (!reg_.is_alive(be) || !reg_.is_alive(ae)) return;
                if (!circles_overlap(bt.pos, bc.radius, at.pos, ac.radius)) return;

                score_ += 50 * (4 - a.tier); // small rocks pay more
                spawn_explosion(at.pos, colors::GRAY, 8 + 4 * a.tier, (f32)a.tier * 0.6f);
                if (a.tier > 1)
                    for (i32 i = 0; i < 2; i++)
                        spawn_asteroid(at.pos + rng_.unit_vec() * 6.0f, a.tier - 1);
                reg_.destroy(ae);
                reg_.destroy(be);
            });
        });

        // Ship vs asteroids.
        if (!reg_.is_alive(ship_)) return;
        auto& st = reg_.get<Transform>(ship_);
        auto& sc = reg_.get<Collider>(ship_);
        if (reg_.get<Ship>(ship_).invuln > 0) return;

        bool dead = false;
        reg_.view<Asteroid, Transform, Collider>([&](Entity, Asteroid&, Transform& at, Collider& ac) {
            if (!dead && circles_overlap(st.pos, sc.radius, at.pos, ac.radius)) dead = true;
        });
        if (!dead) return;

        spawn_explosion(st.pos, colors::CYAN, 30, 1.2f);
        reg_.destroy(ship_);
        lives_--;
        if (lives_ > 0) spawn_ship();
        else state_ = State::GameOver;
    }

    void sys_wave_spawner() {
        i32 asteroids = 0;
        reg_.view<Asteroid>([&](Entity, Asteroid&) { asteroids++; });
        if (asteroids == 0) spawn_wave(3 + wave_);
    }

    // ── rendering ───────────────────────────────────────────────────────────
    void draw_ship(Framebuffer& fb) {
        if (!reg_.is_alive(ship_)) return;
        auto& t = reg_.get<Transform>(ship_);
        auto& s = reg_.get<Ship>(ship_);

        // Blink while invulnerable: skip drawing on alternating ticks.
        if (s.invuln > 0 && std::fmod(s.invuln, 0.25f) < 0.12f) return;

        // Classic dart: nose, two wings, notched tail (local space, +x = nose).
        Vec2 local[4] = {{11, 0}, {-7, 7}, {-4, 0}, {-7, -7}};
        Vec2 world[4];
        for (i32 i = 0; i < 4; i++) world[i] = t.pos + local[i].rotated(t.rot);
        raster::polyline(fb, world, 4, colors::WHITE, true);

        if (thrusting_) {
            Vec2 flame[3] = {{-5, 3}, {(f32)(-11 - 3 * std::sin(time_ * 40)), 0}, {-5, -3}};
            Vec2 fw[3];
            for (i32 i = 0; i < 3; i++) fw[i] = t.pos + flame[i].rotated(t.rot);
            raster::polyline(fb, fw, 3, colors::ORANGE, false);
        }
    }

    void draw_asteroids(Framebuffer& fb) {
        reg_.view<Asteroid, Transform>([&](Entity, Asteroid& a, Transform& t) {
            Vec2 world[12];
            for (i32 i = 0; i < a.npts; i++) world[i] = t.pos + a.shape[i].rotated(t.rot);
            raster::polyline(fb, world, (usize)a.npts, {170, 160, 150}, true);
        });
    }

    void draw_bullets(Framebuffer& fb) {
        reg_.view<Bullet, Transform>([&](Entity, Bullet&, Transform& t) {
            raster::circle_fill(fb, t.pos, 1.5f, colors::YELLOW);
        });
    }

    void draw_particles(Framebuffer& fb) {
        reg_.view<Particle, Transform>([&](Entity, Particle& p, Transform& t) {
            // Fade by scaling brightness with remaining life.
            fb.set((i32)t.pos.x, (i32)t.pos.y, p.color.scaled(p.ttl / p.ttl0));
        });
    }

    void draw_hud(Framebuffer& fb) {
        char buf[64];

        switch (state_) {
            case State::Playing: {
                std::snprintf(buf, sizeof(buf), "SCORE %d", score_);
                font::draw_text(fb, {8, 8}, buf, colors::WHITE, 2);
                // Lives as little ship glyphs.
                for (i32 i = 0; i < lives_; i++) {
                    Vec2 base{w_ - 18.0f - 16.0f * (f32)i, 14};
                    Vec2 pts[4] = {{0, -7}, {5, 5}, {0, 2}, {-5, 5}};
                    Vec2 world[4];
                    for (i32 j = 0; j < 4; j++) world[j] = base + pts[j];
                    raster::polyline(fb, world, 4, colors::WHITE, true);
                }
                break;
            }
            case State::Title: {
                center_text(fb, "ABSURD", h_ / 2 - 64, colors::CYAN, 6);
                center_text(fb, "A S T E R O I D S", h_ / 2 - 8, colors::WHITE, 2);
                if (std::fmod(time_, 1.0f) < 0.6f)
                    center_text(fb, "PRESS ENTER TO START", h_ / 2 + 40, colors::GRAY, 1);
                center_text(fb, "ARROWS/WASD MOVE - SPACE FIRE - ESC QUIT", h_ - 24,
                            {90, 90, 110}, 1);
                break;
            }
            case State::GameOver: {
                center_text(fb, "GAME OVER", h_ / 2 - 30, colors::RED, 4);
                std::snprintf(buf, sizeof(buf), "FINAL SCORE %d", score_);
                center_text(fb, buf, h_ / 2 + 12, colors::WHITE, 2);
                if (std::fmod(time_, 1.0f) < 0.6f)
                    center_text(fb, "PRESS ENTER TO RETRY", h_ / 2 + 40, colors::GRAY, 1);
                break;
            }
        }
    }

    void center_text(Framebuffer& fb, const char* text, f32 y, Color c, i32 scale) {
        f32 x = (w_ - (f32)font::measure(text, scale)) / 2;
        font::draw_text(fb, {x, y}, text, c, scale);
    }

    // ── state ───────────────────────────────────────────────────────────────
    Options opts_;
    Registry reg_;
    Rng rng_;
    Entity ship_ = NULL_ENTITY;
    State state_ = State::Title;
    Star stars_[90];
    f32 w_ = 0, h_ = 0;
    f32 time_ = 0;
    i32 score_ = 0, lives_ = 0, wave_ = 0;
    bool thrusting_ = false;
};

// ── entry point / CLI ───────────────────────────────────────────────────────
int main(int argc, char** argv) {
    EngineConfig cfg;
    cfg.platform.title = "Absurd — Asteroids";
    cfg.platform.width = 640;
    cfg.platform.height = 360;
    cfg.platform.window_scale = 2;

    AsteroidsGame::Options opts;

    for (int i = 1; i < argc; i++) {
        if (!std::strcmp(argv[i], "--headless")) {
            cfg.platform.headless = true;
            opts.autopilot = true;
        } else if (!std::strcmp(argv[i], "--sdl")) {
            cfg.platform.use_sdl = true;
        } else if (!std::strcmp(argv[i], "--title")) {
            opts.autopilot = false; // stay on the title screen (after --headless)
        } else if (!std::strcmp(argv[i], "--frames") && i + 1 < argc) {
            cfg.max_frames = std::atoll(argv[++i]);
        } else if (!std::strcmp(argv[i], "--shot-every") && i + 1 < argc) {
            opts.shot_every = std::atoll(argv[++i]);
        } else if (!std::strcmp(argv[i], "--shot-dir") && i + 1 < argc) {
            opts.shot_dir = argv[++i];
        } else if (!std::strcmp(argv[i], "--verbose")) {
            absurd::log::set_level(LogLevel::Debug);
        } else {
            std::fprintf(stderr,
                         "usage: %s [--headless] [--sdl] [--frames N] "
                         "[--shot-every N] [--shot-dir DIR] [--verbose]\n",
                         argv[0]);
            return 2;
        }
    }

    Engine engine(cfg);
    AsteroidsGame game(opts);
    return engine.run(game);
}
