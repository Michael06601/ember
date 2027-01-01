#include "Files.h"
#include "ModelFile.h"
#include <array>
#include <charconv>
#include <format>
#include <map>
#include <stdexcept>

namespace ember {
namespace {

class Line {
public:
    explicit Line(std::string_view text) : m_rest(text) {}

    std::string_view word() {
        skipSpace();
        const size_t end = std::min(m_rest.find_first_of(" \t"), m_rest.size());
        const std::string_view result = m_rest.substr(0, end);
        m_rest.remove_prefix(end);
        return result;
    }
    float number(float fallback = 0) {
        const std::string_view text = word();
        float value = fallback;
        std::from_chars(text.data(), text.data() + text.size(), value);
        return std::isfinite(value) ? value : fallback;
    }
    std::string_view rest() {
        skipSpace();
        return m_rest;
    }

private:
    void skipSpace() { m_rest.remove_prefix(std::min(m_rest.find_first_not_of(" \t"), m_rest.size())); }
    std::string_view m_rest;
};

template <class Fn>
void eachLine(const std::filesystem::path& path, Fn&& fn) {
    const auto bytes = readFile(path);
    std::string_view text(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    while (!text.empty()) {
        const size_t end = std::min(text.find('\n'), text.size());
        std::string_view line = text.substr(0, end);
        text.remove_prefix(std::min(end + 1, text.size()));
        line = line.substr(0, line.find_last_not_of(" \t\r") + 1);
        if (!line.empty() && line[0] != '#') fn(Line(line));
    }
}

class ObjLoader {
public:
    explicit ObjLoader(const std::filesystem::path& path) : m_folder(path.parent_path()) {
        eachLine(path, [this](Line line) { read(line); });
        std::erase_if(m_model.parts, [](const auto& part) { return part.mesh.indices.empty(); });
    }
    ModelData result() { return std::move(m_model); }

private:
    using Corner = std::array<int, 3>;  // position, texture coordinate, normal; -1 = none

    void read(Line line) {
        const std::string_view kind = line.word();
        if (kind == "v") {
            const float x = line.number(), y = line.number(), z = line.number();
            m_positions.push_back({-x, y, z});
        } else if (kind == "vt") {
            const float u = line.number(), v = line.number();
            m_uvs.push_back({u, 1 - v});
        } else if (kind == "vn") {
            const float x = line.number(), y = line.number(), z = line.number();
            m_normals.push_back(normalize({-x, y, z}, {0, 1, 0}));
        } else if (kind == "f") {
            face(line);
        } else if (kind == "usemtl") {
            m_part = partFor(std::string(line.rest()));
        } else if (kind == "mtllib") {
            try {
                eachLine(m_folder / fromUtf8(line.rest()), [this](Line l) { readMaterial(l); });
            } catch (const std::exception& error) {
                m_model.warnings.push_back(error.what());
            }
        }
    }

    size_t partFor(const std::string& name) {
        const auto [it, isNew] = m_parts.try_emplace(name, m_model.parts.size());
        if (isNew) m_model.parts.emplace_back().material.color = {0.8f, 0.8f, 0.8f};
        return it->second;
    }

    void readMaterial(Line line) {
        const std::string_view kind = line.word();
        if (kind == "newmtl") {
            m_current = partFor(std::string(line.rest()));
            return;
        }
        if (m_current >= m_model.parts.size()) return;
        ModelData::Part& part = m_model.parts[m_current];
        Material& m = part.material;
        const auto readColor = [&] {
            const float r = line.number();
            const float g = line.number(r), b = line.number(r);
            const auto channel = [](float v) { return std::pow(saturate(v), 1 / 2.2f); };
            return Color{channel(r), channel(g), channel(b)};
        };
        if (kind == "Kd") {
            m.color = readColor();
        } else if (kind == "Ke") {
            const Color glow = readColor();
            m.emissive = glow.r + glow.g + glow.b > 0 ? 1.0f : 0.0f;
            m.emissiveColor = glow;
        } else if (kind == "Ns") {
            m.roughness = std::clamp(std::sqrt(2 / (std::max(line.number(), 0.0f) + 2)), 0.1f, 1.0f);
        } else if (kind == "Pr") {
            m.roughness = saturate(line.number());
        } else if (kind == "Pm") {
            m.metallic = saturate(line.number());
        } else if (kind == "map_Kd") {
            part.color = image(line);
            m.color = {1, 1, 1};
        } else if (kind == "map_Ke") {
            part.emissive = image(line);
        } else if (kind == "norm") {
            part.normal = image(line);
        }
    }

    std::shared_ptr<const Image> image(Line line) {
        std::string_view name = line.rest();
        if (name.starts_with('-')) name = name.substr(name.find_last_of(" \t") + 1);
        auto& cached = m_images[std::string(name)];
        try {
            if (!cached) cached = std::make_shared<Image>(loadImage(m_folder / fromUtf8(name)));
        } catch (const std::exception& error) {
            m_model.warnings.push_back(error.what());
        }
        return cached;
    }

    static int resolve(std::string_view text, size_t count) {
        int value = 0;
        std::from_chars(text.data(), text.data() + text.size(), value);
        if (value == 0) return -1;
        const long long index = value > 0 ? value - 1LL : (long long)count + value;
        if (index < 0 || index >= (long long)count)
            throw std::runtime_error("a face uses a vertex that does not exist");
        return int(index);
    }

    void face(Line line) {
        std::vector<Corner> corners;
        for (std::string_view word = line.word(); !word.empty(); word = line.word()) {
            std::array<std::string_view, 3> fields;
            for (std::string_view& field : fields) {
                const size_t slash = std::min(word.find('/'), word.size());
                field = word.substr(0, slash);
                word.remove_prefix(std::min(slash + 1, word.size()));
            }
            const Corner corner{resolve(fields[0], m_positions.size()), resolve(fields[1], m_uvs.size()),
                                resolve(fields[2], m_normals.size())};
            if (corner[0] < 0) throw std::runtime_error("a face has an invalid corner");
            corners.push_back(corner);
        }
        if (m_part >= m_model.parts.size()) m_part = partFor("");
        for (size_t i = 2; i < corners.size(); ++i) triangle(corners[0], corners[i], corners[i - 1]);
    }

    void triangle(const Corner& a, const Corner& b, const Corner& c) {
        MeshData& mesh = m_model.parts[m_part].mesh;
        const Vec3 origin = m_positions[a[0]];
        const Vec3 flatNormal = normalize(cross(m_positions[b[0]] - origin, m_positions[c[0]] - origin), {0, 1, 0});
        for (const Corner& corner : {a, b, c}) {
            const uint32_t next = uint32_t(mesh.vertices.size());
            if (corner[2] >= 0) {
                const auto [it, isNew] = m_known.try_emplace({m_part, corner}, next);
                mesh.indices.push_back(it->second);
                if (!isNew) continue;
            } else {
                mesh.indices.push_back(next);
            }
            mesh.vertices.push_back({m_positions[corner[0]], corner[2] >= 0 ? m_normals[corner[2]] : flatNormal,
                                     corner[1] >= 0 ? m_uvs[corner[1]] : Vec2{}});
        }
    }

    std::filesystem::path m_folder;
    std::vector<Vec3> m_positions, m_normals;
    std::vector<Vec2> m_uvs;
    std::map<std::string, size_t> m_parts;
    std::map<std::pair<size_t, Corner>, uint32_t> m_known;
    std::map<std::string, std::shared_ptr<const Image>> m_images;
    size_t m_part = SIZE_MAX, m_current = SIZE_MAX;
    ModelData m_model;
};

}

ModelData loadObj(const std::filesystem::path& path) { return ObjLoader(path).result(); }

ModelData loadModel(const std::filesystem::path& path) {
    std::string extension = toUtf8(path.extension());
    for (char& c : extension)
        if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
    try {
        ModelData model;
        if (extension == ".gltf" || extension == ".glb")
            model = loadGltf(path);
        else if (extension == ".obj")
            model = loadObj(path);
        else
            throw std::runtime_error("unknown model type; use .glb, .gltf or .obj");

        std::erase_if(model.parts, [](const auto& part) { return part.mesh.indices.empty(); });
        if (model.parts.empty()) throw std::runtime_error("the model has no triangles");
        model.min = model.max = model.parts[0].mesh.vertices[0].position;
        for (const auto& part : model.parts)
            for (const Vertex& v : part.mesh.vertices)
                for (int i = 0; i < 3; ++i) {
                    model.min[i] = std::min(model.min[i], v.position[i]);
                    model.max[i] = std::max(model.max[i], v.position[i]);
                }
        return model;
    } catch (const std::exception& error) {
        throw std::runtime_error(toUtf8(path.filename()) + ": " + error.what());
    }
}

}
