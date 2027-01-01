#pragma once
#include "Math.h"
#include <cstdint>
#include <optional>

namespace ember {

using TextureId = uint32_t;
constexpr TextureId NoTexture = 0;

struct Material {
    Color color{0.8f, 0.8f, 0.8f};
    float roughness = 0.7f;
    float metallic = 0;
    float emissive = 0;
    float checker = 0;

    std::optional<Color> emissiveColor;  // uses `color` when not set
    TextureId colorTexture = NoTexture;
    TextureId normalTexture = NoTexture;
    TextureId surfaceTexture = NoTexture;  // green = roughness, blue = metallic
    TextureId emissiveTexture = NoTexture;
    float normalStrength = 1;
    float tiling = 0;       // above 0: repeats per world unit instead of using the mesh's own texture coordinates
    float alphaCutoff = 0;  // above 0: pixels with a lower alpha are not drawn
    bool doubleSided = false;
};

}
