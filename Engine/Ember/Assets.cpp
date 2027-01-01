#include "Assets.h"
#include "Log.h"
#include "SoundFile.h"

namespace ember {

void Assets::report(const std::exception& error) {
    log("Assets: {}", error.what());
    ++m_failures;
}

TextureId Assets::missingTexture() {
    if (m_missing == NoTexture) {
        Image image{8, 8, {}};
        for (int i = 0; i < 64; ++i) {
            const uint8_t on = (i % 8 / 4 + i / 32) % 2 ? 255 : 0;
            image.rgba.insert(image.rgba.end(), {on, 0, on, 255});
        }
        m_missing = m_renderer.createTexture(image, true);
    }
    return m_missing;
}

TextureId Assets::loadTexture(const std::filesystem::path& file, bool isColor) {
    const auto [it, isNew] = m_textureFiles.try_emplace({file.lexically_normal(), isColor}, NoTexture);
    if (isNew) {
        try {
            it->second = m_renderer.createTexture(loadImage(folder / file), isColor);
        } catch (const std::runtime_error& error) {
            report(error);
            if (isColor) it->second = missingTexture();
        }
    }
    return it->second;
}

TextureId Assets::upload(const std::shared_ptr<const Image>& image, bool isColor) {
    if (!image) return NoTexture;
    const auto [it, isNew] = m_uploaded.try_emplace({image.get(), isColor}, NoTexture);
    if (isNew) it->second = m_renderer.createTexture(*image, isColor);
    return it->second;
}

std::unique_ptr<Model> Assets::upload(const ModelData& data) {
    auto model = std::make_unique<Model>();
    model->min = data.min, model->max = data.max;
    for (const auto& part : data.parts) {
        Material material = part.material;
        material.colorTexture = upload(part.color, true);
        material.normalTexture = upload(part.normal, false);
        material.surfaceTexture = upload(part.surface, false);
        material.emissiveTexture = upload(part.emissive, true);
        model->parts.push_back({m_renderer.createMesh(part.mesh), material});
    }
    // The images are about to be freed, and a later one could reuse the same address.
    m_uploaded.clear();
    return model;
}

ModelId Assets::model(const std::filesystem::path& file) {
    const auto [it, isNew] = m_modelFiles.try_emplace(file.lexically_normal(), ModelId(m_models.size()));
    if (!isNew) return it->second;
    try {
        const ModelData data = loadModel(folder / file);
        for (const std::string& warning : data.warnings) log("Assets: {}: {}", toUtf8(file), warning);
        m_models.push_back(upload(data));
    } catch (const std::runtime_error& error) {
        report(error);
        Material material;
        material.color = {1, 1, 1};
        material.colorTexture = missingTexture();
        auto model = std::make_unique<Model>();
        model->parts.push_back({m_renderer.createMesh(shapes::cube()), material});
        model->min = Vec3(-0.5f), model->max = Vec3(0.5f);
        m_models.push_back(std::move(model));
    }
    return it->second;
}

SoundId Assets::sound(const std::filesystem::path& file) {
    const auto [it, isNew] = m_soundFiles.try_emplace(file.lexically_normal(), SoundId{});
    if (!isNew) return it->second;
    std::vector<int16_t> samples;
    try {
        samples = loadSound(folder / file);
    } catch (const std::runtime_error& error) {
        report(error);
    }
    return it->second = m_audio.createStereo(std::move(samples));
}

}
