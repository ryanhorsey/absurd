// Absurd Engine — ecs/ecs.h
// Entity-Component-System registry, sparse-set flavored.
//
// ── Why ECS at all? ─────────────────────────────────────────────────────────
// The classic alternative is an OOP scene graph (class Asteroid : GameObject).
// That couples data to behavior and forces every "kind of thing" into one
// inheritance tree. ECS instead says:
//   * Entity    — just an ID. Owns nothing, knows nothing.
//   * Component — plain data attached to an entity (Transform, Velocity...).
//   * System    — a function that iterates all entities having some component
//                 set. Behavior lives here, not on objects.
// New game behaviors become new components + new loops, with no class
// hierarchy surgery, and component data sits in contiguous arrays that the
// CPU cache loves.
//
// ── Why sparse sets (vs. archetypes, à la Unity DOTS/flecs)? ────────────────
// Archetype storage groups entities by their exact component signature, which
// makes multi-component iteration perfectly linear but makes add/remove of a
// component a structural move between tables. Sparse sets keep one pool per
// component type:
//     sparse: entity index -> position in dense array   (O(1) lookup)
//     dense:  packed entity list + packed component data (linear iteration)
// Add/remove is O(1) (swap-with-last), single-component iteration is linear,
// and the implementation fits in a few hundred readable lines — which is the
// deciding factor for an engine whose goal is to be understood.
//
// ── Entity ID layout ────────────────────────────────────────────────────────
// 64 bits: [ generation : 32 | index : 32 ]. Indices are recycled via a free
// list; the generation counter increments on destroy, so a stale handle to a
// recycled slot no longer matches and is_alive() correctly returns false.
// This kills the classic "dangling pointer to a dead game object" bug class.
#pragma once

#include "../core/types.h"
#include "../core/log.h"

#include <memory>
#include <vector>

namespace absurd {

using Entity = u64;
inline constexpr Entity NULL_ENTITY = ~0ull;

constexpr u32 entity_index(Entity e) { return (u32)(e & 0xFFFFFFFFull); }
constexpr u32 entity_generation(Entity e) { return (u32)(e >> 32); }
constexpr Entity make_entity(u32 index, u32 gen) { return ((u64)gen << 32) | index; }

namespace detail {

// Each component type gets a unique small integer, assigned on first use.
// Function-local-static-per-instantiation is the simplest portable way to do
// compile-time-ish type IDs without RTTI.
inline u32 next_type_id() {
    static u32 counter = 0;
    return counter++;
}
template <typename T>
u32 type_id() {
    static const u32 id = next_type_id();
    return id;
}

inline constexpr u32 NPOS = ~0u;

// Type-erased pool interface so the registry can clear an entity out of every
// pool on destroy without knowing the component types.
struct IPool {
    virtual ~IPool() = default;
    virtual void remove_if_present(u32 entity_index) = 0;
};

template <typename T>
struct Pool : IPool {
    // sparse[entity index] = position in dense arrays, or NPOS.
    std::vector<u32> sparse;
    std::vector<u32> dense_entities; // entity indices, packed
    std::vector<T> dense_data;       // component data, packed, parallel

    bool has(u32 ei) const { return ei < sparse.size() && sparse[ei] != NPOS; }

    T& get(u32 ei) { return dense_data[sparse[ei]]; }

    T& add(u32 ei, T value) {
        if (ei >= sparse.size()) sparse.resize(ei + 1, NPOS);
        if (sparse[ei] != NPOS) { // overwrite semantics for double-add
            dense_data[sparse[ei]] = static_cast<T&&>(value);
            return dense_data[sparse[ei]];
        }
        sparse[ei] = (u32)dense_entities.size();
        dense_entities.push_back(ei);
        dense_data.push_back(static_cast<T&&>(value));
        return dense_data.back();
    }

