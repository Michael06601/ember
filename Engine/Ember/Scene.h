#pragma once
#include "Math.h"
#include <cassert>
#include <cstdint>
#include <memory>
#include <vector>

namespace ember {

struct Entity {
    uint32_t index = UINT32_MAX, generation = 0;
    bool operator==(const Entity&) const = default;
    explicit operator bool() const { return index != UINT32_MAX; }
};

struct Transform {
    Vec3 position;
    Quat rotation;
    Vec3 scale{1, 1, 1};
    Entity parent;

    Vec3 previousPosition;
    Quat previousRotation;
    Vec3 previousScale{1, 1, 1};

    void snapshot() { previousPosition = position, previousRotation = rotation, previousScale = scale; }
    void teleport(Vec3 p) { position = previousPosition = p; }
};

class Scene {
public:
    Entity create(Vec3 position = {}, Quat rotation = {}, Vec3 scale = {1, 1, 1});

    // Takes effect at the end of the current step, so it is safe to call inside each().
    void destroy(Entity e) { m_doomed.push_back(e); }
    void flushDestroyed();
    void clear();

    bool valid(Entity e) const {
        return e.index < m_generations.size() && m_alive[e.index] && m_generations[e.index] == e.generation;
    }
    size_t count() const { return m_count; }

    template <class T>
    T& add(Entity e, T value = {}) {
        assert(valid(e));
        return pool<T>().add(e, std::move(value));
    }
    template <class T>
    T* tryGet(Entity e) {
        return valid(e) ? pool<T>().find(e.index) : nullptr;
    }
    template <class T>
    T& get(Entity e) {
        T* component = tryGet<T>(e);
        assert(component && "this entity does not have that component");
        return *component;
    }
    template <class T>
    bool has(Entity e) {
        return tryGet<T>(e) != nullptr;
    }
    template <class T>
    void remove(Entity e) {
        if (valid(e)) pool<T>().remove(e.index);
    }

    // List the rarest component first: that is the list it walks.
    template <class First, class... Rest, class Fn>
    void each(Fn&& fn) {
        Pool<First>& p = pool<First>();
        for (uint32_t i = 0; i < p.owners.size(); ++i) {
            const Entity e = p.owners[i];
            if ((has<Rest>(e) && ...)) fn(e, p.at(i), get<Rest>(e)...);
        }
    }

    Mat4 worldMatrix(Entity e, float alpha = 1.0f);

private:
    struct PoolBase {
        virtual ~PoolBase() = default;
        virtual void remove(uint32_t index) = 0;
    };

    // Sparse set. Components sit in fixed chunks, so adding one never moves the others and
    // references stay valid until that component type has something removed.
    template <class T>
    struct Pool final : PoolBase {
        static constexpr uint32_t ChunkSize = 128;
        std::vector<uint32_t> sparse;
        std::vector<Entity> owners;
        std::vector<std::unique_ptr<T[]>> chunks;

        T& at(uint32_t slot) { return chunks[slot / ChunkSize][slot % ChunkSize]; }
        T* find(uint32_t index) {
            return index < sparse.size() && sparse[index] != UINT32_MAX ? &at(sparse[index]) : nullptr;
        }
        T& add(Entity e, T value) {
            if (T* existing = find(e.index)) return *existing = std::move(value);
            if (sparse.size() <= e.index) sparse.resize(e.index + 1, UINT32_MAX);
            const uint32_t slot = static_cast<uint32_t>(owners.size());
            if (slot / ChunkSize == chunks.size()) chunks.push_back(std::make_unique<T[]>(ChunkSize));
            sparse[e.index] = slot;
            owners.push_back(e);
            return at(slot) = std::move(value);
        }
        void remove(uint32_t index) override {
            if (!find(index)) return;
            const uint32_t slot = sparse[index], last = static_cast<uint32_t>(owners.size()) - 1;
            if (slot != last) {
                at(slot) = std::move(at(last));
                owners[slot] = owners[last];
                sparse[owners[slot].index] = slot;
            }
            at(last) = T{};
            owners.pop_back();
            sparse[index] = UINT32_MAX;
        }
    };

    static uint32_t nextTypeId() {
        static uint32_t next = 0;
        return next++;
    }
    template <class T>
    Pool<T>& pool() {
        static const uint32_t id = nextTypeId();
        if (m_pools.size() <= id) m_pools.resize(id + 1);
        if (!m_pools[id]) m_pools[id] = std::make_unique<Pool<T>>();
        return static_cast<Pool<T>&>(*m_pools[id]);
    }
    void destroyNow(Entity e);

    std::vector<uint32_t> m_generations, m_free;
    std::vector<bool> m_alive;
    std::vector<Entity> m_doomed;
    std::vector<std::unique_ptr<PoolBase>> m_pools;
    size_t m_count = 0;
};

}
