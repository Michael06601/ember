#include "SkyHopper.h"

namespace {
constexpr float RunSpeed = 7, GroundAcceleration = 60, AirAcceleration = 26;
constexpr float JumpSpeed = 11, AirJumpSpeed = 9.5f;
constexpr float CoyoteTime = 0.1f;
constexpr float JumpBuffer = 0.12f;
constexpr float FallLimit = -14;

float pingPong(float time, float period) { return 0.5f - 0.5f * std::cos(2 * Pi * time / period); }

std::string clockText(float seconds) {
    return std::format("{}:{:04.1f}", int(seconds) / 60, std::fmod(seconds, 60.0f));
}
}

void SkyHopper::loadAssets(Engine& engine) {
    Assets& a = engine.assets;
    m_models = {a.model("models/tree.glb"),     a.model("models/crate.glb"),   a.model("models/lantern.glb"),
                a.model("models/rocks.glb"),    a.model("models/flowers.glb"), a.model("models/sign.obj"),
                a.model("models/windmill.glb"), a.model("models/blades.glb")};
    m_sounds.gem = a.sound("sounds/gem.wav");
    m_sounds.music = a.sound("sounds/music.wav");

    const auto textured = [&](const std::string& name, Color color, float roughness, float tiling) {
        Material m{color, roughness};
        m.colorTexture = a.texture("textures/" + name + ".png");
        m.normalTexture = a.normalMap("textures/" + name + "_normal.png");
        m.tiling = tiling;
        return m;
    };
    m_materials.grass = textured("grass", {}, 0.95f, 0.3f);
    m_materials.rock = textured("rock", Color::hex(0xb89478), 0.95f, 0.3f);
    m_materials.stone = textured("bricks", Color::hex(0xb9bdca), 0.85f, 0.5f);
    m_materials.metal = textured("metal", {}, 0.45f, 0);
}

void SkyHopper::onStart(Engine& engine) {
    loadAssets(engine);
    Audio& a = engine.audio;
    m_sounds.jump = a.tone({260, 560, 0.16f, Wave::Triangle, 0.35f});
    m_sounds.doubleJump = a.tone({420, 880, 0.16f, Wave::Triangle, 0.35f});
    m_sounds.land = a.tone({120, 60, 0.1f, Wave::Sine, 0.5f});
    m_sounds.hurt = a.tone({330, 90, 0.3f, Wave::Square, 0.25f});
    m_sounds.stomp = a.tone({600, 120, 0.18f, Wave::Square, 0.25f});
    m_sounds.bounce = a.tone({180, 900, 0.3f, Wave::Sine, 0.45f});
    m_sounds.portalOpen = a.melody({{392, 392, 0.12f, Wave::Triangle, 0.35f},
                                    {523, 523, 0.12f, Wave::Triangle, 0.35f},
                                    {784, 784, 0.4f, Wave::Triangle, 0.35f}});
    m_sounds.win = a.melody({{523, 523, 0.14f, Wave::Triangle, 0.4f},
                             {659, 659, 0.14f, Wave::Triangle, 0.4f},
                             {784, 784, 0.14f, Wave::Triangle, 0.4f},
                             {1047, 1047, 0.7f, Wave::Triangle, 0.4f}});

    engine.audio.playMusic(m_sounds.music, 0.35f);

    m_demo = engine.hasArgument(L"--demo");
    startGame(engine);
    setState(engine, m_demo ? State::Playing : State::Title);
}

void SkyHopper::startGame(Engine& engine) {
    engine.scene.clear();
    engine.particles.clear();
    m_gems = m_gemsTotal = 0;
    m_hearts = MaxHearts;
    m_runTime = 0;
    m_jumpBuffer = m_coyote = m_invulnerable = m_facing = m_squash = m_fallSpeed = 0;
    m_airJump = m_rising = false;
    m_carried = {};
    m_yaw = 0, m_pitch = 0.45f;
    buildLevel(engine);
    createPlayer(engine, {0, 1, -2});
    m_checkpoint = m_focus = {0, 1, -2};
    if (m_demo) m_bot.start(*this);
}

