// Each frame:  onUpdate(dt) -> [onFixedUpdate, physics, onContact] x N -> onLateUpdate(dt) -> draw -> onGui
#pragma once
#include "Assets.h"
#include "Audio.h"
#include "Input.h"
#include "Log.h"
#include "Particles.h"
#include "Physics.h"
#include "Renderer.h"
#include "Scene.h"
#include "Window.h"
#include <string>
#include <vector>

namespace ember {

class Engine;

class Game {
public:
    virtual ~Game() = default;
    virtual void onStart(Engine&) {}
    virtual void onUpdate(Engine&, float /*dt*/) {}
    virtual void onFixedUpdate(Engine&, float /*dt*/) {}
    virtual void onContact(Engine&, const Contact&) {}
    virtual void onLateUpdate(Engine&, float /*dt*/) {}
    virtual void onGui(Engine&) {}
};

struct EngineConfig {
    std::wstring title = L"Ember";
    int width = 1280, height = 720;
    bool vsync = true;
};

class Engine {
public:
    static constexpr float FixedStep = 1.0f / 120.0f;

    Window window;
    Input input;
    Renderer renderer;
    Audio audio;
    Assets assets{renderer, audio};
    Scene scene;
    Physics physics;
    Particles particles;
    Camera camera;
    Environment environment;

    struct {
        MeshId cube, sphere, cylinder, cone, octahedron, torus;
    } meshes{};

    float timeScale = 1;

    float time() const { return m_time; }
    float fps() const { return m_fps; }
    void quit(int exitCode = 0) { m_running = false, m_exitCode = exitCode; }

    Vec3 renderPosition(Entity e) { return scene.worldMatrix(e, m_alpha).point({}); }

    bool hasArgument(std::wstring_view name) const;
    std::wstring argumentValue(std::wstring_view name) const;

    int run(Game& game, const EngineConfig& config);

private:
    void drawScene();
    void drawStats();

    std::vector<std::wstring> m_arguments;
    bool m_running = true, m_showStats = false;
    int m_exitCode = 0;
    float m_time = 0, m_alpha = 1, m_fps = 0;
};

int run(Game& game, const EngineConfig& config);

}
