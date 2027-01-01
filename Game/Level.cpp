// The level. Positions are given as the centre of a block's TOP face, so y is the height you stand at.
// The player can clear gaps of about 4 units and climb about 2 with a single jump.
#include "SkyHopper.h"

namespace {
const Color Grass = Color::hex(0x86d65a), DarkGrass = Color::hex(0x62bd68), HighGrass = Color::hex(0xc6e26a);
}

Entity SkyHopper::block(Engine& engine, Vec3 top, Vec3 size, Material material) {
    const Entity e = engine.scene.create(top - Vec3(0, size.y / 2, 0), {}, size);
    engine.scene.add<Renderable>(e, {engine.meshes.cube, material});
    engine.scene.add<Body>(e, Body::box(size));
    return e;
}

void SkyHopper::island(Engine& engine, Vec3 top, Vec3 size, Color grass) {
    Material ground = m_materials.grass;
    ground.color = grass;
    block(engine, top, size, ground);

    float y = top.y - size.y, shrink = 0.9f;
    for (int layer = 0; layer < 3; ++layer, shrink *= 0.68f) {
        const float height = size.x * 0.11f;
        const Entity e =
            engine.scene.create({top.x, y - height / 2, top.z}, {}, {size.x * shrink, height, size.z * shrink});
        engine.scene.add<Renderable>(e, {engine.meshes.cube, m_materials.rock});
        y -= height;
    }
}

Entity SkyHopper::prop(Engine& engine, ModelId model, Vec3 base, float yaw, float scale) {
    const Entity e = engine.scene.create(base, Quat::yaw(yaw), Vec3(scale));
    engine.scene.add<ModelRenderer>(e, {model});
    return e;
}

void SkyHopper::tree(Engine& engine, Vec3 base, float height) {
    const float scale = height / engine.assets.get(m_models.tree).size().y;
    prop(engine, m_models.tree, base, base.x * 2 + base.z, scale);
    const Vec3 trunk{0.35f, height * 0.4f, 0.35f};
    engine.scene.add<Body>(engine.scene.create(base + Vec3(0, trunk.y / 2, 0)), Body::box(trunk));
}

void SkyHopper::windmill(Engine& engine, Vec3 base, float yaw) {
    Scene& s = engine.scene;
    const Entity mill = prop(engine, m_models.windmill, base, yaw, 1.15f);
    const Entity blades = prop(engine, m_models.blades, {0, 2.75f, 1.4f});
    s.get<Transform>(blades).parent = mill;
    s.add<Spin>(blades, {0.7f});
    s.add<Body>(s.create(base + Vec3(0, 2, 0)), Body::box({2.3f, 4, 2.3f}));
}

void SkyHopper::lantern(Engine& engine, Vec3 base) {
    Scene& s = engine.scene;
    prop(engine, m_models.lantern, base);
    const Entity glow = s.create(base + Vec3(0, 2.1f, 0));
    s.add<PointLight>(glow, {Color::hex(0xffb55a), 5.5f, 2.5f});
    s.add<Body>(s.create(base + Vec3(0, 1.2f, 0)), Body::box({0.35f, 2.4f, 0.35f}));
}

void SkyHopper::gem(Engine& engine, Vec3 ground) {
    Scene& s = engine.scene;
    const Vec3 position = ground + Vec3(0, 0.9f, 0);
    const Entity e = s.create(position, {}, {0.55f, 0.85f, 0.55f});
    Material material{Color::hex(0x35e0ff), 0.15f};
    material.emissive = 0.9f;
    s.add<Renderable>(e, {engine.meshes.octahedron, material});
    s.add<Body>(e, Body::sphere(0.6f).asSensor());
    s.add<PointLight>(e, {Color::hex(0x35e0ff), 4.0f, 2.0f});
    s.add<Gem>(e, {position, float(m_gemsTotal)});
    ++m_gemsTotal;
}

