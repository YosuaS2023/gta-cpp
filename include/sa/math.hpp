#pragma once
#include <array>
#include <cmath>

namespace sa {

struct Vec2 {
    float x = 0.0f, y = 0.0f;
};

struct Vec3 {
    float x = 0.0f, y = 0.0f, z = 0.0f;
};

struct Vec4 {
    float x = 0.0f, y = 0.0f, z = 0.0f, w = 0.0f;
};

using Color4 = std::array<uint8_t, 4>;

struct Mat4 {
    std::array<float, 16> m = {
        1.0f, 0.0f, 0.0f, 0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        0.0f, 0.0f, 0.0f, 1.0f
    };

    static inline Mat4 identity() { return Mat4{}; }
    const float* data() const { return m.data(); }
    float* data() { return m.data(); }
};

inline Mat4 model_matrix(const Vec3& pos, const Vec4& q, bool raw = false) {
    float x = raw ? q.x : -q.x;
    float y = raw ? q.y : -q.y;
    float z = raw ? q.z : -q.z;
    float w = q.w;

    float n = std::sqrt(x * x + y * y + z * z + w * w);
    if (n > 1e-6f) {
        x /= n; y /= n; z /= n; w /= n;
    } else {
        x = 0.0f; y = 0.0f; z = 0.0f; w = 1.0f;
    }

    Mat4 out;
    out.m = {
        1.0f - 2.0f * (y * y + z * z), 2.0f * (x * y + z * w),        2.0f * (x * z - y * w),        0.0f,
        2.0f * (x * y - z * w),        1.0f - 2.0f * (x * x + z * z), 2.0f * (y * z + x * w),        0.0f,
        2.0f * (x * z + y * w),        2.0f * (y * z - x * w),        1.0f - 2.0f * (x * x + y * y), 0.0f,
        pos.x,                         pos.y,                         pos.z,                         1.0f
    };
    return out;
}

}
