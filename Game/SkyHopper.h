#pragma once
#include <Ember/Ember.h>

using namespace ember;

struct Gem {
    Vec3 home;
    float phase = 0;
};
struct Mover {
    Vec3 a, b;
    float period = 6, phase = 0;
};
struct Enemy {
    Vec3 a, b;
    float period = 4, phase = 0;
};
struct BouncePad {
    float speed = 20;
};
struct Checkpoint {
    Vec3 spawn;
};
struct Portal {};
struct Cloud {
    float speed = 1;
};
struct Spin {
    float speed = 1;
};

struct Controls {
    Vec3 move;
    bool jumpPressed = false, jumpHeld = false;
};

class SkyHopper;

class DemoBot {
public:
    void start(SkyHopper& game);
    Controls think(SkyHopper& game, Engine& engine, float dt);
    bool stuck() const { return m_stuck; }
    size_t leg() const { return m_leg; }

private:
    enum class Kind { Walk, Jump, WaitFor, Ride, Launch };
    struct Leg {
        Kind kind;
        Vec3 target;
        Entity mover;
    };
    std::vector<Leg> m_legs;
    size_t m_leg = 0;
    float m_legTime = 0;
    bool m_stuck = false;
};

class SkyHopper : public Game {
public:
    static constexpr float PlayerRadius = 0.5f;
    static constexpr int GemsToWin = 8, MaxHearts = 3;

    void onStart(Engine&) override;
    void onUpdate(Engine&, float dt) override;
    void onFixedUpdate(Engine&, float dt) override;
    void onContact(Engine&, const Contact&) override;
    void onLateUpdate(Engine&, float dt) override;
    void onGui(Engine&) override;

    Entity player, platformA, elevator;

private:
    enum class State { Title, Playing, Paused, Won };

    void startGame(Engine&);
    void setState(Engine&, State);
    void buildLevel(Engine&);
    void createPlayer(Engine&, Vec3 position);
    Entity block(Engine&, Vec3 topCenter, Vec3 size, Material);
    void island(Engine&, Vec3 topCenter, Vec3 size, Color grass);
    void tree(Engine&, Vec3 base, float height);
    void windmill(Engine&, Vec3 base, float yaw);
    void lantern(Engine&, Vec3 base);
    Entity prop(Engine&, ModelId, Vec3 base, float yaw = 0, float scale = 1);
    void loadAssets(Engine&);
    void gem(Engine&, Vec3 position);
    void enemy(Engine&, Vec3 a, Vec3 b, float period);

    Controls readControls(Engine&) const;
    void movePlayer(Engine&, const Controls&, float dt);
    void hurt(Engine&, Vec3 away);
    void respawn(Engine&);

    State m_state = State::Title;
    Entity m_portal;
    int m_gems = 0, m_gemsTotal = 0, m_hearts = MaxHearts;
    float m_runTime = 0, m_bestTime = 0;
    Vec3 m_checkpoint;

    float m_jumpBuffer = 0, m_coyote = 0, m_invulnerable = 0, m_facing = 0, m_squash = 0, m_fallSpeed = 0;
    bool m_airJump = false, m_rising = false;
    Vec3 m_carried;

    float m_yaw = 0, m_pitch = 0.45f, m_distance = 10, m_actualDistance = 10;
    Vec3 m_focus;

    bool m_demo = false;
    DemoBot m_bot;

    struct {
        SoundId jump, doubleJump, land, gem, hurt, stomp, bounce, portalOpen, win, music;
    } m_sounds{};
    struct {
        ModelId tree, crate, lantern, rocks, flowers, sign, windmill, blades;
    } m_models{};
    struct {
        Material grass, rock, stone, metal;
    } m_materials;
};
