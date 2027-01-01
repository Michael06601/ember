#pragma once
#include "Audio.h"
#include "Files.h"
#include "ModelFile.h"
#include "Renderer.h"
#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace ember {

using ModelId = uint32_t;

struct Model {
    struct Part {
        MeshId mesh;
        Material material;
    };
    std::vector<Part> parts;
    Vec3 min, max;
    Vec3 size() const { return max - min; }
};

struct ModelRenderer {
    ModelId model = 0;
    Color tint{1, 1, 1};
    bool castShadow = true;
    bool visible = true;
};

// Loads files from the assets folder. Each file is loaded once, however often it is asked for.
// A file that cannot be loaded is logged and replaced by a magenta placeholder or silence.
class Assets {
public:
    Assets(Renderer& renderer, Audio& audio) : m_renderer(renderer), m_audio(audio) {}

    TextureId texture(const std::filesystem::path& file) { return loadTexture(file, true); }
    TextureId normalMap(const std::filesystem::path& file) { return loadTexture(file, false); }
    ModelId model(const std::filesystem::path& file);
    SoundId sound(const std::filesystem::path& file);

    const Model& get(ModelId id) const { return *m_models.at(id); }
    int failures() const { return m_failures; }

    std::filesystem::path folder = exeFolder() / "assets";

private:
    TextureId loadTexture(const std::filesystem::path& file, bool isColor);
    TextureId upload(const std::shared_ptr<const Image>& image, bool isColor);
    std::unique_ptr<Model> upload(const ModelData& data);
    TextureId missingTexture();
    void report(const std::exception& error);

    Renderer& m_renderer;
    Audio& m_audio;
    std::map<std::pair<std::filesystem::path, bool>, TextureId> m_textureFiles;
    std::map<std::filesystem::path, ModelId> m_modelFiles;
    std::map<std::filesystem::path, SoundId> m_soundFiles;
    std::map<std::pair<const Image*, bool>, TextureId> m_uploaded;
    std::vector<std::unique_ptr<Model>> m_models;
    TextureId m_missing = NoTexture;
    int m_failures = 0;
};

}
