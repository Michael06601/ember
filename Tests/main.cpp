#include <Ember/Audio.h>
#include <Ember/Files.h>
#include <Ember/Json.h>
#include <Ember/ModelFile.h>
#include <Ember/Physics.h>
#include <Ember/Shapes.h>
#include <Ember/SoundFile.h>
#include <windows.h>
#include <objbase.h>
#include <cstdio>
#include <cstring>
#include <format>
#include <fstream>
#include <functional>
#include <random>

using namespace ember;

static int failures = 0, checks = 0;
#define CHECK(condition)                                                                    \
    do {                                                                                    \
        ++checks;                                                                           \
        if (!(condition)) ++failures, printf("FAILED line %d: %s\n", __LINE__, #condition); \
    } while (false)

static bool close(float a, float b, float tolerance = 1e-3f) { return std::abs(a - b) < tolerance; }
static bool close(Vec3 a, Vec3 b, float tolerance = 1e-3f) { return length(a - b) < tolerance; }

static void mathTests() {
    CHECK(close(Quat::yaw(Pi / 2).rotate({0, 0, 1}), {1, 0, 0}));
    const Quat q = Quat::yaw(0.7f) * Quat::axisAngle({1, 2, 3}, 1.1f);
    const Vec3 v{0.3f, -2, 1.5f};
    CHECK(close(Mat4::transform({}, q, Vec3(1)).point(v), q.rotate(v)));
    CHECK(close(Mat4::transform({1, 2, 3}, {}, {2, 2, 2}).point({1, 0, 0}), {3, 2, 3}));
    CHECK(close(moveTowards({0, 0, 0}, {10, 0, 0}, 3), {3, 0, 0}));
}

static void shapeTests() {
    for (const MeshData& m : {shapes::cube(), shapes::sphere(), shapes::cylinder(), shapes::cone(),
                              shapes::octahedron(), shapes::torus()}) {
        bool inRange = true, outward = true, unit = true;
        for (const uint32_t i : m.indices) inRange &= i < m.vertices.size();
        for (const Vertex& v : m.vertices) unit &= close(length(v.normal), 1);
        for (size_t i = 0; inRange && i < m.indices.size(); i += 3) {
            const Vertex &a = m.vertices[m.indices[i]], &b = m.vertices[m.indices[i + 1]],
                         &c = m.vertices[m.indices[i + 2]];
            outward &=
                dot(cross(b.position - a.position, c.position - a.position), a.normal + b.normal + c.normal) >= 0;
        }
        CHECK(inRange && outward && unit && m.indices.size() % 3 == 0);
    }
}

static void sceneTests() {
    Scene s;
    const Entity a = s.create({1, 0, 0}), b = s.create({0, 2, 0}), c = s.create({0, 0, 3});
    s.add<Body>(a), s.add<Body>(c);
    int visited = 0;
    s.each<Body, Transform>([&](Entity, Body&, Transform&) { ++visited; });
    CHECK(visited == 2 && s.count() == 3);

    s.get<Transform>(b).parent = a;
    s.get<Transform>(c).parent = b;
    CHECK(close(s.worldMatrix(c).point({}), {1, 2, 3}));

    s.destroy(a), s.destroy(a);
    CHECK(s.valid(a));
    s.flushDestroyed();
    CHECK(!s.valid(a) && !s.valid(b) && !s.valid(c) && s.count() == 0);
    const Entity reused = s.create();
    CHECK(s.valid(reused) && !s.valid(a) && !s.valid(b) && !s.valid(c) && !s.has<Body>(reused));

    Body& first = s.add<Body>(reused);
    first.mass = 42;
    for (int i = 0; i < 1000; ++i) s.add<Body>(s.create());
    CHECK(&first == &s.get<Body>(reused) && first.mass == 42);
    s.clear();
    CHECK(s.count() == 0 && !s.valid(reused));
}

static void simulate(Physics& p, Scene& s, float seconds) {
    for (int i = 0; i < int(seconds * 120); ++i) p.step(s, 1 / 120.0f);
}
static Entity addBody(Scene& s, Vec3 position, Body body) {
    const Entity e = s.create(position);
    s.add<Body>(e, body);
    return e;
}

static void physicsTests() {
    Physics p;
    {  // a ball and a stack of crates come to rest on the floor
        Scene s;
        addBody(s, {0, -0.5f, 0}, Body::box({20, 1, 20}));
        const Entity ball = addBody(s, {5, 4, 0}, Body::sphere(0.5f, 1));
        Entity crates[3];
        for (int i = 0; i < 3; ++i) crates[i] = addBody(s, {0, 0.6f + i * 1.1f, 0}, Body::box(Vec3(1), 1));
        simulate(p, s, 3);
        CHECK(close(s.get<Transform>(ball).position, {5, 0.5f, 0}, 0.02f));
        CHECK(s.get<Body>(ball).grounded && length(s.get<Body>(ball).velocity) < 0.01f);
        for (int i = 0; i < 3; ++i) CHECK(close(s.get<Transform>(crates[i]).position, {0, 0.5f + i, 0}, 0.05f));
    }
    {  // bouncing keeps the expected share of the speed
        Scene s;
        addBody(s, {0, -0.5f, 0}, Body::box({20, 1, 20}));
        Body b = Body::sphere(0.5f, 1);
        b.restitution = 0.8f;
        const Entity ball = addBody(s, {0, 5.5f, 0}, b);
        float peak = 0;
        bool bounced = false;
        for (int i = 0; i < 150; ++i) {
            p.step(s, 1 / 120.0f);
            bounced |= s.get<Body>(ball).velocity.y > 1;
            if (bounced) peak = std::max(peak, s.get<Transform>(ball).position.y - 0.5f);
        }
        CHECK(close(peak, 5 * 0.64f, 0.25f));
    }
    {  // equal masses in a head-on elastic hit swap velocities
        Scene s;
        Body b = Body::sphere(0.5f, 1);
        b.restitution = 1, b.gravityScale = 0, b.friction = 0;
        b.velocity = {4, 0, 0};
        const Entity l = addBody(s, {-2, 0, 0}, b);
        b.velocity = {};
        const Entity r = addBody(s, {0, 0, 0}, b);
        simulate(p, s, 1);
        CHECK(close(s.get<Body>(l).velocity, {0, 0, 0}, 0.01f) && close(s.get<Body>(r).velocity, {4, 0, 0}, 0.01f));
    }
    {  // friction carries a crate along on a moving platform
        Scene s;
        Body platform = Body::box({4, 1, 4});
        platform.velocity = {2, 0, 0};
        const Entity base = addBody(s, {0, -0.5f, 0}, platform);
        const Entity crate = addBody(s, {0, 0.5f, 0}, Body::box(Vec3(1), 1));
        simulate(p, s, 2);
        CHECK(close(s.get<Transform>(base).position.x, 4, 0.01f));
        CHECK(close(s.get<Transform>(crate).position.x, 4, 0.2f));
    }
    {  // sensors report contacts but do not block
        Scene s;
        const Entity sensor = addBody(s, {0, 0, 0}, Body::box(Vec3(1)).asSensor());
        const Entity ball = addBody(s, {0, 2, 0}, Body::sphere(0.25f, 1));
        bool touched = false;
        for (int i = 0; i < 120; ++i) {
            p.step(s, 1 / 120.0f);
            for (const Contact& c : p.contacts()) touched |= c.a == sensor || c.b == sensor;
        }
        CHECK(touched && s.get<Transform>(ball).position.y < -2);
    }
    {
        Scene s;
        const Entity box = addBody(s, {0, 0, 5}, Body::box(Vec3(2)));
        const Entity ball = addBody(s, {0, 0, 10}, Body::sphere(1));
        auto hit = p.raycast(s, {}, {0, 0, 1}, 100);
        CHECK(hit && hit->entity == box && close(hit->distance, 4) && close(hit->normal, {0, 0, -1}));
        hit = p.raycast(s, {}, {0, 0, 1}, 100, box);
        CHECK(hit && hit->entity == ball && close(hit->distance, 9));
        CHECK(!p.raycast(s, {}, {0, 0, 1}, 3) && !p.raycast(s, {}, {0, 1, 0}, 100));
    }
}

static const std::filesystem::path Temp =
    std::filesystem::temp_directory_path() / std::format("ember-tests-{}", GetCurrentProcessId());

static std::filesystem::path writeFile(const std::string& name, std::string_view content) {
    std::ofstream(Temp / fromUtf8(name), std::ios::binary).write(content.data(), std::streamsize(content.size()));
    return Temp / fromUtf8(name);
}
static bool fails(const std::function<void()>& action) {
    try {
        action();
        return false;
    } catch (const std::exception&) {
        return true;
    }
}
template <class T>
static void append(std::string& out, std::initializer_list<T> values) {
    for (const T value : values) out.append(reinterpret_cast<const char*>(&value), sizeof(T));
}

static void jsonTests() {
    const Json j = Json::parse(R"( {"a":[1,-2.5e2,{"b":"x\n\u00e9\ud83d\ude00"}],"t":true,"n":null,"e":{},"f":[]} )");
    CHECK(j["a"].size() == 3 && j["a"][1].number() == -250 && j["t"].boolean() && j["n"].isNull());
    CHECK(j["a"][2]["b"].text() == "x\n\xC3\xA9\xF0\x9F\x98\x80");
    CHECK(j["missing"][7]["deeper"].number(5) == 5 && j["a"]["wrong kind"].isNull());
    for (const char* bad : {"", "{", "[1,]", "{\"a\" 1}", "\"open", "[1] 2", "nul", "\"\\u12\"", "\"\\q\"", "{a:1}"})
        CHECK(fails([&] { Json::parse(bad); }));
    CHECK(fails([] { Json::parse(std::string(100000, '[')); }));
}

// One triangle in the XY plane facing +Z, with bytes: 3 positions, 3 normals, 3 16-bit indices.
static std::string triangleBytes() {
    std::string bin;
    append<float>(bin, {0, 0, 0, 1, 0, 0, 0, 1, 0});
    append<float>(bin, {0, 0, 1, 0, 0, 1, 0, 0, 1});
    append<uint16_t>(bin, {0, 1, 2, 0});
    return bin;
}
static std::string triangleJson(const std::string& nodes, const std::string& attributes = R"("POSITION":0,"NORMAL":1)",
                                const std::string& extra = "") {
    return R"({"asset":{"version":"2.0"},"buffers":[{"byteLength":80}],"nodes":)" + nodes +
           R"(,"bufferViews":[{"buffer":0,"byteLength":36},{"buffer":0,"byteOffset":36,"byteLength":36},{"buffer":0,"byteOffset":72,"byteLength":6}],)"
           R"("accessors":[{"bufferView":0,"componentType":5126,"count":3,"type":"VEC3"},{"bufferView":1,"componentType":5126,"count":3,"type":"VEC3"},)"
           R"({"bufferView":2,"componentType":5123,"count":3,"type":"SCALAR"}],)"
           R"("meshes":[{"primitives":[{"attributes":{)" +
           attributes +
           R"(},"indices":2,"material":0}]}],)"
           R"("materials":[{"pbrMetallicRoughness":{"baseColorFactor":[1,0,0,1],"metallicFactor":0.25}}])" +
           extra + "}";
}
static std::string glb(std::string json, const std::string& bin) {
    json.resize((json.size() + 3) / 4 * 4, ' ');
    std::string out = "glTF";
    append<uint32_t>(out, {2, uint32_t(28 + json.size() + bin.size()), uint32_t(json.size()), 0x4E4F534A});
    out += json;
    append<uint32_t>(out, {uint32_t(bin.size()), 0x004E4942});
    return out + bin;
}
static bool windsOutward(const MeshData& m) {
    for (size_t i = 0; i < m.indices.size(); i += 3) {
        const Vertex &a = m.vertices[m.indices[i]], &b = m.vertices[m.indices[i + 1]],
                     &c = m.vertices[m.indices[i + 2]];
        if (dot(cross(b.position - a.position, c.position - a.position), a.normal) <= 0) return false;
    }
    return true;
}

static void gltfTests() {
    const auto load = [](const std::string& json) { return loadModel(writeFile("t.glb", glb(json, triangleBytes()))); };
    {  // placement, mirroring into left-handed space, and material
        const ModelData m = load(triangleJson(R"([{"mesh":0,"translation":[5,1,2],"scale":[2,2,2]}])"));
        CHECK(m.parts.size() == 1 && m.parts[0].mesh.indices.size() == 3);
        CHECK(close(m.min, {-7, 1, 2}) && close(m.max, {-5, 3, 2}));
        CHECK(close(m.parts[0].mesh.vertices[0].normal, {0, 0, 1}) && windsOutward(m.parts[0].mesh));
        CHECK(m.parts[0].material.color.r == 1 && m.parts[0].material.color.g == 0 &&
              m.parts[0].material.metallic == 0.25f);
    }
    {  // a mirrored node and nested nodes still face outward
        const ModelData m = load(triangleJson(
            R"([{"children":[1],"rotation":[0,0.70710678,0,0.70710678]},{"mesh":0,"scale":[-1,1,3],"translation":[0,0,4]}])"));
        CHECK(windsOutward(m.parts[0].mesh) && close(m.parts[0].mesh.vertices[0].normal, {-1, 0, 0}));
        CHECK(close(m.parts[0].mesh.vertices[0].position, {-4, 0, 0}));
    }
    {  // normals are made when the file has none
        const ModelData m = load(triangleJson(R"([{"mesh":0}])", R"("POSITION":0)"));
        CHECK(windsOutward(m.parts[0].mesh) && close(m.parts[0].mesh.vertices[2].normal, {0, 0, 1}));
    }
    {  // .gltf with its data in a separate file, with a space and an accent in the name
        writeFile("my d\xC3\xA9j\xC3\xA0.bin", triangleBytes());
        std::string json = triangleJson(R"([{"mesh":0}])");
        json.replace(json.find(R"("byteLength":80)"), 0, R"("uri":"my%20d%C3%A9j%C3%A0.bin",)");
        CHECK(loadModel(writeFile("t.gltf", json)).parts.size() == 1);
    }
    const std::string good = triangleJson(R"([{"mesh":0}])");
    const auto broken = [&](const std::string& from, const std::string& to) {
        std::string json = good;
        json.replace(json.find(from), from.size(), to);
        return fails([&] { load(json); });
    };
    CHECK(!broken("2.0", "2.0") && broken("2.0", "1.0"));
    CHECK(broken(R"("count":3)", R"("count":4)") && broken(R"("byteOffset":72)", R"("byteOffset":999)"));
    CHECK(broken(R"("byteLength":36)", R"("byteLength":-1)") && broken(R"("POSITION":0)", R"("POSITION":9)"));
    CHECK(broken(R"("indices":2)", R"("indices":1)"));
    CHECK(fails([&] {
        load(triangleJson(R"([{"mesh":0}])", R"("POSITION":0)",
                          R"(,"extensionsRequired":["KHR_draco_mesh_compression"])"));
    }));
    CHECK(fails([&] { load(triangleJson(R"([{"children":[1]},{"children":[0]}])")); }));
    CHECK(load(triangleJson(R"([{"mesh":0,"children":[0,0]},{"children":[1]}])", R"("POSITION":0)",
                            R"(,"scenes":[{"nodes":[0,0,1]}])"))
              .parts.size() == 1);

    // Damaged files must be refused or load, but never crash.
    const std::string original = glb(good, triangleBytes());
    std::mt19937 random(7);
    int refused = 0;
    for (int i = 0; i < 1500; ++i) {
        std::string damaged = original;
        for (unsigned n = random() % 4 + 1; n--;) damaged[random() % damaged.size()] = char(random());
        if (i % 5 == 0) damaged.resize(random() % damaged.size());
        refused += fails([&] { loadModel(writeFile("damaged.glb", damaged)); });
    }
    CHECK(refused > 500 && refused < 1500);
}

static std::string bitmap2x2() {
    std::string bmp = "BM";
    append<uint32_t>(bmp, {70, 0, 54, 40, 2, 2});
    append<uint16_t>(bmp, {1, 24});
    append<uint32_t>(bmp, {0, 16, 0, 0, 0, 0});
    append<uint8_t>(bmp, {255, 0, 0, 255, 255, 255, 0, 0, 0, 0, 255, 0, 255, 0, 0, 0});  // bottom row first, as BGR
    return bmp;
}

static void imageTests() {
    const Image image = loadImage(writeFile("t.bmp", bitmap2x2()));
    CHECK(image.width == 2 && image.height == 2);
    CHECK(image.rgba == std::vector<uint8_t>({255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 255, 255, 255, 255, 255, 255}));
    CHECK(fails([] { loadImage(Temp / "missing.png"); }) &&
          fails([] { loadImage(writeFile("bad.png", "not a picture")); }));
}

static void objTests() {
    writeFile("t.bmp", bitmap2x2());
    writeFile("t.mtl", "newmtl red paint\r\nKd 1 0 0\r\nPr 0.3\r\nnewmtl photo\r\nmap_Kd t.bmp\r\n");
    const ModelData m =
        loadModel(writeFile("t.obj",
                            "# comment\r\nmtllib t.mtl\r\nv 0 0 0\r\nv 2 0 0\r\nv 2 1 0\r\nv 0 1 0\r\n"
                            "vt 0 0\r\nvt 1 0\r\nvt 1 1\r\nvn 0 0 1\r\n"
                            "usemtl red paint\r\nf 1 2 3 4\r\nusemtl photo\r\nf -4/1/1 -3/2/1 -2/3/1\r\n"));
    CHECK(m.parts.size() == 2 && m.warnings.empty());
    CHECK(m.parts[0].mesh.indices.size() == 6 && m.parts[1].mesh.indices.size() == 3);
    CHECK(windsOutward(m.parts[0].mesh) && windsOutward(m.parts[1].mesh));
    CHECK(close(m.min, {-2, 0, 0}) && close(m.max, {0, 1, 0}) && close(m.parts[0].mesh.vertices[0].normal, {0, 0, 1}));
    CHECK(m.parts[0].material.color.g == 0 && m.parts[0].material.roughness == 0.3f);
    CHECK(m.parts[1].color && m.parts[1].color->width == 2 && m.parts[1].mesh.vertices[0].uv.y == 1);
    CHECK(fails([] { loadModel(writeFile("bad.obj", "v 0 0 0\nf 1 2 3\n")); }));
    CHECK(fails([] { loadModel(writeFile("empty.obj", "")); }) && fails([] { loadModel(writeFile("t.fbx", "x")); }));
}

static std::string waveFile(uint16_t channels, uint32_t rate, uint16_t bits, const std::string& data) {
    std::string wav = "RIFF";
    append<uint32_t>(wav, {uint32_t(36 + data.size())});
    wav += "WAVEfmt ";
    append<uint32_t>(wav, {16});
    append<uint16_t>(wav, {1, channels});
    append<uint32_t>(wav, {rate, rate * channels * bits / 8});
    append<uint16_t>(wav, {uint16_t(channels * bits / 8), bits});
    wav += "data";
    append<uint32_t>(wav, {uint32_t(data.size())});
    return wav + data;
}

static void soundTests() {
    std::string mono, stereo, deep;
    for (int i = 0; i < 2205; ++i) append<int16_t>(mono, {int16_t(i * 10)});
    for (int i = 0; i < 4800; ++i) append<int16_t>(stereo, {int16_t(5000), int16_t(-7000)});
    for (int i = 0; i < 4410 * 3; ++i) append<uint8_t>(deep, {uint8_t(i % 3 == 2 ? 0x10 : 0)});

    const auto slow = loadSound(writeFile("mono.wav", waveFile(1, 22050, 16, mono)));
    CHECK(slow.size() == 4410 * 2 && slow[2000] == slow[2001] && std::abs(slow[2000] - 5000) < 60);
    const auto fast = loadSound(writeFile("stereo.wav", waveFile(2, 48000, 16, stereo)));
    CHECK(fast.size() == 4410 * 2 && std::abs(fast[4000] - 5000) < 3 && std::abs(fast[4001] + 7000) < 3);
    const auto wide = loadSound(writeFile("deep.wav", waveFile(1, 44100, 24, deep)));
    CHECK(wide.size() == 4410 * 2 && std::abs(wide[4000] - 0x1000) < 3);
    CHECK(fails([] { loadSound(Temp / "missing.wav"); }) &&
          fails([] { loadSound(writeFile("bad.wav", "not sound")); }));
}

int main() {
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    std::filesystem::create_directories(Temp);
    jsonTests();
    gltfTests();
    imageTests();
    objTests();
    soundTests();
    mathTests();
    shapeTests();
    sceneTests();
    physicsTests();
    std::filesystem::remove_all(Temp);
    if (SUCCEEDED(com)) CoUninitialize();
    printf("%d checks, %d failed\n", checks, failures);
    return failures ? 1 : 0;
}
