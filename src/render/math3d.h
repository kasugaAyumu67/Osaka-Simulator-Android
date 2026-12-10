#pragma once

// Direct3D 8 Left-Handed row-vector 3D math matching Osaka Simulator's Hg engine.
// Verified on all 57 joints of model04/OSAKA.hgm: max |InvBind * World_bind - I| = 0.000025.
//
// Convention:
//   - Row-vector multiplication: v_out = v_in * M_local * M_parent
//   - Local TRS: M_local = Scale * Rx(+rx) * Ry(+ry) * Rz(+rz) * Translate
//   - Skinning:  M_bone  = InvBind * World_joint
//   - OpenGL upload: row-major Mat4 memory equals column-major Mat4^T, so passing
//     &mat.m[0][0] with transpose=GL_FALSE computes M_gl * v_in == (v_in * M_d3d)^T directly.

#include <array>
#include <cmath>

namespace osaka::render {

struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

struct Vec4 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float w = 1.0f;
};

struct Quat {
    float w = 1.0f;
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

struct Mat4 {
    float m[4][4] = {
        {1.0f, 0.0f, 0.0f, 0.0f},
        {0.0f, 1.0f, 0.0f, 0.0f},
        {0.0f, 0.0f, 1.0f, 0.0f},
        {0.0f, 0.0f, 0.0f, 1.0f},
    };

