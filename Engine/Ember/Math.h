// Conventions: left-handed, +Y up, +Z forward, row vectors (v * M), radians.
#pragma once
#include <DirectXMath.h>
#include <algorithm>
#include <cmath>

namespace ember {

constexpr float Pi = 3.14159265358979f;
constexpr float radians(float degrees) { return degrees * Pi / 180.0f; }

inline float lerp(float a, float b, float t) { return a + (b - a) * t; }
inline float saturate(float v) { return std::clamp(v, 0.0f, 1.0f); }

inline float damp(float a, float b, float speed, float dt) { return lerp(a, b, 1.0f - std::exp(-speed * dt)); }

struct Vec2 {
    float x = 0, y = 0;
};

struct Vec3 {
    float x = 0, y = 0, z = 0;

    constexpr Vec3() = default;
    constexpr Vec3(float x_, float y_, float z_) : x(x_), y(y_), z(z_) {}
    explicit constexpr Vec3(float s) : x(s), y(s), z(s) {}

    Vec3 operator+(Vec3 o) const { return {x + o.x, y + o.y, z + o.z}; }
    Vec3 operator-(Vec3 o) const { return {x - o.x, y - o.y, z - o.z}; }
    Vec3 operator*(Vec3 o) const { return {x * o.x, y * o.y, z * o.z}; }
    Vec3 operator*(float s) const { return {x * s, y * s, z * s}; }
    Vec3 operator/(float s) const { return {x / s, y / s, z / s}; }
    Vec3 operator-() const { return {-x, -y, -z}; }
    Vec3& operator+=(Vec3 o) { return *this = *this + o; }
    Vec3& operator-=(Vec3 o) { return *this = *this - o; }
    Vec3& operator*=(float s) { return *this = *this * s; }

    float& operator[](int i) { return i == 0 ? x : i == 1 ? y : z; }
    float operator[](int i) const { return i == 0 ? x : i == 1 ? y : z; }
};
inline Vec3 operator*(float s, Vec3 v) { return v * s; }

inline float dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3 cross(Vec3 a, Vec3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline float length(Vec3 v) { return std::sqrt(dot(v, v)); }
inline Vec3 normalize(Vec3 v, Vec3 fallback = {0, 0, 0}) {
    const float len = length(v);
    return len > 1e-6f ? v / len : fallback;
}
inline Vec3 lerp(Vec3 a, Vec3 b, float t) { return a + (b - a) * t; }
inline Vec3 damp(Vec3 a, Vec3 b, float speed, float dt) { return lerp(a, b, 1.0f - std::exp(-speed * dt)); }
inline Vec3 flat(Vec3 v) { return {v.x, 0, v.z}; }
inline Vec3 moveTowards(Vec3 from, Vec3 to, float maxStep) {
    const Vec3 d = to - from;
    const float len = length(d);
    return len <= maxStep || len < 1e-6f ? to : from + d * (maxStep / len);
}

struct Quat {
    float x = 0, y = 0, z = 0, w = 1;

    static Quat axisAngle(Vec3 axis, float angle) {
        axis = normalize(axis);
        const float s = std::sin(angle * 0.5f);
        return {axis.x * s, axis.y * s, axis.z * s, std::cos(angle * 0.5f)};
    }
    static Quat yaw(float angle) { return axisAngle({0, 1, 0}, angle); }

    // a * b rotates by b first, then by a.
    Quat operator*(Quat b) const {
        return {w * b.x + x * b.w + y * b.z - z * b.y, w * b.y - x * b.z + y * b.w + z * b.x,
                w * b.z + x * b.y - y * b.x + z * b.w, w * b.w - x * b.x - y * b.y - z * b.z};
    }
    Vec3 rotate(Vec3 v) const {
        const Vec3 q{x, y, z};
        const Vec3 t = cross(q, v) * 2.0f;
        return v + t * w + cross(q, t);
    }
};

inline Quat nlerp(Quat a, Quat b, float t) {
    if (a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w < 0) b = {-b.x, -b.y, -b.z, -b.w};
    Quat q{lerp(a.x, b.x, t), lerp(a.y, b.y, t), lerp(a.z, b.z, t), lerp(a.w, b.w, t)};
    const float len = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    return {q.x / len, q.y / len, q.z / len, q.w / len};
}

struct Mat4 : DirectX::XMFLOAT4X4 {
    Mat4() { DirectX::XMStoreFloat4x4(this, DirectX::XMMatrixIdentity()); }
    Mat4(DirectX::FXMMATRIX m) { DirectX::XMStoreFloat4x4(this, m); }
    DirectX::XMMATRIX simd() const { return DirectX::XMLoadFloat4x4(this); }

    Mat4 operator*(const Mat4& o) const { return DirectX::XMMatrixMultiply(simd(), o.simd()); }
    Vec3 point(Vec3 p) const {
        return {p.x * _11 + p.y * _21 + p.z * _31 + _41, p.x * _12 + p.y * _22 + p.z * _32 + _42,
                p.x * _13 + p.y * _23 + p.z * _33 + _43};
    }

    static Mat4 transform(Vec3 position, Quat r, Vec3 scale) {
        using namespace DirectX;
        return XMMatrixAffineTransformation(XMVectorSet(scale.x, scale.y, scale.z, 0), XMVectorZero(),
                                            XMVectorSet(r.x, r.y, r.z, r.w),
                                            XMVectorSet(position.x, position.y, position.z, 0));
    }
};

struct Color {
    float r = 1, g = 1, b = 1, a = 1;

    static constexpr Color hex(unsigned rgb, float alpha = 1.0f) {
        return {((rgb >> 16) & 255) / 255.0f, ((rgb >> 8) & 255) / 255.0f, (rgb & 255) / 255.0f, alpha};
    }
    Color alpha(float value) const { return {r, g, b, value}; }
};

}