void SkyHopper::createPlayer(Engine& engine, Vec3 position) {
    Scene& s = engine.scene;
    player = s.create(position);
    s.add<Renderable>(player, {engine.meshes.sphere, {Color::hex(0xff7a2e), 0.35f}});
    Body body = Body::sphere(PlayerRadius, 1);
    body.friction = 0;
    s.add<Body>(player, body);

    const auto part = [&](Vec3 offset, Vec3 size, Color color) {
        const Entity e = s.create(offset, {}, size);
        s.add<Renderable>(e, {engine.meshes.sphere, {color, 0.2f}});
        s.get<Transform>(e).parent = player;
    };
    for (float side : {-1.0f, 1.0f}) {
        part({side * 0.17f, 0.14f, 0.4f}, {0.24f, 0.3f, 0.2f}, Color::hex(0xffffff));
        part({side * 0.16f, 0.14f, 0.485f}, {0.11f, 0.16f, 0.08f}, Color::hex(0x1c1a26));
        part({side * 0.24f, -0.46f, 0.06f}, {0.3f, 0.18f, 0.42f}, Color::hex(0x5a3423));
    }
}

void SkyHopper::setState(Engine& engine, State state) {
    m_state = state;
    engine.timeScale = state == State::Paused ? 0.0f : 1.0f;
    engine.window.captureMouse(state == State::Playing && !m_demo);
}

void SkyHopper::onUpdate(Engine& engine, float dt) {
    Input& in = engine.input;
    if (in.pressed(Key::M)) engine.audio.setMuted(!engine.audio.muted());

    if (m_demo && in.pressed(Key::Escape)) engine.quit();
    switch (m_demo ? State::Playing : m_state) {
    case State::Title:
        if (in.pressed(Key::Enter) || in.pressed(Key::Space) || in.pressed(Key::MouseLeft)) {
            startGame(engine);
            setState(engine, State::Playing);
            return;
        }
        if (in.pressed(Key::Escape)) engine.quit();
        break;
    case State::Playing:
        if (m_state == State::Playing) m_runTime += dt;
        if (m_demo) break;
        if (in.pressed(Key::Escape) || !engine.window.focused()) setState(engine, State::Paused);
        if (in.pressed(Key::R)) startGame(engine);
        if (in.pressed(Key::Space)) m_jumpBuffer = JumpBuffer;
        break;
    case State::Paused:
        if (in.pressed(Key::Escape) || in.pressed(Key::Enter) || in.pressed(Key::MouseLeft))
            setState(engine, State::Playing);
        else if (in.pressed(Key::R))
            startGame(engine), setState(engine, State::Playing);
        else if (in.pressed(Key::Q))
            engine.quit();
        break;
    case State::Won:
        if (in.pressed(Key::Enter) || in.pressed(Key::R)) startGame(engine), setState(engine, State::Playing);
        if (in.pressed(Key::Escape)) engine.quit();
        break;
    }

    if (m_state == State::Playing && !m_demo) {
        m_yaw += in.mouseDelta.x * 0.0028f + in.axis(Key::Left, Key::Right) * 2.4f * dt;
        m_pitch += in.mouseDelta.y * 0.0028f + in.axis(Key::Up, Key::Down) * 1.6f * dt;
        m_pitch = std::clamp(m_pitch, -0.35f, 1.35f);
        m_distance = std::clamp(m_distance - in.wheelDelta, 4.0f, 18.0f);
    }

    if (m_state == State::Paused) return;
    const float time = engine.time();
    const bool open = m_gems >= GemsToWin;
    Scene& s = engine.scene;
    s.each<Gem, Transform>([&](Entity, Gem& g, Transform& t) {
        t.position = t.previousPosition = g.home + Vec3(0, std::sin(time * 2.5f + g.phase) * 0.12f, 0);
        t.rotation = t.previousRotation = Quat::yaw(time * 2 + g.phase);
    });
    s.each<Cloud, Transform>([&](Entity, Cloud& c, Transform& t) {
        t.position.x += c.speed * dt;
        if (t.position.x > 95) t.position.x -= 160;
        t.previousPosition = t.position;
    });
    s.each<Spin, Transform>([&](Entity, Spin& spin, Transform& t) {
        t.rotation = t.previousRotation = Quat::axisAngle({0, 0, 1}, time * spin.speed);
    });
    s.each<Portal, Transform, Renderable>([&](Entity e, Portal&, Transform& t, Renderable& r) {
        if (!open) return;
        t.rotation = t.previousRotation = Quat::axisAngle({0, 0, 1}, time);
        r.material.color = Color::hex(0xb06bff);
        r.material.emissive = 1.1f + std::sin(time * 4) * 0.3f;
        s.get<PointLight>(e).intensity = 4;
    });
}

