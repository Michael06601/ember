#include "Engine.h"
#include <windows.h>
#include <objbase.h>
#include <shellapi.h>
#include <chrono>
#pragma comment(lib, "shell32.lib")

namespace ember {

bool Engine::hasArgument(std::wstring_view name) const {
    return std::find(m_arguments.begin(), m_arguments.end(), name) != m_arguments.end();
}

std::wstring Engine::argumentValue(std::wstring_view name) const {
    const auto it = std::find(m_arguments.begin(), m_arguments.end(), name);
    return it != m_arguments.end() && it + 1 != m_arguments.end() ? *(it + 1) : L"";
}

void Engine::drawScene() {
    scene.each<Renderable>([&](Entity e, Renderable& r) {
        if (r.visible) renderer.draw(r.mesh, scene.worldMatrix(e, m_alpha), r.material, r.castShadow);
    });
    scene.each<ModelRenderer>([&](Entity e, ModelRenderer& r) {
        if (!r.visible) return;
        const Mat4 world = scene.worldMatrix(e, m_alpha);
        for (const auto& part : assets.get(r.model).parts) {
            Material material = part.material;
            const Color c = material.color;
            material.color = {c.r * r.tint.r, c.g * r.tint.g, c.b * r.tint.b, c.a * r.tint.a};
            renderer.draw(part.mesh, world, material, r.castShadow);
        }
    });
    scene.each<PointLight>([&](Entity e, PointLight& l) { renderer.light(renderPosition(e), l); });
    particles.draw(renderer, meshes.cube);
}

void Engine::drawStats() {
    const auto s = renderer.stats();
    renderer.rect(8, 8, 300, 62, {0, 0, 0, 0.55f});
    renderer.text(std::format("{:.0f} fps   {:.2f} ms", m_fps, m_fps > 0 ? 1000 / m_fps : 0), 18, 12, 20);
    renderer.text(std::format("{} entities   {} instances   {} draws", scene.count(), s.instances, s.drawCalls), 18, 40,
                  16);
}

int Engine::run(Game& game, const EngineConfig& config) {
    int count = 0;
    if (LPWSTR* list = CommandLineToArgvW(GetCommandLineW(), &count)) {
        m_arguments.assign(list + 1, list + count);
        LocalFree(list);
    }
    // Automated runs use fixed 1/60 s frames and no input, so their results are repeatable.
    const std::wstring frameText = argumentValue(L"--frames"), screenshotPath = argumentValue(L"--screenshot");
    const int frameLimit = frameText.empty() ? 0 : _wtoi(frameText.c_str());

    window.create(config.title, config.width, config.height, !frameLimit);
    renderer.initialize(window.handle(), window.width(), window.height(),
                        config.vsync && !frameLimit && !hasArgument(L"--no-vsync"));
    meshes.cube = renderer.createMesh(shapes::cube());
    meshes.sphere = renderer.createMesh(shapes::sphere());
    meshes.cylinder = renderer.createMesh(shapes::cylinder());
    meshes.cone = renderer.createMesh(shapes::cone());
    meshes.octahedron = renderer.createMesh(shapes::octahedron());
    meshes.torus = renderer.createMesh(shapes::torus());
    game.onStart(*this);
    log("Engine: started with {} entities", scene.count());

    using Clock = std::chrono::steady_clock;
    auto last = Clock::now();
    float accumulator = 0, fpsTime = 0;
    int fpsFrames = 0;

    for (int frame = 1; window.pumpMessages(input) && m_running; ++frame) {
        if (frameLimit) input = {};
        const auto now = Clock::now();
        const float realDt = std::chrono::duration<float>(now - last).count();
        last = now;
        // After a hitch (or a breakpoint) slow down instead of simulating a huge jump.
        const float dt = frameLimit ? 1.0f / 60.0f : std::min(realDt, 0.1f);
        m_time += dt;

        fpsTime += realDt, ++fpsFrames;
        if (fpsTime >= 0.5f) m_fps = fpsFrames / fpsTime, fpsTime = 0, fpsFrames = 0;

        if (input.pressed(Key::F3)) m_showStats = !m_showStats;
        if (input.pressed(Key::F11)) window.toggleFullscreen();
        if (input.pressed(Key::F9))
            renderer.saveScreenshot(exeFolder() / std::format("screenshot-{}.png", GetTickCount64()));

        game.onUpdate(*this, dt);

        accumulator += dt * timeScale;
        while (accumulator >= FixedStep) {
            accumulator -= FixedStep;
            scene.each<Transform>([](Entity, Transform& t) { t.snapshot(); });
            game.onFixedUpdate(*this, FixedStep);
            physics.step(scene, FixedStep);
            for (const Contact& c : physics.contacts())
                if (scene.valid(c.a) && scene.valid(c.b)) game.onContact(*this, c);
            scene.flushDestroyed();
        }
        m_alpha = accumulator / FixedStep;
        particles.update(dt * timeScale);
        game.onLateUpdate(*this, dt);

        if (window.width() == 0 || window.height() == 0) {
            Sleep(20);
            continue;
        }
        if (frameLimit && frame != frameLimit && m_running && frame % 30 != 0) continue;

        renderer.resize(window.width(), window.height());
        drawScene();
        game.onGui(*this);
        if (m_showStats) drawStats();
        if (frameLimit && (frame == frameLimit || !m_running)) {
            if (!screenshotPath.empty()) renderer.saveScreenshot(screenshotPath);
            m_running = false;
        }
        renderer.present(camera, environment, m_time);
    }
    if (frameLimit && !m_exitCode && assets.failures()) return 3;
    return m_exitCode;
}

int run(Game& game, const EngineConfig& config) {
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    int code = 1;
    try {
        code = std::make_unique<Engine>()->run(game, config);
    } catch (const std::exception& error) {
        logMessage(std::string("Stopped: ") + error.what());
        MessageBoxA(nullptr, error.what(), "The game had to stop", MB_OK | MB_ICONERROR);
    }
    if (SUCCEEDED(com)) CoUninitialize();
    return code;
}

}
