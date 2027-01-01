#include "SkyHopper.h"

void DemoBot::start(SkyHopper& game) {
    const Entity a = game.platformA, e = game.elevator;
    using enum Kind;
    m_legs = {
        {Walk, {4, 0, -3}, {}},
        {Walk, {-4, 0, 3}, {}},
        {Walk, {0, 0, 6.3f}, {}},
        {Jump, {0, 0.5f, 11}, {}},
        {Walk, {0, 0, 12.3f}, {}},
        {Jump, {0, 1.5f, 17}, {}},
        {Walk, {1.3f, 0, 17}, {}},
        {WaitFor, {5, 0, 17}, a},
        {Jump, {}, a},
        {Ride, {13, 0, 17}, a},
        {Jump, {17.5f, 1.5f, 17}, {}},
        {Walk, {18, 0, 13}, {}},
        {Walk, {19, 0, 13}, {}},
        {Walk, {19, 0, 17}, {}},
        {Walk, {23, 0, 17}, {}},
        {Launch, {26.8f, 0, 17}, {}},
        {Jump, {32.5f, 7.5f, 17}, {}},
        {Walk, {32.5f, 0, 15.2f}, {}},
        {Jump, {32.5f, 6.5f, 9}, {}},
        {Walk, {32.5f, 0, 7.7f}, {}},
        {WaitFor, {32.5f, 6.25f, 2}, e},
        {Jump, {}, e},
        {Ride, {32.5f, 11.25f, 2}, e},
        {Jump, {32.5f, 11.5f, -5}, {}},
        {Walk, {32.5f, 0, -8}, {}},
        {Jump, {32.5f, 11.5f, -12.8f}, {}},
    };
    m_leg = 0;
    m_legTime = 0;
    m_stuck = false;
}

Controls DemoBot::think(SkyHopper& game, Engine& engine, float dt) {
    Controls c;
    if (m_leg >= m_legs.size() || m_legTime > 20) {
        m_stuck = true;
        return c;
    }
    const Leg& leg = m_legs[m_leg];
    const Transform& me = engine.scene.get<Transform>(game.player);
    const Body& body = engine.scene.get<Body>(game.player);
    const bool first = m_legTime == 0;
    if (first) log("Demo: step {} at ({:.1f}, {:.1f}, {:.1f})", m_leg, me.position.x, me.position.y, me.position.z);
    m_legTime += dt;

    Vec3 target = leg.target;
    if (leg.mover && leg.kind != Kind::WaitFor) target = engine.scene.get<Transform>(leg.mover).position;
    const Vec3 away = flat(target - me.position);
    const float distance = length(away);
    const auto next = [&] { ++m_leg, m_legTime = 0; };
    const auto moverArrived = [&] {
        const Vec3 p = engine.scene.get<Transform>(leg.mover).position;
        return length(flat(p - leg.target)) < 0.3f && (leg.target.y == 0 || std::abs(p.y - leg.target.y) < 0.3f);
    };

    c.move = normalize(away) * std::min(distance * 1.5f, 1.0f);
    switch (leg.kind) {
    case Kind::Walk:
        if (distance < 0.3f) next();
        break;
    case Kind::WaitFor:
        c.move = {};
        if (moverArrived()) next();
        break;
    case Kind::Ride:
        if (moverArrived()) next();
        break;
    case Kind::Launch:
        if (body.velocity.y > 15) next();
        break;
    case Kind::Jump:
        c.jumpHeld = true;
        c.jumpPressed = first && body.grounded;
        if (!first && m_legTime > 0.3f && body.grounded && distance < 1.5f) next();
        break;
    }
    return c;
}
