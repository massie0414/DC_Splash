/* 小さなベクトルの道具 */
#ifndef VEC_H
#define VEC_H

#include <math.h>
#include <stdint.h>

typedef struct { float x, y, z; } vec3_t;

static inline vec3_t v3(float x, float y, float z) { return (vec3_t){x, y, z}; }
static inline vec3_t v_add(vec3_t a, vec3_t b) { return v3(a.x + b.x, a.y + b.y, a.z + b.z); }
static inline vec3_t v_sub(vec3_t a, vec3_t b) { return v3(a.x - b.x, a.y - b.y, a.z - b.z); }
static inline vec3_t v_mul(vec3_t a, float s) { return v3(a.x * s, a.y * s, a.z * s); }
static inline vec3_t v_scale(vec3_t a, vec3_t b) { return v3(a.x * b.x, a.y * b.y, a.z * b.z); }
static inline vec3_t v_div(vec3_t a, vec3_t b) { return v3(a.x / b.x, a.y / b.y, a.z / b.z); }
/* a + b * s */
static inline vec3_t v_mad(vec3_t a, vec3_t b, float s) {
    return v3(a.x + b.x * s, a.y + b.y * s, a.z + b.z * s);
}
static inline vec3_t v_mid(vec3_t a, vec3_t b) { return v_mul(v_add(a, b), 0.5f); }
static inline float v_dot(vec3_t a, vec3_t b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static inline vec3_t v_cross(vec3_t a, vec3_t b) {
    return v3(a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x);
}
static inline float v_len(vec3_t a) { return sqrtf(v_dot(a, a)); }
static inline vec3_t v_norm(vec3_t a) { return v_mul(a, 1.0f / sqrtf(v_dot(a, a) + 1e-12f)); }

static inline float clampf(float x, float lo, float hi) { return x < lo ? lo : x > hi ? hi : x; }
static inline float lerpf(float a, float b, float t) { return a + (b - a) * t; }

/* 0..1 の色を ARGB8888 にまとめる */
static inline uint32_t pack_argb(float a, float r, float g, float b) {
    const uint32_t ia = (uint32_t)(clampf(a, 0, 1) * 255.0f), ir = (uint32_t)(clampf(r, 0, 1) * 255.0f);
    const uint32_t ig = (uint32_t)(clampf(g, 0, 1) * 255.0f), ib = (uint32_t)(clampf(b, 0, 1) * 255.0f);
    return ia << 24 | ir << 16 | ig << 8 | ib;
}

#endif
