#pragma once
#include "Image.h"
#include "Material.h"
#include "Shapes.h"
#include <filesystem>
#include <memory>
#include <string_view>

struct HWND__;

namespace ember {

using MeshId = uint32_t;

struct Renderable {
    MeshId mesh = 0;
    Material material;
    bool castShadow = true;
    bool visible = true;
};

struct PointLight {
    Color color;
    float radius = 8;
    float intensity = 3;
};

struct Camera {
    Vec3 position{0, 5, -10}, target;
    float fovDegrees = 60, nearPlane = 0.1f, farPlane = 400;
};

struct Environment {
    Vec3 sunDirection{0.45f, 0.8f, -0.4f};
    Color sunColor = Color::hex(0xfff0d8);
    float sunIntensity = 2.7f;
    Color skyTop = Color::hex(0x2f78d8), skyHorizon = Color::hex(0xa4d3f7), skyBottom = Color::hex(0x5c8fd0);
    float ambient = 0.5f;
    float fogDensity = 0.0022f;
    float exposure = 0.85f;
    float bloom = 0.35f;
    float shadowRadius = 32;
};

enum class Align { Left, Center, Right };

class Renderer {
public:
    struct Stats {
        int drawCalls = 0, instances = 0;
    };
    static constexpr float uiHeight = 720;

    Renderer();
    ~Renderer();
    void initialize(HWND__* window, int width, int height, bool vsync);
    void resize(int width, int height);

    MeshId createMesh(const MeshData& data);
    TextureId createTexture(const Image& image, bool isColor);  // isColor = false for normal and surface maps

    void draw(MeshId mesh, const Mat4& world, const Material& material, bool castShadow = true);
    void light(Vec3 position, const PointLight& light);

    void rect(float x, float y, float width, float height, Color color);
    void text(std::string_view text, float x, float y, float size, Color color = {}, Align align = Align::Left);
    float textWidth(std::string_view text, float size) const;
    float uiWidth() const;

    void present(const Camera& camera, const Environment& environment, float time);

    void saveScreenshot(std::filesystem::path png);
    Stats stats() const { return m_stats; }

private:
    struct Impl;
    std::unique_ptr<Impl> m;
    Stats m_stats;
};

}
