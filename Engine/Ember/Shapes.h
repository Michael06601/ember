#pragma once
#include "Math.h"
#include <cstdint>
#include <vector>

namespace ember {

struct Vertex {
    Vec3 position, normal;
    Vec2 uv;
    uint32_t color = 0xFFFFFFFF;
};

struct MeshData {
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
};

namespace shapes {
MeshData cube();
MeshData sphere(int rings = 20, int segments = 32);
MeshData cylinder(int segments = 24);
MeshData cone(int segments = 24);
MeshData octahedron();
MeshData torus(float tubeRadius = 0.08f, int segments = 48, int sides = 16);
}

}