Controls SkyHopper::readControls(Engine& engine) const {
    const Input& in = engine.input;
    const Vec3 forward{std::sin(m_yaw), 0, std::cos(m_yaw)}, right{forward.z, 0, -forward.x};
    Controls c;
    c.move = forward * in.axis(Key::S, Key::W) + right * in.axis(Key::A, Key::D);
    if (length(c.move) > 1) c.move = normalize(c.move);
    c.jumpHeld = in.down(Key::Space);
    return c;
}

void SkyHopper::onFixedUpdate(Engine& engine, float dt) {
    Scene& s = engine.scene;
    s.each<Mover, Body, Transform>([&](Entity, Mover& m, Body& b, Transform& t) {
        // Physics moves the body by velocity * dt, which lands it exactly on the path and lets it carry riders.
        m.phase += dt;
        b.velocity = (lerp(m.a, m.b, pingPong(m.phase, m.period)) - t.position) / dt;
    });
    s.each<Enemy, Body, Transform>([&](Entity, Enemy& e, Body& b, Transform& t) {
        e.phase += dt;
        b.velocity = (lerp(e.a, e.b, pingPong(e.phase, e.period)) - t.position) / dt;
        t.rotation = Quat::yaw(e.phase * 3);
    });

    Controls controls;
    if (m_state == State::Playing) controls = m_demo ? m_bot.think(*this, engine, dt) : readControls(engine);
    if (controls.jumpPressed) m_jumpBuffer = JumpBuffer;
    movePlayer(engine, controls, dt);

    if (m_state == State::Playing && m_demo && m_bot.stuck()) {
        const Vec3 p = s.get<Transform>(player).position;
        log("Demo: FAILED at step {} at ({:.1f}, {:.1f}, {:.1f}) with {} gems after {:.1f} s", m_bot.leg(), p.x, p.y,
            p.z, m_gems, m_runTime);
        engine.quit(2);
    }
}

void SkyHopper::movePlayer(Engine& engine, const Controls& controls, float dt) {
    Body& body = engine.scene.get<Body>(player);
    Transform& t = engine.scene.get<Transform>(player);

    if (body.grounded) {
        if (m_coyote < CoyoteTime && m_fallSpeed < -4) {
            engine.audio.play(m_sounds.land, saturate(-m_fallSpeed / 20));
            m_squash = std::max(m_squash, saturate(-m_fallSpeed / 22));
        }
        m_coyote = CoyoteTime;
        m_airJump = true;
        m_rising = false;
        m_carried = body.groundVelocity;
    } else {
        m_coyote -= dt;
    }
    m_fallSpeed = body.velocity.y;

    const Vec3 wanted = controls.move * RunSpeed + flat(m_carried);
    const Vec3 run =
        moveTowards(flat(body.velocity), wanted, (body.grounded ? GroundAcceleration : AirAcceleration) * dt);
    body.velocity = {run.x, body.velocity.y, run.z};

    m_jumpBuffer -= dt;
    if (m_jumpBuffer > 0 && (m_coyote > 0 || m_airJump)) {
        const bool fromGround = m_coyote > 0;
        body.velocity.y = fromGround ? JumpSpeed + std::max(m_carried.y, 0.0f) : AirJumpSpeed;
        engine.audio.play(fromGround ? m_sounds.jump : m_sounds.doubleJump);
        engine.particles.burst(t.position - Vec3(0, 0.45f, 0), fromGround ? 6 : 12, Color::hex(0xffffff), 2.5f, 0.12f,
                               0.3f);
        if (!fromGround) m_airJump = false;
        m_jumpBuffer = 0, m_coyote = 0;
        m_rising = true;
        m_squash = -0.5f;
    }
    if (m_rising && !controls.jumpHeld && body.velocity.y > 4) body.velocity.y = damp(body.velocity.y, 4, 18, dt);
    if (body.velocity.y <= 0) m_rising = false;

    if (length(controls.move) > 0.1f) {
        float turn = std::remainder(std::atan2(controls.move.x, controls.move.z) - m_facing, 2 * Pi);
        m_facing += turn * (1 - std::exp(-14 * dt));
    }
    t.rotation = Quat::yaw(m_facing);
    m_squash = damp(m_squash, 0, 9, dt);
    t.scale = {1 + m_squash * 0.3f, 1 - m_squash * 0.4f, 1 + m_squash * 0.3f};

    m_invulnerable -= dt;
    const bool blink = m_invulnerable > 0 && std::fmod(m_invulnerable, 0.2f) > 0.1f;
    engine.scene.get<Renderable>(player).visible = !blink;

    if (t.position.y < FallLimit) {
        engine.audio.play(m_sounds.hurt);
        respawn(engine);
    }
}

