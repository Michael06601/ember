#include "Shapes.h"

namespace ember::shapes {
namespace {

MeshData finish(MeshData m) {
    for (size_t i = 0; i < m.indices.size(); i += 3) {
        const Vertex &a = m.vertices[m.indices[i]], &b = m.vertices[m.indices[i + 1]],
                     &c = m.vertices[m.indices[i + 2]];
        if (dot(cross(b.position - a.position, c.position - a.position), a.normal + b.normal + c.normal) < 0)
            std::swap(m.indices[i + 1], m.indices[i + 2]);
    }
    return m;
}

void addGrid(MeshData& m, int rows, int columns) {
    for (int r = 0; r < rows; ++r)
        for (int c = 0; c < columns; ++c) {
            const uint32_t i = r * (columns + 1) + c, below = i + columns + 1;
            m.indices.insert(m.indices.end(), {i, i + 1, below, i + 1, below + 1, below});
        }
}

void addDisc(MeshData& m, float y, int segments) {
    const Vec3 normal{0, y > 0 ? 1.0f : -1.0f, 0};
    const uint32_t center = static_cast<uint32_t>(m.vertices.size());
    m.vertices.push_back({{0, y, 0}, normal, {0.5f, 0.5f}});
    for (int s = 0; s <= segments; ++s) {
        const float a = 2 * Pi * s / segments;
        const float x = std::cos(a) * 0.5f, z = std::sin(a) * 0.5f;
        m.vertices.push_back({{x, y, z}, normal, {0.5f + x, 0.5f - z}});
        if (s) m.indices.insert(m.indices.end(), {center, center + s, center + s + 1});
    }
}

}

MeshData cube() {
    MeshData m;
    for (int axis = 0; axis < 3; ++axis)
        for (float side : {-0.5f, 0.5f}) {
            const uint32_t first = static_cast<uint32_t>(m.vertices.size());
            Vec3 normal;
            normal[axis] = side * 2;
            for (int i = 0; i < 4; ++i) {
                Vec3 p;
                p[axis] = side;
                p[(axis + 1) % 3] = i & 1 ? 0.5f : -0.5f;
                p[(axis + 2) % 3] = i & 2 ? 0.5f : -0.5f;
                const Vec2 uv = axis == 0   ? Vec2{p.z * side * 2, -p.y}
                                : axis == 1 ? Vec2{p.x, -p.z * side * 2}
                                            : Vec2{-p.x * side * 2, -p.y};
                m.vertices.push_back({p, normal, {uv.x + 0.5f, uv.y + 0.5f}});
            }
            m.indices.insert(m.indices.end(), {first, first + 1, first + 2, first + 1, first + 3, first + 2});
        }
    return finish(std::move(m));
}

MeshData sphere(int rings, int segments) {
    MeshData m;
    for (int r = 0; r <= rings; ++r)
        for (int s = 0; s <= segments; ++s) {
            const float polar = Pi * r / rings, a = 2 * Pi * s / segments;
            const Vec3 n{std::sin(polar) * std::cos(a), std::cos(polar), std::sin(polar) * std::sin(a)};
            m.vertices.push_back({n * 0.5f, n, {1 - float(s) / segments, float(r) / rings}});
        }
    addGrid(m, rings, segments);
    return finish(std::move(m));
}

MeshData cylinder(int segments) {
    MeshData m;
    for (float y : {0.5f, -0.5f})
        for (int s = 0; s <= segments; ++s) {
            const float a = 2 * Pi * s / segments;
            const Vec3 n{std::cos(a), 0, std::sin(a)};
            m.vertices.push_back({n * 0.5f + Vec3(0, y, 0), n, {1 - float(s) / segments, 0.5f - y}});
        }
    addGrid(m, 1, segments);
    addDisc(m, 0.5f, segments);
    addDisc(m, -0.5f, segments);
    return finish(std::move(m));
}

MeshData cone(int segments) {
    MeshData m;
    for (float y : {0.5f, -0.5f})
        for (int s = 0; s <= segments; ++s) {
            const float a = 2 * Pi * s / segments;
            const Vec3 out{std::cos(a), 0, std::sin(a)};
            m.vertices.push_back({out * (0.25f - y * 0.5f) + Vec3(0, y, 0),
                                  normalize(out + Vec3(0, 0.5f, 0)),
                                  {1 - float(s) / segments, 0.5f - y}});
        }
    addGrid(m, 1, segments);
    addDisc(m, -0.5f, segments);
    return finish(std::move(m));
}

MeshData octahedron() {
    MeshData m;
    for (float x : {-1.0f, 1.0f})
        for (float y : {-1.0f, 1.0f})
            for (float z : {-1.0f, 1.0f}) {
                const uint32_t first = static_cast<uint32_t>(m.vertices.size());
                const Vec3 n = normalize({x, y, z});
                m.vertices.push_back({{x * 0.5f, 0, 0}, n, {0, 1}});
                m.vertices.push_back({{0, y * 0.5f, 0}, n, {0.5f, 0}});
                m.vertices.push_back({{0, 0, z * 0.5f}, n, {1, 1}});
                m.indices.insert(m.indices.end(), {first, first + 1, first + 2});
            }
    return finish(std::move(m));
}

MeshData torus(float tube, int segments, int sides) {
    MeshData m;
    for (int s = 0; s <= segments; ++s)
        for (int t = 0; t <= sides; ++t) {
            const float a = 2 * Pi * s / segments, b = 2 * Pi * t / sides;
            const Vec3 out{std::cos(a), std::sin(a), 0};
            const Vec3 n = out * std::cos(b) + Vec3(0, 0, std::sin(b));
            m.vertices.push_back({out * (0.5f - tube) + n * tube, n, {float(s) / segments * 8, float(t) / sides}});
        }
    addGrid(m, segments, sides);
    return finish(std::move(m));
}

}
