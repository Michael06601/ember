#include "Files.h"
#include "Json.h"
#include "ModelFile.h"
#include <cstring>
#include <format>
#include <map>
#include <span>
#include <stdexcept>

namespace ember {
namespace {

template <class... Args>
[[noreturn]] void fail(std::format_string<Args...> format, Args&&... args) {
    throw std::runtime_error(std::format(format, std::forward<Args>(args)...));
}

size_t whole(const Json& json, size_t fallback = 0) {
    const double value = json.number(double(fallback));
    if (!(value >= 0 && value <= 4294967295.0)) fail("a number is out of range");
    return static_cast<size_t>(value);
}

std::vector<uint8_t> decodeBase64(std::string_view text) {
    std::vector<uint8_t> out;
    out.reserve(text.size() * 3 / 4);
    unsigned bits = 0;
    int count = 0;
    for (const char c : text) {
        int value;
        if (c >= 'A' && c <= 'Z')
            value = c - 'A';
        else if (c >= 'a' && c <= 'z')
            value = c - 'a' + 26;
        else if (c >= '0' && c <= '9')
            value = c - '0' + 52;
        else if (c == '+' || c == '-')
            value = 62;
        else if (c == '/' || c == '_')
            value = 63;
        else if (c == '=')
            break;
        else
            fail("invalid base64 data");
        bits = bits << 6 | unsigned(value);
        if ((count += 6) >= 8) out.push_back(uint8_t(bits >> (count -= 8)));
    }
    return out;
}

std::string decodePercent(std::string_view text) {
    std::string out;
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '%' && i + 2 < text.size()) {
            out += char(std::stoi(std::string(text.substr(i + 1, 2)), nullptr, 16));
            i += 2;
        } else {
            out += text[i];
        }
    }
    return out;
}

class Accessor {
public:
    size_t count = 0;
    int components = 1;

    float value(size_t element, int component) const {
        if (!m_data) return 0;
        const uint8_t* p = m_data + element * m_stride + size_t(component) * m_size;
        switch (m_type) {
        case 5120: return normalized(read<int8_t>(p), 127.0f);
        case 5121: return normalized(read<uint8_t>(p), 255.0f);
        case 5122: return normalized(read<int16_t>(p), 32767.0f);
        case 5123: return normalized(read<uint16_t>(p), 65535.0f);
        case 5125: return float(read<uint32_t>(p));
        default: return read<float>(p);
        }
    }
    uint32_t index(size_t element) const {
        if (!m_data) return 0;
        const uint8_t* p = m_data + element * m_stride;
        return m_type == 5121 ? *p : m_type == 5123 ? read<uint16_t>(p) : read<uint32_t>(p);
    }
    bool isIndexType() const { return components == 1 && (m_type == 5121 || m_type == 5123 || m_type == 5125); }

private:
    friend class GltfLoader;
    template <class T>
    static T read(const uint8_t* p) {
        T value;
        std::memcpy(&value, p, sizeof(T));
        return value;
    }
    float normalized(int value, float maximum) const {
        return m_normalized ? std::max(value / maximum, -1.0f) : float(value);
    }
    const uint8_t* m_data = nullptr;
    size_t m_stride = 0, m_size = 0;
    int m_type = 0;
    bool m_normalized = false;
};

class GltfLoader {
public:
    explicit GltfLoader(const std::filesystem::path& path) : m_folder(path.parent_path()) {
        m_file = readFile(path);
        if (m_file.size() >= 4 && std::memcmp(m_file.data(), "glTF", 4) == 0)
            readBinary();
        else
            m_json = Json::parse({reinterpret_cast<const char*>(m_file.data()), m_file.size()});
    }

