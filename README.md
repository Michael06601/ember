# Ember

A small 3D game engine in C++20 for Windows, with a playable demo. It uses only what ships with
Visual Studio and Windows, so there is nothing else to install.

![Sky Hopper, the demo game](docs/screenshot.png)

## Features

- Direct3D 11 renderer: instancing, sun shadows, point lights, HDR, bloom, 4x MSAA and text
- Model, texture and sound files: glTF, OBJ, PNG, JPEG, WAV, MP3 and more, with normal maps
- Entities and components that are plain structs
- Physics for spheres and boxes: bouncing, friction, stacking, moving platforms, sensors and raycasts
- Fixed 120 Hz simulation with smooth rendering at any frame rate
- Music, sound effects from files or generated in code, and particles
- Engine tests, and a bot that plays the demo level from start to finish

## Run it

You need Windows 10 or 11 and Visual Studio with the **Desktop development with C++** workload.
Tested with Visual Studio 2026 on Windows 11. Windows N editions also need the Media Feature Pack for sound files.

Open `Ember.sln` and press **F5**.

| Key | Action | Key | Action |
|---|---|---|---|
| WASD | move | F3 | frame rate and draw counts |
| Space | jump, again in the air | F9 | save a screenshot beside the .exe |
| Mouse / arrows | look | F11 | fullscreen |
| Wheel | zoom | M | mute |
| R | restart | Esc | pause |

## Layout

| Project | What it is |
|---|---|
| `Engine` | the engine, a static library. Shaders are in `Engine/shaders` |
| `Game` | the demo, Sky Hopper. Start with `Level.cpp` to change the level |
| `Tests` | checks for math, entities, physics, meshes and file loading |
| `Tools` | `make_assets.py`, which generates every file in `Game/assets` (needs Python, only to change them) |

## A minimal game

```cpp
#include <Ember/Ember.h>
#include <windows.h>
using namespace ember;

class MyGame : public Game {
    void onStart(Engine& e) override {
        const Entity floor = e.scene.create({0, -0.5f, 0}, {}, {20, 1, 20});
        e.scene.add<Renderable>(floor, {e.meshes.cube, {Color::hex(0x6fbf4a)}});
        e.scene.add<Body>(floor, Body::box({20, 1, 20}));     // no mass: never moves

        const Entity ball = e.scene.create({0, 6, 0});
        e.scene.add<Renderable>(ball, {e.meshes.sphere, {Color::hex(0xff7a2e)}});
        Body body = Body::sphere(0.5f, 1);
        body.restitution = 0.8f;                              // bouncy
        e.scene.add<Body>(ball, body);
    }
    void onUpdate(Engine& e, float) override {
        if (e.input.pressed(Key::Escape)) e.quit();
    }
};

int WINAPI wWinMain(HINSTANCE, HINSTANCE, LPWSTR, int) {
    MyGame game;
    return run(game, {.title = L"My game"});
}
```

## Using your own files

Put files in `Game/assets`. They are copied next to the game when it builds.

```cpp
void onStart(Engine& e) override {
    const Entity tree = e.scene.create({0, 0, 4});
    e.scene.add<ModelRenderer>(tree, {e.assets.model("models/tree.glb")});

    Material grass;
    grass.color = Color::hex(0x86d65a);                   // tints the texture
    grass.colorTexture = e.assets.texture("textures/grass.png");
    grass.normalTexture = e.assets.normalMap("textures/grass_normal.png");
    grass.tiling = 0.3f;                                  // repeats per world unit
    const Entity floor = e.scene.create({0, -0.5f, 0}, {}, {20, 1, 20});
    e.scene.add<Renderable>(floor, {e.meshes.cube, grass});

    e.audio.playMusic(e.assets.sound("sounds/music.wav"), 0.4f);
}
```

| Kind | Formats |
|---|---|
| Models | `.glb`, `.gltf`, `.obj` with `.mtl` |
| Textures | PNG, JPEG, BMP, TIFF, and others Windows can open |
| Sounds | WAV, MP3, M4A, and others Windows can play |

A file that cannot be loaded shows up as a magenta checkerboard (or silence), and `ember.log` says why.

## Current limits

- Physics bodies are spheres and axis-aligned boxes, and they do not rotate.
- Models do not animate, and Draco-compressed glTF files are refused. Re-export those without compression.
- Sounds are loaded whole into memory, so long music uses about 10 MB per minute.
- No see-through materials in 3D (cut-out textures work), and no gamepad support.

## Automated runs

`Game.exe --demo` lets a bot play the level. `--frames N` runs N frames at full speed, drawing only some
of them, then exits. `--screenshot file.png` saves the last one. Exit code 0 means no failure.
`--no-vsync` removes the frame rate cap, for measuring speed with F3. Details go to `ember.log`.
