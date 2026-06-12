// Absurd Engine — unit tests.
// Homegrown micro-harness (CHECK macro + counters) in keeping with the
// zero-dependency rule. Run via `make test`; exit code != 0 on failure.
#include "../engine/absurd.h"

#include <cstdio>
#include <cstring>

using namespace absurd;

static int g_failures = 0;
static int g_checks = 0;

#define CHECK(cond)                                                       \
    do {                                                                  \
        g_checks++;                                                       \
        if (!(cond)) {                                                    \
            g_failures++;                                                 \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);   \
        }                                                                 \
    } while (0)

#define CHECK_NEAR(a, b) CHECK(std::fabs((a) - (b)) < 1e-4f)

// ── math ────────────────────────────────────────────────────────────────────
static void test_math() {
    CHECK_NEAR((Vec2{3, 4}).length(), 5.0f);
    CHECK_NEAR((Vec2{1, 0}).dot({0, 1}), 0.0f);
    CHECK_NEAR((Vec2{1, 0}).cross({0, 1}), 1.0f); // y-down note: +1 is "clockwise on screen"
    CHECK_NEAR((Vec2{1, 0}).rotated(PI / 2).y, 1.0f);
    CHECK_NEAR((Vec2{10, 0}).normalized().x, 1.0f);
    CHECK_NEAR(wrap(-1.0f, 10.0f), 9.0f);
    CHECK_NEAR(wrap(11.0f, 10.0f), 1.0f);
    CHECK_NEAR(lerp(0.0f, 10.0f, 0.25f), 2.5f);
    CHECK(clamp(5, 0, 3) == 3);

    Rect r{0, 0, 10, 10};
    CHECK(r.contains({5, 5}));
    CHECK(!r.contains({10, 5})); // exclusive max edge
    CHECK(r.overlaps({9, 9, 5, 5}));
    CHECK(!r.overlaps({10, 10, 5, 5}));

    CHECK(circles_overlap({0, 0}, 5, {8, 0}, 5));
    CHECK(!circles_overlap({0, 0}, 3, {8, 0}, 3));

    // RNG determinism: same seed, same sequence.
    Rng a(42), b(42);
    for (int i = 0; i < 100; i++) CHECK(a.next_u64() == b.next_u64());
    Rng c(7);
    for (int i = 0; i < 1000; i++) {
        f32 v = c.next_f32();
        CHECK(v >= 0.0f && v < 1.0f);
        i32 n = c.range_i32(3, 6);
        CHECK(n >= 3 && n <= 6);
    }
}

// ── ECS ─────────────────────────────────────────────────────────────────────
struct Pos { f32 x = 0, y = 0; };
struct Vel { f32 x = 0, y = 0; };
struct Tag {};

static void test_ecs() {
    Registry reg;

    Entity a = reg.create();
    Entity b = reg.create();
    Entity c = reg.create();
    CHECK(reg.alive_count() == 3);
    CHECK(a != b && b != c);

    reg.add<Pos>(a, {1, 2});
    reg.add<Pos>(b, {3, 4});
    reg.add<Vel>(b, {10, 0});
    reg.add<Pos>(c, {5, 6});
    reg.add<Tag>(c);

    CHECK(reg.has<Pos>(a) && !reg.has<Vel>(a));
    CHECK(reg.get<Pos>(b).x == 3);
    CHECK(reg.try_get<Vel>(a) == nullptr);
    CHECK(reg.try_get<Vel>(b) != nullptr);

    // View over one component sees all three.
    int count = 0;
    reg.view<Pos>([&](Entity, Pos&) { count++; });
    CHECK(count == 3);

    // Multi-component view intersects.
    count = 0;
    reg.view<Pos, Vel>([&](Entity e, Pos& p, Vel& v) {
        count++;
        CHECK(e == b);
        p.x += v.x;
    });
    CHECK(count == 1);
    CHECK(reg.get<Pos>(b).x == 13);

    // Component removal.
    reg.remove<Vel>(b);
    CHECK(!reg.has<Vel>(b));

    // Generation recycling: destroying invalidates stale handles even after
    // the index is reused.
    reg.destroy(b);
    CHECK(!reg.is_alive(b));
    CHECK(reg.alive_count() == 2);
    Entity d = reg.create(); // recycles b's index
    CHECK(entity_index(d) == entity_index(b));
    CHECK(d != b);
    CHECK(reg.is_alive(d) && !reg.is_alive(b));
    CHECK(!reg.has<Pos>(d)); // no leftover components from b

    // Destroy mid-view must be safe.
    reg.add<Tag>(a);
    reg.add<Tag>(d);
    reg.view<Tag>([&](Entity e, Tag&) { reg.destroy(e); });
    CHECK(reg.alive_count() == 0);

    // Double destroy is a no-op.
    reg.destroy(a);

    // Nested views must not interfere (each takes its own snapshot).
    Entity e1 = reg.create(); reg.add<Pos>(e1);
    Entity e2 = reg.create(); reg.add<Pos>(e2);
    int pairs = 0;
    reg.view<Pos>([&](Entity ea, Pos&) {
        reg.view<Pos>([&](Entity eb, Pos&) { if (ea != eb) pairs++; });
    });
    CHECK(pairs == 2);
}