void SkyHopper::respawn(Engine& engine) {
    engine.scene.get<Transform>(player).teleport(m_checkpoint);
    engine.scene.get<Body>(player).velocity = {};
    m_hearts = MaxHearts;
    m_carried = {};
    m_invulnerable = 1;
    m_focus = m_checkpoint;
}

void SkyHopper::hurt(Engine& engine, Vec3 away) {
    if (m_invulnerable > 0 || m_state != State::Playing) return;
    engine.audio.play(m_sounds.hurt);
    m_invulnerable = 1.3f;
    if (--m_hearts <= 0) {
        respawn(engine);
        return;
    }
    Body& body = engine.scene.get<Body>(player);
    body.velocity = normalize(flat(away), {0, 0, -1}) * 8 + Vec3(0, 6, 0);
    m_rising = false;
}

void SkyHopper::onContact(Engine& engine, const Contact& contact) {
    if (!(contact.a == player) && !(contact.b == player)) return;
    const Entity other = contact.a == player ? contact.b : contact.a;
    const float below = contact.a == player ? -contact.normal.y : contact.normal.y;
    Scene& s = engine.scene;
    Transform& t = s.get<Transform>(player);
    Body& body = s.get<Body>(player);

    if (s.has<Gem>(other)) {
        const Vec3 position = s.get<Transform>(other).position;
        s.remove<Gem>(other);
        s.destroy(other);
        ++m_gems;
        engine.audio.play(m_sounds.gem, 1, 1 + m_gems * 0.03f);
        engine.particles.burst(position, 18, Color::hex(0x35e0ff), 5);
        if (m_gems == GemsToWin) engine.audio.play(m_sounds.portalOpen);
    } else if (s.has<Enemy>(other)) {
        const Vec3 position = s.get<Transform>(other).position;
        if (body.velocity.y < -1 && t.position.y > position.y + 0.3f) {
            s.remove<Enemy>(other);
            s.destroy(other);
            body.velocity.y = 10;
            m_airJump = true;
            engine.audio.play(m_sounds.stomp);
            engine.particles.burst(position, 24, Color::hex(0xff4a5c), 6, 0.2f, 1);
        } else {
            hurt(engine, t.position - position);
        }
    } else if (const BouncePad* pad = s.tryGet<BouncePad>(other)) {
        if (below > 0.5f) {
            body.velocity.y = pad->speed;
            m_coyote = 0, m_airJump = true, m_rising = false;
            m_squash = -0.8f;
            engine.audio.play(m_sounds.bounce);
            engine.particles.burst(t.position, 16, Color::hex(0xff5fa2), 6);
        }
    } else if (const Checkpoint* checkpoint = s.tryGet<Checkpoint>(other)) {
        m_checkpoint = checkpoint->spawn;
    } else if (s.has<Portal>(other) && m_gems >= GemsToWin && m_state == State::Playing) {
        if (!m_demo && (m_bestTime == 0 || m_runTime < m_bestTime)) m_bestTime = m_runTime;
        engine.audio.play(m_sounds.win);
        for (Color c : {Color::hex(0xb06bff), Color::hex(0xffd84a), Color::hex(0x35e0ff)})
            engine.particles.burst(s.get<Transform>(other).position, 50, c, 11, 0.25f);
        log("Finished in {:.1f} s with {} of {} gems and {} hearts", m_runTime, m_gems, m_gemsTotal, m_hearts);
        setState(engine, State::Won);
    }
}