    ModelData load() {
        if (!m_json["asset"]["version"].text().starts_with("2")) fail("only glTF 2.0 files are supported");
        checkExtensions();
        loadBuffers();

        const Json& nodes = m_json["nodes"];
        m_visited.resize(nodes.size());
        const Json& scene = m_json["scenes"][whole(m_json["scene"])]["nodes"];
        if (scene.size()) {
            for (size_t i = 0; i < scene.size(); ++i) addNode(whole(scene[i]));
        } else {
            std::vector<bool> isChild(nodes.size());
            for (size_t i = 0; i < nodes.size(); ++i)
                for (size_t c = 0; c < nodes[i]["children"].size(); ++c) {
                    const size_t child = whole(nodes[i]["children"][c]);
                    if (child < isChild.size()) isChild[child] = true;
                }
            for (size_t i = 0; i < nodes.size(); ++i)
                if (!isChild[i]) addNode(i);
        }
        if (m_json["animations"].size()) warn("animations are not supported yet; showing the model still");
        return std::move(m_model);
    }

private:
    void warn(std::string message) {
        auto& all = m_model.warnings;
        if (std::find(all.begin(), all.end(), message) == all.end()) all.push_back(std::move(message));
    }

    void readBinary() {
        size_t at = 12;
        bool hasJson = false;
        while (m_file.size() >= at + 8) {
            uint32_t length, type;
            std::memcpy(&length, &m_file[at], 4);
            std::memcpy(&type, &m_file[at + 4], 4);
            at += 8;
            if (length > m_file.size() - at) fail("the file is cut short");
            if (type == 0x4E4F534A && !hasJson) {
                m_json = Json::parse({reinterpret_cast<const char*>(m_file.data()) + at, length});
                hasJson = true;
            } else if (type == 0x004E4942 && m_binary.empty()) {
                m_binary = std::span(m_file).subspan(at, length);
            }
            at += length;
            at = (at + 3) / 4 * 4;
        }
        if (!hasJson) fail("the file is cut short");
    }

    void checkExtensions() {
        constexpr std::string_view Supported[] = {"KHR_mesh_quantization", "KHR_materials_unlit",
                                                  "KHR_materials_emissive_strength"};
        const Json& required = m_json["extensionsRequired"];
        for (size_t i = 0; i < required.size(); ++i) {
            const std::string name = required[i].text();
            if (std::find(std::begin(Supported), std::end(Supported), name) == std::end(Supported))
                fail("the file needs the extension {}, which is not supported. Export it without compression", name);
        }
    }

    std::vector<uint8_t> loadUri(const std::string& uri) {
        if (!uri.starts_with("data:")) return readFile(m_folder / fromUtf8(decodePercent(uri)));
        const size_t comma = uri.find(',');
        if (comma == std::string::npos || !uri.substr(0, comma).ends_with(";base64")) fail("unsupported data URI");
        return decodeBase64(std::string_view(uri).substr(comma + 1));
    }

    void loadBuffers() {
        const Json& buffers = m_json["buffers"];
        m_owned.resize(buffers.size());
        for (size_t i = 0; i < buffers.size(); ++i) {
            if (buffers[i].has("uri")) m_owned[i] = loadUri(buffers[i]["uri"].text());
            m_buffers.push_back(buffers[i].has("uri") ? std::span<const uint8_t>(m_owned[i]) : m_binary);
        }
    }

    std::span<const uint8_t> view(size_t index) const {
        const Json& json = m_json["bufferViews"][index];
        const size_t buffer = whole(json["buffer"]), offset = whole(json["byteOffset"]);
        const size_t length = whole(json["byteLength"]);
        if (json.isNull() || buffer >= m_buffers.size() || offset > m_buffers[buffer].size() ||
            length > m_buffers[buffer].size() - offset)
            fail("buffer view {} is outside its buffer", index);
        return m_buffers[buffer].subspan(offset, length);
    }