// ── gfx ─────────────────────────────────────────────────────────────────────
static void test_gfx() {
    Framebuffer fb(64, 64);
    fb.clear(colors::BLACK);
    CHECK(fb.get(0, 0).r == 0);

    // Out-of-bounds writes must be silently dropped, not crash.
    fb.set(-1, -1, colors::WHITE);
    fb.set(64, 64, colors::WHITE);
    fb.set(1000000, 5, colors::WHITE);

    // Line endpoints land exactly.
    raster::line(fb, {10, 10}, {20, 10}, colors::WHITE);
    CHECK(fb.get(10, 10).r == 255);
    CHECK(fb.get(20, 10).r == 255);
    CHECK(fb.get(21, 10).r == 0);

    // Filled rect covers its area, exclusive of the far edge.
    raster::rect_fill(fb, {30, 30, 4, 4}, colors::RED);
    CHECK(fb.get(30, 30).r == 230);
    CHECK(fb.get(33, 33).r == 230);
    CHECK(fb.get(34, 34).r == 0);

    // Triangle: centroid inside, far corner outside.
    Framebuffer fb2(64, 64);
    fb2.clear(colors::BLACK);
    raster::triangle_fill(fb2, {5, 5}, {40, 8}, {20, 40}, colors::GREEN);
    CHECK(fb2.get(21, 17).g == 200); // near centroid
    CHECK(fb2.get(60, 60).g == 0);
    // Winding must not matter.
    Framebuffer fb3(64, 64);
    fb3.clear(colors::BLACK);
    raster::triangle_fill(fb3, {20, 40}, {40, 8}, {5, 5}, colors::GREEN);
    CHECK(fb3.get(21, 17).g == 200);

    // Alpha blending: 50% white over black ≈ mid gray.
    Framebuffer fb4(4, 4);
    fb4.clear(colors::BLACK);
    fb4.set(1, 1, colors::WHITE.with_alpha(128));
    CHECK(fb4.get(1, 1).r >= 126 && fb4.get(1, 1).r <= 130);

    // Text: drawing an 'A' lights some pixels, ' ' lights none.
    Framebuffer fb5(16, 16);
    fb5.clear(colors::BLACK);
    font::draw_text(fb5, {2, 2}, " ", colors::WHITE);
    bool any = false;
    for (i32 y = 0; y < 16; y++)
        for (i32 x = 0; x < 16; x++) any |= fb5.get(x, y).r != 0;
    CHECK(!any);
    font::draw_text(fb5, {2, 2}, "A", colors::WHITE);
    for (i32 y = 0; y < 16; y++)
        for (i32 x = 0; x < 16; x++) any |= fb5.get(x, y).r != 0;
    CHECK(any);

    CHECK(font::measure("AB") == 11); // 2 glyphs * 6 advance - 1 trailing
}

// ── engine loop (headless) ──────────────────────────────────────────────────
struct CountingGame final : Game {
    int updates = 0, renders = 0;
    void update(Engine&, f32) override { updates++; }
    void render(Engine&, Framebuffer& fb, f32) override {
        renders++;
        fb.clear(colors::BLACK);
    }
};

static void test_engine_loop() {
    EngineConfig cfg;
    cfg.platform.headless = true;
    cfg.platform.width = 32;
    cfg.platform.height = 32;
    cfg.max_frames = 10;

    Engine engine(cfg);
    CountingGame game;
    int rc = engine.run(game);
    CHECK(rc == 0);
    CHECK(game.renders == 10);
    // Synthetic clock advances exactly one dt per pump -> 1 update per frame.
    CHECK(game.updates == 10);
    CHECK_NEAR((f32)engine.sim_time(), 10.0f / 60.0f);
}

int main() {
    log::set_level(LogLevel::Warn); // keep test output clean
    test_math();
    test_ecs();
    test_gfx();
    test_engine_loop();

    if (g_failures == 0) {
        std::printf("OK: %d checks passed\n", g_checks);
        return 0;
    }
    std::printf("FAILED: %d of %d checks\n", g_failures, g_checks);
    return 1;
}
