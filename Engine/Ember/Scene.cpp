#include "Scene.h"

namespace ember {

Entity Scene::create(Vec3 position, Quat rotation, Vec3 scale) {
    uint32_t index;
    if (m_free.empty()) {
        index = static_cast<uint32_t>(m_generations.size());
        m_generations.push_back(0);
        m_alive.push_back(true);
    } else {
        index = m_free.back();
        m_free.pop_back();
        m_alive[index] = true;
    }
    ++m_count;
    const Entity e{index, m_generations[index]};
    Transform t;
    t.position = position, t.rotation = rotation, t.scale = scale;
    t.snapshot();
    add<Transform>(e, t);
    return e;
}

void Scene::destroyNow(Entity e) {
    if (!valid(e)) return;
    for (auto& p : m_pools)
        if (p) p->remove(e.index);
    m_alive[e.index] = false;
    ++m_generations[e.index];
    m_free.push_back(e.index);
    --m_count;
}

void Scene::flushDestroyed() {
    if (m_doomed.empty()) return;
    std::vector<Entity> doomed = std::move(m_doomed);
    m_doomed.clear();

    for (size_t i = 0; i < doomed.size(); ++i) {
        const Entity parent = doomed[i];
        if (!valid(parent)) continue;
        each<Transform>([&](Entity child, Transform& t) {
            if (t.parent == parent) doomed.push_back(child);
        });
        destroyNow(parent);
    }
}

void Scene::clear() {
    for (uint32_t i = 0; i < m_generations.size(); ++i)
        if (m_alive[i]) destroyNow({i, m_generations[i]});
    m_doomed.clear();
}

Mat4 Scene::worldMatrix(Entity e, float alpha) {
    const Transform& t = get<Transform>(e);
    const Mat4 local =
        Mat4::transform(lerp(t.previousPosition, t.position, alpha), nlerp(t.previousRotation, t.rotation, alpha),
                        lerp(t.previousScale, t.scale, alpha));
    return valid(t.parent) ? local * worldMatrix(t.parent, alpha) : local;
}

}