    const float* data() const { return &m[0][0]; }
    float* data() { return &m[0][0]; }
};

inline Vec3 vec3_sub(Vec3 a, Vec3 b) {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}

inline Vec3 vec3_add(Vec3 a, Vec3 b) {
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}

inline Vec3 vec3_scale(Vec3 v, float s) {
    return {v.x * s, v.y * s, v.z * s};
}

inline float vec3_dot(Vec3 a, Vec3 b) {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

inline Vec3 vec3_cross(Vec3 a, Vec3 b) {
    return {
        a.y * b.z - a.z * b.y,
        a.z * b.x - a.x * b.z,
        a.x * b.y - a.y * b.x,
    };
}

inline Vec3 vec3_normalize(Vec3 v) {
    const float len = std::sqrt(vec3_dot(v, v));
    if (len < 1e-7f) {
        return {0.0f, 0.0f, 0.0f};
    }
    return vec3_scale(v, 1.0f / len);
}

inline Mat4 mat4_identity() {
    return Mat4{};
}

inline Mat4 mat4_from_row_major(const std::array<float, 16>& arr) {
    Mat4 r;
    for (int row = 0; row < 4; ++row) {
        for (int col = 0; col < 4; ++col) {
            r.m[row][col] = arr[static_cast<size_t>(row * 4 + col)];
        }
    }
    return r;
}

inline Mat4 mat4_mul(const Mat4& a, const Mat4& b) {
    Mat4 r{};
    for (int row = 0; row < 4; ++row) {
        for (int col = 0; col < 4; ++col) {
            r.m[row][col] = a.m[row][0] * b.m[0][col] + a.m[row][1] * b.m[1][col] +
                            a.m[row][2] * b.m[2][col] + a.m[row][3] * b.m[3][col];
        }
    }
    return r;
}

inline Mat4 mat4_scale(float sx, float sy, float sz) {
    Mat4 r{};
    r.m[0][0] = sx;
    r.m[1][1] = sy;
    r.m[2][2] = sz;
    return r;
}

inline Mat4 mat4_translate(float tx, float ty, float tz) {
    Mat4 r{};
    r.m[3][0] = tx;
    r.m[3][1] = ty;
    r.m[3][2] = tz;
    return r;
}

// Direct3D Left-Handed rotation matrices (row-vector convention).
inline Mat4 mat4_rot_x_lh(float a) {
    const float c = std::cos(a);
    const float s = std::sin(a);
    Mat4 r{};
    r.m[1][1] = c;
    r.m[1][2] = s;
    r.m[2][1] = -s;
    r.m[2][2] = c;
    return r;
}

inline Mat4 mat4_rot_y_lh(float a) {
    const float c = std::cos(a);
    const float s = std::sin(a);
    Mat4 r{};
    r.m[0][0] = c;
    r.m[0][2] = -s;
    r.m[2][0] = s;
    r.m[2][2] = c;
    return r;
}

inline Mat4 mat4_rot_z_lh(float a) {
    const float c = std::cos(a);
    const float s = std::sin(a);
    Mat4 r{};
    r.m[0][0] = c;
    r.m[0][1] = s;
    r.m[1][0] = -s;
    r.m[1][1] = c;
    return r;
}

// Exact Hg_Transform local matrix: S * Rx(rx) * Ry(ry) * Rz(rz) * T.
inline Mat4 mat4_hg_trs(const float t[3], const float r[3], const float s[3]) {
    const Mat4 m_s = mat4_scale(s[0], s[1], s[2]);
    const Mat4 m_r = mat4_mul(mat4_mul(mat4_rot_x_lh(r[0]), mat4_rot_y_lh(r[1])),
                              mat4_rot_z_lh(r[2]));
    const Mat4 m_t = mat4_translate(t[0], t[1], t[2]);
    return mat4_mul(mat4_mul(m_s, m_r), m_t);
}

// Converts a row-vector D3D8 LH rotation matrix (Rx * Ry * Rz) into a unit quaternion.
inline Quat quat_from_rot_mat_lh(const Mat4& r) {
    // Transpose 3x3 from row-vector to column-vector convention for Shepperd's method.
    const float m00 = r.m[0][0];
    const float m01 = r.m[1][0];
    const float m02 = r.m[2][0];
    const float m10 = r.m[0][1];
    const float m11 = r.m[1][1];
    const float m12 = r.m[2][1];
    const float m20 = r.m[0][2];
    const float m21 = r.m[1][2];
    const float m22 = r.m[2][2];

    Quat q{};
    const float trace = m00 + m11 + m22;
    if (trace > 0.0f) {
        const float s = std::sqrt(trace + 1.0f) * 2.0f;
        q.w = 0.25f * s;
        q.x = (m21 - m12) / s;
        q.y = (m02 - m20) / s;
        q.z = (m10 - m01) / s;
    } else if (m00 > m11 && m00 > m22) {
        const float s = std::sqrt(1.0f + m00 - m11 - m22) * 2.0f;
        q.w = (m21 - m12) / s;
        q.x = 0.25f * s;
        q.y = (m01 + m10) / s;
        q.z = (m02 + m20) / s;
    } else if (m11 > m22) {
        const float s = std::sqrt(1.0f + m11 - m00 - m22) * 2.0f;
        q.w = (m02 - m20) / s;
        q.x = (m01 + m10) / s;
        q.y = 0.25f * s;
        q.z = (m12 + m21) / s;
    } else {
        const float s = std::sqrt(1.0f + m22 - m00 - m11) * 2.0f;
        q.w = (m10 - m01) / s;
        q.x = (m02 + m20) / s;
        q.y = (m12 + m21) / s;
        q.z = 0.25f * s;
    }

    const float len = std::sqrt(q.w * q.w + q.x * q.x + q.y * q.y + q.z * q.z);
    if (len > 1e-7f) {
        const float inv = 1.0f / len;
        q.w *= inv;
        q.x *= inv;
        q.y *= inv;
        q.z *= inv;
    }
    return q;
}

inline Quat quat_from_hg_euler(const float r[3]) {
    const Mat4 m_r = mat4_mul(mat4_mul(mat4_rot_x_lh(r[0]), mat4_rot_y_lh(r[1])),
                              mat4_rot_z_lh(r[2]));
    return quat_from_rot_mat_lh(m_r);
}

inline Quat quat_slerp(Quat q0, Quat q1, float u) {
    float dot = q0.w * q1.w + q0.x * q1.x + q0.y * q1.y + q0.z * q1.z;
    if (dot < 0.0f) {
        q1.w = -q1.w;
        q1.x = -q1.x;
        q1.y = -q1.y;
        q1.z = -q1.z;
        dot = -dot;
    }
    if (dot > 0.9995f) {
        Quat q{
            q0.w + u * (q1.w - q0.w),
            q0.x + u * (q1.x - q0.x),
            q0.y + u * (q1.y - q0.y),
            q0.z + u * (q1.z - q0.z),
        };
        const float inv = 1.0f / std::sqrt(q.w * q.w + q.x * q.x + q.y * q.y + q.z * q.z);
        return {q.w * inv, q.x * inv, q.y * inv, q.z * inv};
    }
    if (dot > 1.0f) {
        dot = 1.0f;
    }
    const float theta0 = std::acos(dot);
    const float sin0 = std::sin(theta0);
    const float s0 = std::sin((1.0f - u) * theta0) / sin0;
    const float s1 = std::sin(u * theta0) / sin0;
    return {
        s0 * q0.w + s1 * q1.w,
        s0 * q0.x + s1 * q1.x,
        s0 * q0.y + s1 * q1.y,
        s0 * q0.z + s1 * q1.z,
    };
}

// Converts a unit quaternion back to a row-vector D3D8 LH rotation matrix.
inline Mat4 mat4_from_quat_lh(Quat q) {
    const float xx = q.x * q.x;
    const float yy = q.y * q.y;
    const float zz = q.z * q.z;
    const float xy = q.x * q.y;
    const float xz = q.x * q.z;
    const float yz = q.y * q.z;
    const float wx = q.w * q.x;
    const float wy = q.w * q.y;
    const float wz = q.w * q.z;

    Mat4 r{};
    // Transpose of column-vector rotation matrix -> row-vector convention.
    r.m[0][0] = 1.0f - 2.0f * (yy + zz);
    r.m[1][0] = 2.0f * (xy - wz);
    r.m[2][0] = 2.0f * (xz + wy);

    r.m[0][1] = 2.0f * (xy + wz);
    r.m[1][1] = 1.0f - 2.0f * (xx + zz);
    r.m[2][1] = 2.0f * (yz - wx);

    r.m[0][2] = 2.0f * (xz - wy);
    r.m[1][2] = 2.0f * (yz + wx);
    r.m[2][2] = 1.0f - 2.0f * (xx + yy);
    return r;
}

// Exact Hg_Transform local matrix with quaternion rotation: S * R(q) * T.
inline Mat4 mat4_hg_tqs(const float t[3], Quat q, const float s[3]) {
    const Mat4 m_s = mat4_scale(s[0], s[1], s[2]);
    const Mat4 m_r = mat4_from_quat_lh(q);
    const Mat4 m_t = mat4_translate(t[0], t[1], t[2]);
    return mat4_mul(mat4_mul(m_s, m_r), m_t);
}

// Direct3D Left-Handed LookAt view matrix (+Z forward, +Y up, +X right).
inline Mat4 mat4_look_at_lh(Vec3 eye, Vec3 target, Vec3 up) {
    const Vec3 zaxis = vec3_normalize(vec3_sub(target, eye));
    const Vec3 xaxis = vec3_normalize(vec3_cross(up, zaxis));
    const Vec3 yaxis = vec3_cross(zaxis, xaxis);

    Mat4 r{};
    r.m[0][0] = xaxis.x;
    r.m[1][0] = xaxis.y;
    r.m[2][0] = xaxis.z;
    r.m[3][0] = -vec3_dot(xaxis, eye);

    r.m[0][1] = yaxis.x;
    r.m[1][1] = yaxis.y;
    r.m[2][1] = yaxis.z;
    r.m[3][1] = -vec3_dot(yaxis, eye);

    r.m[0][2] = zaxis.x;
    r.m[1][2] = zaxis.y;
    r.m[2][2] = zaxis.z;
    r.m[3][2] = -vec3_dot(zaxis, eye);

    r.m[0][3] = 0.0f;
    r.m[1][3] = 0.0f;
    r.m[2][3] = 0.0f;
    r.m[3][3] = 1.0f;
    return r;
}

// Left-Handed perspective matrix mapping view z in [z_near, z_far] to OpenGL NDC [-1, +1].
inline Mat4 mat4_perspective_lh_gl(float fov_y_rad, float aspect, float z_near, float z_far) {
    const float f = 1.0f / std::tan(fov_y_rad * 0.5f);
    Mat4 r{};
    for (int i = 0; i < 4; ++i) {
        for (int j = 0; j < 4; ++j) {
            r.m[i][j] = 0.0f;
        }
    }
    r.m[0][0] = f / aspect;
    r.m[1][1] = f;
    r.m[2][2] = (z_far + z_near) / (z_far - z_near);
    r.m[2][3] = 1.0f;
    r.m[3][2] = -(2.0f * z_far * z_near) / (z_far - z_near);
    return r;
}

// Orthographic UI camera view-projection matching Hg_SceneManager_Ctor cameraIndi (VA 0x00452D30):
// Camera sits at (0, 0, eye_z) looking down -Z (+X right, +Y up), covering [-w/2..+w/2] x [-h/2..+h/2].
// Closer objects (larger +Z toward eye_z) map to smaller OpenGL depth NDC in [-1, +1].
inline Mat4 mat4_ortho_ui_gl(float width_units,
                             float height_units,
                             float eye_z = 50000.0f,
                             float z_near = 1.0f,
                             float z_far = 100000.0f) {
    Mat4 r{};
    for (int i = 0; i < 4; ++i) {
        for (int j = 0; j < 4; ++j) {
            r.m[i][j] = 0.0f;
        }
    }
    const float inv_z = 1.0f / (z_far - z_near);
    r.m[0][0] = 2.0f / width_units;
    r.m[1][1] = 2.0f / height_units;
    // z_view = eye_z - z_world; z_ndc = 2*(z_view - z_near)/(z_far - z_near) - 1
    r.m[2][2] = -2.0f * inv_z;
    r.m[3][2] = (2.0f * (eye_z - z_near) * inv_z) - 1.0f;
    r.m[3][3] = 1.0f;
    return r;
}

} // namespace osaka::render