    Accessor accessor(size_t index) const {
        constexpr size_t MaxElements = 20'000'000;
        const Json& json = m_json["accessors"][index];
        if (json.isNull()) fail("accessor {} does not exist", index);
        if (json.has("sparse")) fail("sparse accessors are not supported");

        Accessor a;
        a.count = whole(json["count"]);
        a.m_type = int(whole(json["componentType"]));
        a.m_normalized = json["normalized"].boolean();
        const std::string type = json["type"].text();
        a.components = type == "SCALAR" ? 1 : type == "VEC2" ? 2 : type == "VEC3" ? 3 : type == "VEC4" ? 4 : 0;
        a.m_size = a.m_type == 5120 || a.m_type == 5121   ? 1
                   : a.m_type == 5122 || a.m_type == 5123 ? 2
                   : a.m_type == 5125 || a.m_type == 5126 ? 4
                                                          : 0;
        if (!a.components || !a.m_size || a.count > MaxElements) fail("accessor {} has an unsupported format", index);
        if (!json.has("bufferView") || !a.count) return a;

        const size_t element = a.m_size * size_t(a.components), offset = whole(json["byteOffset"]);
        const size_t viewIndex = whole(json["bufferView"]);
        const auto bytes = view(viewIndex);
        a.m_stride = whole(m_json["bufferViews"][viewIndex]["byteStride"], element);
        if (a.m_stride < element || offset + a.m_stride * (a.count - 1) + element > bytes.size())
            fail("accessor {} is outside its buffer", index);
        a.m_data = bytes.data() + offset;
        return a;
    }

    std::shared_ptr<const Image> image(const Json& textureInfo) {
        if (textureInfo.isNull()) return nullptr;
        if (whole(textureInfo["texCoord"]) != 0) warn("only the first set of texture coordinates is used");
        if (textureInfo["extensions"].has("KHR_texture_transform")) warn("texture transforms are ignored");
        const Json& source = m_json["textures"][whole(textureInfo["index"])]["source"];
        if (source.isNull()) {
            warn("a texture uses an unsupported image format");
            return nullptr;
        }
        const size_t index = whole(source);
        if (const auto known = m_images.find(index); known != m_images.end()) return known->second;

        std::shared_ptr<const Image> result;
        try {
            const Json& json = m_json["images"][index];
            result = std::make_shared<Image>(json.has("uri") ? decodeImage(loadUri(json["uri"].text()))
                                                             : decodeImage(view(whole(json["bufferView"]))));
        } catch (const std::exception& error) {
            warn(std::format("texture {} could not be loaded: {}", index, error.what()));
        }
        return m_images[index] = result;
    }

    static Color color(const Json& json, Color fallback) {
        const auto channel = [&](size_t i, float other) {
            return json[i].isNull() ? other : std::pow(saturate(float(json[i].number())), 1 / 2.2f);
        };
        if (!json.size()) return fallback;
        return {channel(0, 1), channel(1, 1), channel(2, 1), saturate(float(json[3].number(1)))};
    }

    void readMaterial(const Json& json, ModelData::Part& part) {
        const Json& pbr = json["pbrMetallicRoughness"];
        Material& m = part.material;
        m.color = color(pbr["baseColorFactor"], {1, 1, 1, 1});
        m.roughness = float(pbr["roughnessFactor"].number(json.isNull() ? 0.8 : 1));
        m.metallic = float(pbr["metallicFactor"].number(json.isNull() ? 0 : 1));
        m.normalStrength = float(json["normalTexture"]["scale"].number(1));
        m.doubleSided = json["doubleSided"].boolean();
        part.color = image(pbr["baseColorTexture"]);
        part.surface = image(pbr["metallicRoughnessTexture"]);
        part.normal = image(json["normalTexture"]);
        part.emissive = image(json["emissiveTexture"]);

        const Color glow = color(json["emissiveFactor"], {0, 0, 0, 1});
        if (glow.r + glow.g + glow.b > 0) {
            m.emissive = float(json["extensions"]["KHR_materials_emissive_strength"]["emissiveStrength"].number(1));
            m.emissiveColor = glow;
        }
        if (json["extensions"].has("KHR_materials_unlit")) {
            m.emissive = 1;
            m.emissiveColor = m.color;
            part.emissive = part.color;
            m.color = {0, 0, 0, m.color.a};
            m.roughness = 1, m.metallic = 0;
        }
        const std::string alpha = json["alphaMode"].text("OPAQUE");
        if (alpha == "MASK") m.alphaCutoff = std::max(float(json["alphaCutoff"].number(0.5)), 0.001f);
        if (alpha == "BLEND") {
            m.alphaCutoff = 0.5f;
            warn("see-through materials are drawn solid");
        }
    }

