#include "Physics.h"
#include <cfloat>

namespace ember {
namespace {

struct Manifold {
    Vec3 normal;
    float depth;
};

std::optional<Manifold> sphereSphere(Vec3 pa, float ra, Vec3 pb, float rb) {
    const Vec3 d = pb - pa;
    const float distance = length(d);
    if (distance >= ra + rb) return std::nullopt;
    return Manifold{normalize(d, {0, 1, 0}), ra + rb - distance};
}

std::optional<Manifold> boxBox(Vec3 pa, Vec3 ha, Vec3 pb, Vec3 hb) {
    const Vec3 d = pb - pa;
    int axis = 0;
    float smallest = FLT_MAX;
    for (int i = 0; i < 3; ++i) {
        const float overlap = ha[i] + hb[i] - std::abs(d[i]);
        if (overlap <= 0) return std::nullopt;
        if (overlap < smallest) smallest = overlap, axis = i;
    }
    Vec3 normal;
    normal[axis] = d[axis] < 0 ? -1.0f : 1.0f;
    return Manifold{normal, smallest};
}

std::optional<Manifold> sphereBox(Vec3 center, float radius, Vec3 box, Vec3 half) {
    const Vec3 local = center - box;
    Vec3 closest;
    for (int i = 0; i < 3; ++i) closest[i] = std::clamp(local[i], -half[i], half[i]);
    const Vec3 toBox = closest - local;
    const float distance = length(toBox);
    if (distance >= radius) return std::nullopt;
    if (distance > 1e-5f) return Manifold{toBox / distance, radius - distance};

    int axis = 0;
    float nearest = FLT_MAX;
    for (int i = 0; i < 3; ++i) {
        const float toFace = half[i] - std::abs(local[i]);
        if (toFace < nearest) nearest = toFace, axis = i;
    }
    Vec3 normal;
    normal[axis] = local[axis] < 0 ? 1.0f : -1.0f;
    return Manifold{normal, radius + nearest};
}

std::optional<Manifold> collide(Vec3 pa, const Body& a, Vec3 pb, const Body& b) {
    using Shape = Body::Shape;
    if (a.shape == Shape::Box && b.shape == Shape::Box) return boxBox(pa, a.halfExtents, pb, b.halfExtents);
    if (a.shape == Shape::Sphere && b.shape == Shape::Sphere)
        return sphereSphere(pa, a.halfExtents.x, pb, b.halfExtents.x);
    if (a.shape == Shape::Sphere) return sphereBox(pa, a.halfExtents.x, pb, b.halfExtents);
    auto m = sphereBox(pb, b.halfExtents.x, pa, a.halfExtents);
    if (m) m->normal = -m->normal;
    return m;
}

}

void Physics::step(Scene& scene, float dt) {
    m_proxies.clear();
    m_constraints.clear();
    m_contacts.clear();

    scene.each<Body, Transform>([&](Entity e, Body& b, Transform& t) {
        if (b.mass > 0) b.velocity += gravity * (b.gravityScale * dt);
        t.position += b.velocity * dt;
        b.grounded = false;
        b.ground = {};
        b.groundVelocity = {};
        m_proxies.push_back({t.position - b.halfExtents, t.position + b.halfExtents, e, &t, &b});
    });

    std::sort(m_proxies.begin(), m_proxies.end(), [](const Proxy& l, const Proxy& r) { return l.min.x < r.min.x; });
    for (size_t i = 0; i < m_proxies.size(); ++i) {
        const Proxy& pa = m_proxies[i];
        for (size_t j = i + 1; j < m_proxies.size() && m_proxies[j].min.x < pa.max.x; ++j) {
            const Proxy& pb = m_proxies[j];
            Body &a = *pa.body, &b = *pb.body;
            if (a.mass <= 0 && b.mass <= 0) continue;
            if (pa.min.y > pb.max.y || pb.min.y > pa.max.y || pa.min.z > pb.max.z || pb.min.z > pa.max.z) continue;

            const auto hit = collide(pa.transform->position, a, pb.transform->position, b);
            if (!hit) continue;
            m_contacts.push_back({pa.entity, pb.entity, hit->normal, hit->depth});
            if (a.sensor || b.sensor) continue;

            if (hit->normal.y < -0.5f) a.grounded = true, a.ground = pb.entity, a.groundVelocity = b.velocity;
            if (hit->normal.y > 0.5f) b.grounded = true, b.ground = pa.entity, b.groundVelocity = a.velocity;

            Constraint c{};
            c.ta = pa.transform, c.tb = pb.transform, c.a = &a, c.b = &b;
            c.normal = hit->normal, c.depth = hit->depth;
            c.inverseMassA = a.mass > 0 ? 1 / a.mass : 0;
            c.inverseMassB = b.mass > 0 ? 1 / b.mass : 0;
            c.inverseMass = c.inverseMassA + c.inverseMassB;
            c.friction = std::sqrt(a.friction * b.friction);
            const float approach = dot(b.velocity - a.velocity, c.normal);
            // Slow contacts do not bounce, otherwise resting objects would never settle.
            c.bounce = approach < -1.0f ? -approach * std::max(a.restitution, b.restitution) : 0.0f;
            m_constraints.push_back(c);
        }
    }

    for (int i = 0; i < iterations; ++i) {
        for (Constraint& c : m_constraints) {
            const auto apply = [&](Vec3 impulse) {
                c.a->velocity -= impulse * c.inverseMassA;
                c.b->velocity += impulse * c.inverseMassB;
            };
            const float vn = dot(c.b->velocity - c.a->velocity, c.normal);
            const float total = std::max(c.normalImpulse + (c.bounce - vn) / c.inverseMass, 0.0f);
            apply(c.normal * (total - c.normalImpulse));
            c.normalImpulse = total;

            const Vec3 relative = c.b->velocity - c.a->velocity;
            const Vec3 slide = relative - c.normal * dot(relative, c.normal);
            Vec3 tangent = c.tangentImpulse - slide / c.inverseMass;
            const float limit = c.friction * c.normalImpulse, size = length(tangent);
            if (size > limit) tangent *= limit / size;
            apply(tangent - c.tangentImpulse);
            c.tangentImpulse = tangent;
        }
    }

    // Push overlapping bodies apart. A little overlap is left so resting contacts persist.
    for (const Constraint& c : m_constraints) {
        const Vec3 push = c.normal * (std::max(c.depth - 0.005f, 0.0f) * 0.6f / c.inverseMass);
        c.ta->position -= push * c.inverseMassA;
        c.tb->position += push * c.inverseMassB;
    }
}

std::optional<RayHit> Physics::raycast(Scene& scene, Vec3 origin, Vec3 dir, float maxDistance, Entity ignore) const {
    std::optional<RayHit> best;
    float nearest = maxDistance;
    scene.each<Body, Transform>([&](Entity e, Body& b, Transform& t) {
        if (b.sensor || e == ignore) return;
        const Vec3 local = origin - t.position;
        float distance;
        Vec3 normal;
        if (b.shape == Body::Shape::Sphere) {
            const float r = b.halfExtents.x, along = dot(local, dir), c = dot(local, local) - r * r;
            const float discriminant = along * along - c;
            if (c < 0 || discriminant < 0) return;
            distance = -along - std::sqrt(discriminant);
            normal = normalize(local + dir * distance);
        } else {
            float enter = -FLT_MAX, exit = FLT_MAX;
            for (int i = 0; i < 3; ++i) {
                if (std::abs(dir[i]) < 1e-8f) {
                    if (std::abs(local[i]) > b.halfExtents[i]) return;
                    continue;
                }
                const float side = dir[i] > 0 ? 1.0f : -1.0f;
                const float in = (-side * b.halfExtents[i] - local[i]) / dir[i];
                const float out = (side * b.halfExtents[i] - local[i]) / dir[i];
                if (in > enter) {
                    enter = in;
                    normal = {};
                    normal[i] = -side;
                }
                exit = std::min(exit, out);
            }
            if (enter > exit) return;
            distance = enter;
        }
        if (distance < 0 || distance > nearest) return;
        nearest = distance;
        best = RayHit{e, origin + dir * distance, normal, distance};
    });
    return best;
}

}
