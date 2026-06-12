# Absurd — The ECS

`engine/ecs/ecs.h` is a complete sparse-set Entity-Component-System in ~200
lines. This doc explains the model, the data structures, and the trade-offs
against the alternatives.

## Why ECS

The traditional model is an inheritance tree:

```cpp
class GameObject { virtual void update(); ... };
class Asteroid : public GameObject { ... };
```

This couples data to behavior and forces every kind of thing into one
hierarchy. The classic failure: where does `ExplodingHomingAsteroid` go when
`Exploding` and `Homing` live on different branches?

ECS decomposes the three concerns:

* **Entity** — an ID. Owns nothing, knows nothing. (`u64` in Absurd.)
* **Component** — plain data attached to an entity: `Transform`, `Physics`,
  `Bullet`. No methods beyond convenience.
* **System** — a function that iterates every entity having a given set of
  components. *All* behavior lives here.

A new behavior is a new component plus a new loop. Composition replaces
inheritance; the demo's exhaust particles, bullets, and asteroids share the
`Physics` system because they share the `Physics` component, with zero
hierarchy design.

## The storage problem, and sparse sets

The naive layout — `std::unordered_map<Entity, T>` per component — has O(1)
lookup but scatters data across the heap, so iteration (the hot path: systems
touch every entity every frame) cache-misses constantly.

A **sparse set** gives O(1) add/remove/lookup *and* dense iteration:

```
sparse (indexed by entity index)

  entity idx │  0  │  1  │  2  │  3  │  4  │  5  │
  sparse[i]  │  1  │  –  │  0  │  –  │  –  │  2  │  ← dense slot (or empty)

  dense_entities │  2  │  0  │  5  │              ← packed entity indices
  dense_data     │ T2  │ T0  │ T5  │              ← packed values (parallel)

  entity 0 → sparse[0]=1 → slot 1 (T0)
  entity 2 → sparse[2]=0 → slot 0 (T2)
  entity 5 → sparse[5]=2 → slot 2 (T5)
```

* **lookup**: `dense_data[sparse[i]]` — two array hops.
* **add**: append to both dense arrays, point `sparse[i]` at the slot.
* **remove**: move the *last* dense element into the vacated slot
  (swap-with-last), fix its sparse entry, pop. The arrays stay packed forever.
* **iterate**: walk `dense_data` linearly — pure cache-friendly sequential
  reads of exactly the entities that have the component.

The swap-with-last removal is why **ECS iteration order is unstable** — an
engine-wide contract. Code must never depend on it.

## Generational IDs: killing the dangling handle

Entity slots get recycled. If entity 7 dies and a new entity reuses index 7,
a stored handle to the dead one would now silently point at the impostor —
the ECS equivalent of a use-after-free, and historically one of the worst
classes of gameplay bug.

Absurd's `Entity` is 64 bits: `[generation:32 | index:32]`. The registry
keeps a generation counter per index and increments it on destroy. A handle
is alive iff its embedded generation matches the current one:

```cpp
bool is_alive(Entity e) {
    return generations_[index(e)] == generation(e);
}
```

A stale handle to a recycled slot has the old generation → `is_alive` is
false → the bug becomes a detectable no-op instead of corruption. The demo
leans on this: `ship_` is stored across frames and checked with `is_alive`
after the ship may have exploded.

## Views

```cpp
reg.view<Bullet, Transform, Collider>(
    [&](Entity e, Bullet& b, Transform& t, Collider& c) { ... });
```

Implementation: walk the dense array of the **first** component's pool; for
each entity, check membership in the rest (two array hops each) and skip
non-matches. Hence the documented rule: **put the rarest component first** —
`view<Bullet, Transform>` walks dozens of bullets, while
`view<Transform, Bullet>` would walk every object in the world.

### Safe mutation during iteration

Gameplay constantly destroys entities from inside loops over them (bullet
hits asteroid: destroy both). Walking the live dense array while removals
swap elements around would skip or double-visit entries. `view` therefore
iterates a **snapshot** of the candidate entity list, re-checking liveness
before each callback. The snapshot is a local copy, so views also **nest**
safely — the demo's collision system runs a view over asteroids inside a
view over bullets. Cost: one small vector allocation per `view` call, a
deliberate simplicity-over-speed trade.

## Component type IDs without RTTI

Each component type needs a small integer to index the pool table. A
function-local static per template instantiation assigns them on first use:

```cpp
template <typename T> u32 type_id() {
    static const u32 id = next_type_id();   // counter++
    return id;
}
```

Portable, no RTTI, no manual registration. (Caveat for future work: IDs are
assigned in first-touch order, so they aren't stable across runs — fine until
you want save files keyed by component type.)

## Trade-offs vs. archetype ECS (Unity DOTS, flecs, Bevy)

Archetype designs group entities by their *exact* component signature, one
table per signature. Multi-component iteration becomes perfectly linear (no
membership checks), but adding/removing a component moves the whole entity
between tables, and the implementation needs table management, edge graphs,
and query caching — thousands of lines.

| | sparse sets (Absurd) | archetypes |
|---|---|---|
| add/remove component | O(1), cheap | structural table move |
| single-component iteration | linear, packed | linear, packed |
| multi-component iteration | walk first pool + checks | perfectly linear |
| implementation size | ~200 lines | very large |

For an engine whose first goal is to be understood — and for the entity
counts of 2D games (hundreds, not millions) — sparse sets are the right side
of every row that matters.

## What Absurd's ECS deliberately lacks

* **A system scheduler.** Systems are plain functions; the game calls them in
  explicit order (`sys_physics(dt); sys_wrap(); ...`). An ordering/dependency
  framework adds opacity long before it adds value.
* **Events/messaging.** Systems communicate through components. At this scale
  a component *is* a message.
* **Parallel iteration.** Single-threaded by design; see `extending.md`.