    ModelData::Part& partFor(const Json& material) {
        const size_t key = material.isNull() ? SIZE_MAX : whole(material);
        const auto [it, isNew] = m_parts.try_emplace(key, m_model.parts.size());
        if (isNew) {
            m_model.parts.emplace_back();
            readMaterial(key == SIZE_MAX ? material : m_json["materials"][key], m_model.parts.back());
        }
        return m_model.parts[it->second];
    }

    void addNode(size_t root) {
        struct Item {
            size_t node;
            Mat4 parent;
        };
        std::vector<Item> stack{{root, {}}};
        while (!stack.empty()) {
            const Item item = stack.back();
            stack.pop_back();
            if (item.node >= m_visited.size() || m_visited[item.node]) continue;
            m_visited[item.node] = true;

            const Json& node = m_json["nodes"][item.node];
            const Mat4 world = localMatrix(node) * item.parent;
            if (node.has("mesh")) {
                const Json& primitives = m_json["meshes"][whole(node["mesh"])]["primitives"];
                for (size_t i = 0; i < primitives.size(); ++i)
                    addPrimitive(primitives[i], node.has("skin") ? Mat4() : world);
            }
            for (size_t i = 0; i < node["children"].size(); ++i) stack.push_back({whole(node["children"][i]), world});
        }
    }

    static Mat4 localMatrix(const Json& node) {
        const auto get = [&](const char* key, size_t i, double fallback) {
            return float(node[key][i].number(fallback));
        };
        if (node["matrix"].size() == 16) {
            Mat4 m;
            for (size_t i = 0; i < 16; ++i) m.m[i / 4][i % 4] = get("matrix", i, 0);
            return m;
        }
        return Mat4::transform(
            {get("translation", 0, 0), get("translation", 1, 0), get("translation", 2, 0)},
            {get("rotation", 0, 0), get("rotation", 1, 0), get("rotation", 2, 0), get("rotation", 3, 1)},
            {get("scale", 0, 1), get("scale", 1, 1), get("scale", 2, 1)});
    }

    std::vector<uint32_t> triangles(const Json& primitive, size_t vertexCount) {
        std::vector<uint32_t> order;
        if (primitive.has("indices")) {
            const Accessor a = accessor(whole(primitive["indices"]));
            if (!a.isIndexType()) fail("the index format is not supported");
            order.resize(a.count);
            for (size_t i = 0; i < a.count; ++i) {
                order[i] = a.index(i);
                if (order[i] >= vertexCount) fail("an index points past the last vertex");
            }
        } else {
            order.resize(vertexCount);
            for (size_t i = 0; i < vertexCount; ++i) order[i] = uint32_t(i);
        }

        const size_t mode = whole(primitive["mode"], 4);
        if (mode == 4) {
            order.resize(order.size() / 3 * 3);
            return order;
        }
        std::vector<uint32_t> out;
        if (mode != 5 && mode != 6) {
            warn("points and lines are not drawn");
            return out;
        }
        for (size_t i = 2; i < order.size(); ++i) {
            const uint32_t first = mode == 6 ? order[0] : order[i - 2];
            const bool flip = mode == 5 && i % 2;
            out.insert(out.end(), {first, order[flip ? i : i - 1], order[flip ? i - 1 : i]});
        }
        return out;
    }

