// Bodies are spheres or axis-aligned boxes in world space; an entity with a Body must not have a parent.
#pragma once
#include "Scene.h"
#include <optional>
#include <vector>

namespace ember {

struct Body {
    enum class Shape { Box, Sphere };

    Shape shape = Shape::Box;
    Vec3 halfExtents{0.5f, 0.5f, 0.5f};
    Vec3 velocity;
    float mass = 0;  // 0 = not pushed by anything: a wall, or a platform moved by `velocity`
    float restitution = 0;
    float friction = 0.5f;
    float gravityScale = 1;
    bool sensor = false;

    bool grounded = false;
    Vec3 groundVelocity;
    Entity ground;

    static Body box(Vec3 size, float mass = 0) {
        Body b;
        b.halfExtents = size * 0.5f, b.mass = mass;
        return b;
    }
    static Body sphere(float radius, float mass = 0) {
        Body b;
        b.shape = Shape::Sphere, b.halfExtents = Vec3(radius), b.mass = mass;
        return b;
    }
    Body asSensor() const {
        Body b = *this;
        b.sensor = true;
        return b;
    }
};

struct Contact {
    Entity a, b;
    Vec3 normal;  // points from a to b
    float depth = 0;
};

struct RayHit {
    Entity entity;
    Vec3 point, normal;
    float distance = 0;
};

class Physics {
public:
    Vec3 gravity{0, -25, 0};
    int iterations = 8;

    void step(Scene& scene, float dt);
    const std::vector<Contact>& contacts() const { return m_contacts; }

    std::optional<RayHit> raycast(Scene& scene, Vec3 origin, Vec3 direction, float maxDistance,
                                  Entity ignore = {}) const;

private:
    struct Proxy {
        Vec3 min, max;
        Entity entity;
        Transform* transform;
        Body* body;
    };
    struct Constraint {
        Transform *ta, *tb;
        Body *a, *b;
        Vec3 normal;
        float depth, inverseMass, inverseMassA, inverseMassB, bounce, friction;
        float normalImpulse = 0;
        Vec3 tangentImpulse;
    };
    std::vector<Proxy> m_proxies;
    std::vector<Constraint> m_constraints;
    std::vector<Contact> m_contacts;
};

}