void SkyHopper::enemy(Engine& engine, Vec3 a, Vec3 b, float period) {
    Scene& s = engine.scene;
    const Vec3 up{0, 0.5f, 0};
    const Entity e = s.create(a + up);
    s.add<Renderable>(e, {engine.meshes.sphere, {Color::hex(0xd8334a), 0.4f}});
    s.add<Body>(e, Body::sphere(0.5f).asSensor());
    s.add<Enemy>(e, {a + up, b + up, period, 0});
    for (int i = 0; i < 8; ++i) {
        const float angle = 2 * Pi * i / 8;
        const Vec3 out{std::sin(angle), -0.1f, std::cos(angle)};
        const Entity spike =
            s.create(out * 0.55f, Quat::yaw(angle) * Quat::axisAngle({1, 0, 0}, Pi / 2), {0.22f, 0.35f, 0.22f});
        s.add<Renderable>(spike, {engine.meshes.cone, {Color::hex(0xf5ead8), 0.5f}});
        s.get<Transform>(spike).parent = e;
    }
}

void SkyHopper::buildLevel(Engine& engine) {
    Scene& s = engine.scene;
    const auto checkpoint = [&](Vec3 center, Vec3 size) {
        const Entity e = s.create(center + Vec3(0, 1, 0));
        s.add<Body>(e, Body::box({size.x, 2, size.z}).asSensor());
        s.add<Checkpoint>(e, {center + Vec3(0, 1, 0)});
    };
    const auto mover = [&](Vec3 a, Vec3 b, float period) {
        const Entity e = block(engine, a, {3.5f, 0.5f, 3.5f}, m_materials.metal);
        const Vec3 down{0, -0.25f, 0};
        s.add<Mover>(e, {a + down, b + down, period, 0});
        return e;
    };

    island(engine, {0, 0, 0}, {14, 1, 14}, Grass);
    checkpoint({0, 0, 0}, {14, 1, 14});
    windmill(engine, {-5.2f, 0, 5.3f}, 2.5f);
    tree(engine, {-5, 0, -5}, 4.6f);
    tree(engine, {5.3f, 0, 5.2f}, 3.4f);
    prop(engine, m_models.rocks, {5.6f, 0, -5.2f}, 0.6f, 1.3f);
    prop(engine, m_models.flowers, {2.2f, 0, 4.6f}, 1, 1.2f);
    prop(engine, m_models.flowers, {-2.2f, 0, -5.4f}, 2, 1.4f);
    prop(engine, m_models.flowers, {5.8f, 0, -1.8f}, 4, 1.1f);
    gem(engine, {4, 0, -3});
    gem(engine, {-4, 0, 3});
    for (Vec3 p : {Vec3(4.6f, 0.5f, 1), Vec3(5.7f, 0.5f, 1), Vec3(5.15f, 1.55f, 1)}) {
        const Entity e = prop(engine, m_models.crate, p);
        Body b = Body::box(Vec3(1), 0.4f);
        b.restitution = 0.1f;
        s.add<Body>(e, b);
    }
    for (int i = 0; i < 2; ++i) {
        const Entity e = s.create({-2.0f + i * 1.4f, 1.5f, -4.5f}, {}, Vec3(0.9f));
        s.add<Renderable>(e, {engine.meshes.sphere, {i ? Color::hex(0xff6fae) : Color::hex(0xffd84a), 0.3f}});
        Body b = Body::sphere(0.45f, 0.2f);
        b.restitution = 0.75f, b.friction = 0.2f;
        s.add<Body>(e, b);
    }

    block(engine, {-11, 0.7f, 0}, {4, 1, 4}, m_materials.stone);
    gem(engine, {-11, 0.7f, 0});
    block(engine, {-17, 1.7f, 3}, {4, 1, 4}, m_materials.stone);
    gem(engine, {-17, 1.7f, 3});

    block(engine, {0, 0.5f, 11}, {4, 1, 4}, m_materials.stone);
    gem(engine, {0, 0.5f, 11});
    block(engine, {0, 1.5f, 17}, {4, 1, 4}, m_materials.stone);
    gem(engine, {0, 1.5f, 17});
    prop(engine, m_models.sign, {0.2f, 1.5f, 18.6f}, Pi);
    lantern(engine, {-1.6f, 1.5f, 18.6f});
    platformA = mover({5, 1.5f, 17}, {13, 1.5f, 17}, 7);

    island(engine, {22, 1.5f, 17}, {12, 1, 12}, DarkGrass);
    checkpoint({17.5f, 1.5f, 17}, {3, 1, 12});
    tree(engine, {17.3f, 1.5f, 21.8f}, 3.6f);
    tree(engine, {26.6f, 1.5f, 12.4f}, 4.4f);
    gem(engine, {19, 1.5f, 13});
    gem(engine, {23, 1.5f, 21});
    gem(engine, {23, 1.5f, 17});
    prop(engine, m_models.rocks, {27, 1.5f, 21.9f}, 2, 1.5f);
    prop(engine, m_models.flowers, {20.5f, 1.5f, 22.2f}, 3, 1.5f);
    prop(engine, m_models.flowers, {22, 1.5f, 11.8f}, 5, 1.3f);
    lantern(engine, {27.4f, 1.5f, 15});
    enemy(engine, {20, 1.5f, 19.2f}, {26, 1.5f, 19.2f}, 5);
    enemy(engine, {21, 1.5f, 14.6f}, {26, 1.5f, 14.6f}, 4);

    Material glow{Color::hex(0xff5fa2), 0.4f};
    glow.emissive = 0.6f;
    s.add<BouncePad>(block(engine, {26.8f, 1.8f, 17}, {1.8f, 0.3f, 1.8f}, glow), {20});

    island(engine, {32.5f, 7.5f, 17}, {5, 1, 5}, HighGrass);
    gem(engine, {32.5f, 7.5f, 17});
    prop(engine, m_models.sign, {34.5f, 7.5f, 18.3f}, -Pi / 2);
    block(engine, {32.5f, 6.5f, 9}, {4, 1, 4}, m_materials.stone);
    gem(engine, {32.5f, 6.5f, 9});
    elevator = mover({32.5f, 6.5f, 2}, {32.5f, 11.5f, 2}, 7);

    island(engine, {32.5f, 11.5f, -9}, {12, 1, 12}, Grass);
    checkpoint({32.5f, 11.5f, -5}, {12, 1, 3});
    tree(engine, {28, 11.5f, -13}, 4.0f);
    tree(engine, {37, 11.5f, -5}, 3.2f);
    gem(engine, {32.5f, 11.5f, -8});
    lantern(engine, {30, 11.5f, -13});
    lantern(engine, {35, 11.5f, -13});
    prop(engine, m_models.rocks, {37.3f, 11.5f, -13.6f}, 1, 1.6f);
    prop(engine, m_models.flowers, {28, 11.5f, -5}, 2, 1.5f);
    enemy(engine, {28.5f, 11.5f, -10}, {36.5f, 11.5f, -10}, 5);

    m_portal = s.create({32.5f, 13.3f, -13}, {}, {3.2f, 3.2f, 3.2f});
    s.add<Renderable>(m_portal, {engine.meshes.torus, m_materials.stone});
    s.add<Body>(m_portal, Body::box({1.8f, 3.0f, 0.8f}).asSensor());
    s.add<PointLight>(m_portal, {Color::hex(0xb06bff), 9.0f, 0.0f});
    s.add<Portal>(m_portal);

    for (int i = 0; i < 14; ++i) {
        const float angle = i * 2.4f, distance = 32.0f + (i * 37 % 40);
        const Vec3 p{15 + std::sin(angle) * distance, -9.0f + (i * 29 % 34), 4 + std::cos(angle) * distance};
        for (int part = 0; part < 3; ++part) {
            const float size = 6.5f - part * 1.5f;
            const Entity e = s.create(p + Vec3(part * 3.2f, part == 1 ? 0.7f : 0.0f, part * 0.8f), {},
                                      {size * 1.5f, size * 0.55f, size});
            Material white{Color::hex(0xffffff), 1.0f};
            white.emissive = 0.25f;
            s.add<Renderable>(e, {engine.meshes.sphere, white, false});
            s.add<Cloud>(e, {0.35f + (i % 3) * 0.2f});
        }
    }
}