    void addPrimitive(const Json& primitive, const Mat4& world) {
        const Json& attributes = primitive["attributes"];
        if (primitive["extensions"].has("KHR_draco_mesh_compression") && !attributes.has("POSITION"))
            fail("compressed meshes are not supported");
        if (!attributes.has("POSITION")) return;

        const Accessor positions = accessor(whole(attributes["POSITION"]));
        if (positions.components != 3) fail("the position format is not supported");
        const auto optional = [&](const char* name, int least) {
            Accessor a;
            if (attributes.has(name)) a = accessor(whole(attributes[name]));
            if (a.count && (a.count < positions.count || a.components < least)) fail("{} has the wrong size", name);
            return a;
        };
        const Accessor normals = optional("NORMAL", 3), uvs = optional("TEXCOORD_0", 2);
        const Accessor colors = optional("COLOR_0", 3);

        const Vec3 rows[3] = {
            {world._11, world._12, world._13}, {world._21, world._22, world._23}, {world._31, world._32, world._33}};
        const float side = dot(rows[0], cross(rows[1], rows[2])) < 0 ? -1.0f : 1.0f;
        const Vec3 normalRows[3] = {cross(rows[1], rows[2]) * side, cross(rows[2], rows[0]) * side,
                                    cross(rows[0], rows[1]) * side};

        std::vector<Vertex> vertices(positions.count);
        for (size_t i = 0; i < positions.count; ++i) {
            Vertex& v = vertices[i];
            const Vec3 p = world.point({positions.value(i, 0), positions.value(i, 1), positions.value(i, 2)});
            if (!std::isfinite(p.x + p.y + p.z)) fail("a vertex position is not a number");
            v.position = {-p.x, p.y, p.z};
            if (normals.count) {
                const Vec3 n = normalize(normalRows[0] * normals.value(i, 0) + normalRows[1] * normals.value(i, 1) +
                                             normalRows[2] * normals.value(i, 2),
                                         {0, 1, 0});
                v.normal = {-n.x, n.y, n.z};
            }
            if (uvs.count) v.uv = {uvs.value(i, 0), uvs.value(i, 1)};
            if (colors.count) {
                uint32_t packed = 0;
                for (int c = 0; c < 4; ++c) {
                    const float channel = c < colors.components ? saturate(colors.value(i, c)) : 1.0f;
                    packed |= uint32_t(channel * 255 + 0.5f) << (c * 8);
                }
                v.color = packed;
            }
        }

        std::vector<uint32_t> order = triangles(primitive, vertices.size());
        // glTF triangles wind the other way round, unless the node itself is mirrored.
        if (side > 0)
            for (size_t i = 0; i < order.size(); i += 3) std::swap(order[i + 1], order[i + 2]);
        appendMesh(partFor(primitive["material"]).mesh, std::move(vertices), std::move(order), normals.count == 0);
    }

    static void appendMesh(MeshData& mesh, std::vector<Vertex> vertices, std::vector<uint32_t> order,
                           bool makeNormals) {
        if (makeNormals) {
            std::vector<Vertex> separate(order.size());
            for (size_t i = 0; i < order.size(); ++i) separate[i] = vertices[order[i]];
            for (size_t i = 0; i < order.size(); i += 3) {
                const Vec3 a = separate[i].position;
                const Vec3 n = normalize(cross(separate[i + 1].position - a, separate[i + 2].position - a), {0, 1, 0});
                for (size_t k = 0; k < 3; ++k) separate[i + k].normal = n, order[i + k] = uint32_t(i + k);
            }
            vertices = std::move(separate);
        }
        const uint32_t base = uint32_t(mesh.vertices.size());
        for (uint32_t& i : order) i += base;
        mesh.vertices.insert(mesh.vertices.end(), vertices.begin(), vertices.end());
        mesh.indices.insert(mesh.indices.end(), order.begin(), order.end());
    }

    std::filesystem::path m_folder;
    std::vector<uint8_t> m_file;
    std::span<const uint8_t> m_binary;
    Json m_json;
    std::vector<std::vector<uint8_t>> m_owned;
    std::vector<std::span<const uint8_t>> m_buffers;
    std::vector<bool> m_visited;
    std::map<size_t, std::shared_ptr<const Image>> m_images;
    std::map<size_t, size_t> m_parts;
    ModelData m_model;
};

}

ModelData loadGltf(const std::filesystem::path& path) { return GltfLoader(path).load(); }

}
