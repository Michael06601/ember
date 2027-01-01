#pragma once
#include "Renderer.h"
#include <random>

namespace ember {

class Particles {
public:
    void burst(Vec3 position, int count, Color color, float speed = 5, float size = 0.16f, float emissive = 2) {
        for (int i = 0; i < count; ++i) {
            const Vec3 direction = normalize({random(-1, 1), random(-0.4f, 1), random(-1, 1)}, {0, 1, 0});
            m_particles.push_back({position, direction * (speed * random(0.4f, 1)),
                                   normalize({random(-1, 1), 1, random(-1, 1)}), color, emissive,
                                   size * random(0.5f, 1), 0, random(0.4f, 0.9f)});
        }
    }
    void update(float dt) {
        for (size_t i = 0; i < m_particles.size();) {
            Particle& p = m_particles[i];
            p.age += dt;
            if (p.age >= p.life) {
                p = m_particles.back();
                m_particles.pop_back();
                continue;
            }
            p.velocity.y -= 10 * dt;
            p.position += p.velocity * dt;
            ++i;
        }
    }
    void draw(Renderer& renderer, MeshId mesh) const {
        for (const Particle& p : m_particles)
            renderer.draw(
                mesh,
                Mat4::transform(p.position, Quat::axisAngle(p.axis, p.age * 8), Vec3(p.size * (1 - p.age / p.life))),
                {p.color, 0.8f, 0, p.emissive}, false);
    }
    void clear() { m_particles.clear(); }

private:
    struct Particle {
        Vec3 position, velocity, axis;
        Color color;
        float emissive, size, age, life;
    };
    float random(float low, float high) { return std::uniform_real_distribution<float>(low, high)(m_random); }
    std::vector<Particle> m_particles;
    std::mt19937 m_random{1234};
};

}
