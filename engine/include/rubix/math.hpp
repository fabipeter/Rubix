#pragma once

#include <cmath>
#include <cstdint>
#include <string>
#include <algorithm>
#include <array>

namespace rubix {

struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;

    constexpr Vec3() = default;
    constexpr Vec3(float x_, float y_, float z_) : x(x_), y(y_), z(z_) {}

    Vec3 operator+(const Vec3& o) const { return {x + o.x, y + o.y, z + o.z}; }
    Vec3 operator-(const Vec3& o) const { return {x - o.x, y - o.y, z - o.z}; }
    Vec3 operator*(float s) const { return {x * s, y * s, z * s}; }
    Vec3 operator/(float s) const { return s != 0.0f ? Vec3{x / s, y / s, z / s} : Vec3{}; }
    Vec3 operator-() const { return {-x, -y, -z}; }
    Vec3& operator+=(const Vec3& o) { x += o.x; y += o.y; z += o.z; return *this; }
    Vec3& operator-=(const Vec3& o) { x -= o.x; y -= o.y; z -= o.z; return *this; }
    Vec3& operator*=(float s) { x *= s; y *= s; z *= s; return *this; }

    float dot(const Vec3& o) const { return x * o.x + y * o.y + z * o.z; }
    Vec3 cross(const Vec3& o) const {
        return {
            y * o.z - z * o.y,
            z * o.x - x * o.z,
            x * o.y - y * o.x
        };
    }
    float lengthSq() const { return x * x + y * y + z * z; }
    float length() const { return std::sqrt(lengthSq()); }
    Vec3 normalized() const {
        float l = length();
        return l > 1e-6f ? (*this / l) : Vec3{0, 0, 0};
    }
};

struct Color3 {
    float r = 0.64f;
    float g = 0.64f;
    float b = 0.64f;

    constexpr Color3() = default;
    constexpr Color3(float r_, float g_, float b_) : r(r_), g(g_), b(b_) {}

    static Color3 fromRGB(int r_, int g_, int b_) {
        return {
            std::clamp(r_, 0, 255) / 255.0f,
            std::clamp(g_, 0, 255) / 255.0f,
            std::clamp(b_, 0, 255) / 255.0f
        };
    }

    int r255() const { return static_cast<int>(std::round(std::clamp(r, 0.0f, 1.0f) * 255.0f)); }
    int g255() const { return static_cast<int>(std::round(std::clamp(g, 0.0f, 1.0f) * 255.0f)); }
    int b255() const { return static_cast<int>(std::round(std::clamp(b, 0.0f, 1.0f) * 255.0f)); }
};

struct CFrame {
    Vec3 position{0, 0, 0};
    Vec3 rotation{0, 0, 0}; // Euler angles in degrees (pitch, yaw, roll)

    CFrame() = default;
    explicit CFrame(const Vec3& pos) : position(pos) {}
    CFrame(const Vec3& pos, const Vec3& rot) : position(pos), rotation(rot) {}
};

// Column-major 4x4 matrix compatible with Metal / OpenGL
struct Mat4 {
    std::array<float, 16> m{};

    static Mat4 identity() {
        Mat4 res;
        res.m = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
        return res;
    }

    static Mat4 translation(const Vec3& t) {
        Mat4 res = identity();
        res.m[12] = t.x;
        res.m[13] = t.y;
        res.m[14] = t.z;
        return res;
    }

    static Mat4 scale(const Vec3& s) {
        Mat4 res = identity();
        res.m[0] = s.x;
        res.m[5] = s.y;
        res.m[10] = s.z;
        return res;
    }

    static Mat4 rotationX(float rad) {
        Mat4 res = identity();
        float c = std::cos(rad), s = std::sin(rad);
        res.m[5] = c;  res.m[6] = s;
        res.m[9] = -s; res.m[10] = c;
        return res;
    }

    static Mat4 rotationY(float rad) {
        Mat4 res = identity();
        float c = std::cos(rad), s = std::sin(rad);
        res.m[0] = c; res.m[2] = -s;
        res.m[8] = s; res.m[10] = c;
        return res;
    }

    static Mat4 rotationZ(float rad) {
        Mat4 res = identity();
        float c = std::cos(rad), s = std::sin(rad);
        res.m[0] = c;  res.m[1] = s;
        res.m[4] = -s; res.m[5] = c;
        return res;
    }

    static Mat4 perspective(float fovYRad, float aspect, float nearZ, float farZ) {
        Mat4 res{};
        float f = 1.0f / std::tan(fovYRad * 0.5f);
        res.m[0] = f / aspect;
        res.m[5] = f;
        res.m[10] = farZ / (nearZ - farZ);
        res.m[11] = -1.0f;
        res.m[14] = (farZ * nearZ) / (nearZ - farZ);
        return res;
    }

    static Mat4 lookAt(const Vec3& eye, const Vec3& center, const Vec3& up) {
        Vec3 f = (center - eye).normalized();
        Vec3 s = f.cross(up).normalized();
        Vec3 u = s.cross(f);
        Mat4 res = identity();
        res.m[0] = s.x;  res.m[4] = s.y;  res.m[8]  = s.z;  res.m[12] = -s.dot(eye);
        res.m[1] = u.x;  res.m[5] = u.y;  res.m[9]  = u.z;  res.m[13] = -u.dot(eye);
        res.m[2] = -f.x; res.m[6] = -f.y; res.m[10] = -f.z; res.m[14] = f.dot(eye);
        return res;
    }

    Mat4 operator*(const Mat4& b) const {
        Mat4 r{};
        for (int col = 0; col < 4; ++col) {
            for (int row = 0; row < 4; ++row) {
                float sum = 0.0f;
                for (int k = 0; k < 4; ++k) {
                    sum += m[k * 4 + row] * b.m[col * 4 + k];
                }
                r.m[col * 4 + row] = sum;
            }
        }
        return r;
    }
};

struct AABB {
    Vec3 min;
    Vec3 max;

    bool intersects(const AABB& o) const {
        return (min.x <= o.max.x && max.x >= o.min.x) &&
               (min.y <= o.max.y && max.y >= o.min.y) &&
               (min.z <= o.max.z && max.z >= o.min.z);
    }

    bool rayIntersect(const Vec3& origin, const Vec3& dir, float& tOut) const {
        float tmin = -1e30f;
        float tmax = 1e30f;
        const float o[3] = {origin.x, origin.y, origin.z};
        const float d[3] = {dir.x, dir.y, dir.z};
        const float mn[3] = {min.x, min.y, min.z};
        const float mx[3] = {max.x, max.y, max.z};
        for (int i = 0; i < 3; ++i) {
            if (std::fabs(d[i]) < 1e-7f) {
                if (o[i] < mn[i] || o[i] > mx[i]) return false;
            } else {
                float inv = 1.0f / d[i];
                float t1 = (mn[i] - o[i]) * inv;
                float t2 = (mx[i] - o[i]) * inv;
                if (t1 > t2) std::swap(t1, t2);
                tmin = std::max(tmin, t1);
                tmax = std::min(tmax, t2);
                if (tmin > tmax) return false;
            }
        }
        if (tmax < 0.0f) return false;
        tOut = tmin >= 0.0f ? tmin : tmax;
        return true;
    }
};

} // namespace rubix