void SkyHopper::onLateUpdate(Engine& engine, float dt) {
    if (m_state == State::Title) {
        const float angle = engine.time() * 0.08f + 3.6f;
        engine.camera.target = {14, 3, 4};
        engine.camera.position = Vec3(14, 17, 4) + Vec3(std::sin(angle), 0, std::cos(angle)) * 38;
        engine.environment.shadowRadius = 45;
        return;
    }
    engine.environment.shadowRadius = 26;
    if (m_demo) {
        const Vec3 v = flat(engine.scene.get<Body>(player).velocity);
        if (length(v) > 2) m_yaw += std::remainder(std::atan2(v.x, v.z) - m_yaw, 2 * Pi) * (1 - std::exp(-1.5f * dt));
    }
    if (m_state == State::Won) m_yaw += 0.25f * dt;

    const Vec3 head = engine.renderPosition(player) + Vec3(0, 0.9f, 0);
    m_focus = {damp(m_focus.x, head.x, 18, dt), damp(m_focus.y, head.y, 9, dt), damp(m_focus.z, head.z, 18, dt)};
    const Vec3 back{-std::sin(m_yaw) * std::cos(m_pitch), std::sin(m_pitch), -std::cos(m_yaw) * std::cos(m_pitch)};

    float distance = m_distance;
    if (const auto hit = engine.physics.raycast(engine.scene, m_focus, back, m_distance, player))
        distance = std::max(hit->distance - 0.3f, 1.2f);
    m_actualDistance = distance < m_actualDistance ? distance : damp(m_actualDistance, distance, 5, dt);
    engine.camera.target = m_focus;
    engine.camera.position = m_focus + back * m_actualDistance;
}

void SkyHopper::onGui(Engine& engine) {
    Renderer& r = engine.renderer;
    const float w = r.uiWidth(), mid = w / 2;
    const Color white{}, shade{0.03f, 0.05f, 0.12f, 0.6f}, cyan = Color::hex(0x8cecff), gold = Color::hex(0xffd84a);
    const auto centered = [&](std::string_view text, float y, float size, Color color) {
        r.text(text, mid + 2, y + 2, size, {0, 0, 0, 0.5f}, Align::Center);
        r.text(text, mid, y, size, color, Align::Center);
    };

    if (m_state == State::Title) {
        centered("SKY HOPPER", 130, 92, white);
        centered(std::format("Collect {} gems, then reach the portal", GemsToWin), 245, 26, cyan);
        r.rect(mid - 260, 450, 520, 190, shade);
        centered("Press Enter to play", 464, 32, gold);
        centered("WASD  move        Space  jump, again in the air", 518, 20, white);
        centered("Mouse or arrow keys  look        Wheel  zoom", 546, 20, white);
        centered("F11  fullscreen      M  mute      F3  stats", 574, 20, white);
        centered("Esc  quit", 602, 20, white);
        return;
    }

    const bool open = m_gems >= GemsToWin;
    r.rect(20, 642, 250, 58, shade);
    r.text(std::format("Gems {} / {}", m_gems, m_gemsTotal), 34, 645, 26, cyan);
    r.text(open ? "The portal is open!" : std::format("{} more to open the portal", GemsToWin - m_gems), 34, 675, 16,
           open ? gold : white);

    r.rect(w - 190, 642, 170, 58, shade);
    r.text(clockText(m_runTime), w - 34, 645, 26, white, Align::Right);
    for (int i = 0; i < MaxHearts; ++i)
        r.rect(w - 34 - 18 - i * 24.0f, 680, 18, 10, i < m_hearts ? Color::hex(0xff4a5c) : Color{1, 1, 1, 0.2f});

    if (m_state == State::Paused) {
        r.rect(0, 0, w, Renderer::uiHeight, {0.02f, 0.04f, 0.1f, 0.6f});
        centered("Paused", 220, 64, white);
        centered("Esc  continue", 340, 26, white);
        centered("R  restart", 376, 26, white);
        centered("Q  quit", 412, 26, white);
    } else if (m_state == State::Won) {
        r.rect(mid - 280, 90, 560, 220, shade);
        centered("You made it!", 102, 60, gold);
        centered(std::format("Time {}     Gems {} / {}", clockText(m_runTime), m_gems, m_gemsTotal), 190, 26, white);
        if (m_bestTime > 0) centered(std::format("Best time this session {}", clockText(m_bestTime)), 226, 20, cyan);
        centered("Enter  play again     Esc  quit", 264, 20, white);
    } else if (m_demo) {
        centered("Demo", 20, 22, {1, 1, 1, 0.7f});
    }
}
