#pragma once
#include "Image.h"
#include "Material.h"
#include "Shapes.h"
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace ember {

struct ModelData {
    struct Part {
        MeshData mesh;
        Material material;
        std::shared_ptr<const Image> color, normal, surface, emissive;
    };
    std::vector<Part> parts;
    Vec3 min, max;
    std::vector<std::string> warnings;
};

// Models keep their front on +Z and are mirrored into the engine's left-handed space.
ModelData loadModel(const std::filesystem::path& path);

ModelData loadGltf(const std::filesystem::path& path);
ModelData loadObj(const std::filesystem::path& path);

}