    // Swap-with-last removal keeps the dense arrays packed. Iteration order
    // is therefore unstable across removals — documented engine-wide rule:
    // never rely on ECS iteration order.
    void remove_if_present(u32 ei) override {
        if (!has(ei)) return;
        u32 pos = sparse[ei];
        u32 last = (u32)dense_entities.size() - 1;
        if (pos != last) {
            dense_entities[pos] = dense_entities[last];
            dense_data[pos] = static_cast<T&&>(dense_data[last]);
            sparse[dense_entities[pos]] = pos;
        }
        dense_entities.pop_back();
        dense_data.pop_back();
        sparse[ei] = NPOS;
    }
};

} // namespace detail

class Registry {
public:
    Entity create() {
        u32 index;
        if (!free_indices_.empty()) {
            index = free_indices_.back();
            free_indices_.pop_back();
        } else {
            index = (u32)generations_.size();
            generations_.push_back(0);
        }
        alive_count_++;
        return make_entity(index, generations_[index]);
    }

    bool is_alive(Entity e) const {
        u32 i = entity_index(e);
        return i < generations_.size() && generations_[i] == entity_generation(e);
    }

    void destroy(Entity e) {
        if (!is_alive(e)) return; // double-destroy is a no-op, not a crash
        u32 i = entity_index(e);
        for (auto& pool : pools_)
            if (pool) pool->remove_if_present(i);
        generations_[i]++; // invalidate every outstanding handle
        free_indices_.push_back(i);
        alive_count_--;
    }

    usize alive_count() const { return alive_count_; }

    template <typename T>
    T& add(Entity e, T value = {}) {
        return pool<T>().add(entity_index(e), static_cast<T&&>(value));
    }

    template <typename T>
    bool has(Entity e) const {
        u32 id = detail::type_id<T>();
        if (id >= pools_.size() || !pools_[id]) return false;
        return static_cast<detail::Pool<T>*>(pools_[id].get())->has(entity_index(e));
    }

    template <typename T>
    T& get(Entity e) {
        return pool<T>().get(entity_index(e));
    }

    template <typename T>
    T* try_get(Entity e) {
        auto& p = pool<T>();
        u32 i = entity_index(e);
        return p.has(i) ? &p.get(i) : nullptr;
    }

    template <typename T>
    void remove(Entity e) {
        pool<T>().remove_if_present(entity_index(e));
    }

    // Iterate all entities that have ALL of the listed components:
    //     reg.view<Transform, Velocity>([](Entity e, Transform& t, Velocity& v) {...});
    // Implementation: walk the dense array of the FIRST component's pool and
    // skip entities missing the others. So list the rarest component first —
    // view<Bullet, Transform> walks bullets, not every transform.
    // (Archetype ECSes optimize this automatically; we trade that for
    // simplicity and document the rule instead.)
    //
    // Deferred destruction note: destroying entities mid-view would invalidate
    // the dense array being walked. We iterate over a snapshot of candidate
    // entities, and the callback re-checks liveness — so callbacks may safely
    // create and destroy entities, and views may be nested (the snapshot is a
    // local, at the cost of one small allocation per view call).
    template <typename First, typename... Rest, typename Fn>
    void view(Fn&& fn) {
        auto& first_pool = pool<First>();
        std::vector<u32> snapshot(first_pool.dense_entities);
        for (u32 ei : snapshot) {
            if (!first_pool.has(ei)) continue; // destroyed during this view
            if (!(pool<Rest>().has(ei) && ...)) continue;
            Entity e = make_entity(ei, generations_[ei]);
            fn(e, first_pool.get(ei), pool<Rest>().get(ei)...);
        }
    }

private:
    template <typename T>
    detail::Pool<T>& pool() {
        u32 id = detail::type_id<T>();
        if (id >= pools_.size()) pools_.resize(id + 1);
        if (!pools_[id]) pools_[id] = std::make_unique<detail::Pool<T>>();
        return *static_cast<detail::Pool<T>*>(pools_[id].get());
    }

    std::vector<u32> generations_;
    std::vector<u32> free_indices_;
    std::vector<std::unique_ptr<detail::IPool>> pools_;
    usize alive_count_ = 0;
};

} // namespace absurd
