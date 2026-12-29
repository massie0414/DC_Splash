#include <string.h>
#include "vec.h"
#include "water.h"

#define N WATER_SIZE
#define WAVE_SPEED 2.3f   /* 波の速さ [m/s] */
#define DAMPING 0.55f     /* 波の減衰 [1/s] */
#define VISCOSITY 0.03f   /* 細かい波ほど早く消す */
#define FOAM_DECAY 0.42f  /* 泡の減衰 [1/s] */
#define FOAM_SPREAD 0.012f
#define EDGE 14           /* この幅で波を弱め、端での跳ね返りを防ぐ */

/* f[1] は計算の途中で使う。cur で入れ替える */
static float height[N][N], velocity[2][N][N], foam[2][N][N];
static float edge_damping[N];
static water_sample_t samples[N][N];
static int cur;

void water_reset(void) {
    memset(height, 0, sizeof(height));
    memset(velocity, 0, sizeof(velocity));
    memset(foam, 0, sizeof(foam));
    memset(samples, 0, sizeof(samples));
    for (int i = 0; i < N; ++i) {
        const int d = i < N - 1 - i ? i : N - 1 - i;
        const float t = clampf(1.0f - (float)d / EDGE, 0.0f, 1.0f);
        edge_damping[i] = t * t * 9.0f;
    }
}

void water_step(float dt) {
    const float inv_cell2 = 1.0f / (WATER_CELL * WATER_CELL);
    const float wave = WAVE_SPEED * WAVE_SPEED * inv_cell2 * dt, viscosity = VISCOSITY * inv_cell2 * dt;
    const float spread = FOAM_SPREAD * inv_cell2 * dt, keep = 1.0f - FOAM_DECAY * dt;
    float (*v0)[N] = velocity[cur], (*v1)[N] = velocity[cur ^ 1];
    float (*f0)[N] = foam[cur], (*f1)[N] = foam[cur ^ 1];

    /* 加速度 = 速さ^2 * (周囲との高さの差) + 粘性。泡は少しずつ広がりながら消える */
    for (int z = 1; z < N - 1; ++z) {
        const float *h = height[z], *up = height[z - 1], *down = height[z + 1];
        for (int x = 1; x < N - 1; ++x) {
            const float lap_h = h[x - 1] + h[x + 1] + up[x] + down[x] - 4.0f * h[x];
            const float lap_v = v0[z][x - 1] + v0[z][x + 1] + v0[z - 1][x] + v0[z + 1][x] - 4.0f * v0[z][x];
            const float lap_f = f0[z][x - 1] + f0[z][x + 1] + f0[z - 1][x] + f0[z + 1][x] - 4.0f * f0[z][x];
            const float damping = DAMPING + edge_damping[x] + edge_damping[z];
            v1[z][x] = (v0[z][x] + lap_h * wave + lap_v * viscosity) * (1.0f - damping * dt);
            f1[z][x] = (f0[z][x] + lap_f * spread) * keep;
        }
    }
    for (int z = 1; z < N - 1; ++z)
        for (int x = 1; x < N - 1; ++x)
            height[z][x] = (height[z][x] + v1[z][x] * dt) * (1.0f - (edge_damping[x] + edge_damping[z]) * dt);
    cur ^= 1;
}

void water_prepare(void) {
    const float k = 0.5f / WATER_CELL;
    for (int z = 1; z < N - 1; ++z) {
        for (int x = 1; x < N - 1; ++x) {
            samples[z][x] = (water_sample_t){
                height[z][x],
                (height[z][x + 1] - height[z][x - 1]) * k,
                (height[z + 1][x] - height[z - 1][x]) * k,
                foam[cur][z][x],
            };
        }
    }
}

/* 半径の 2.5 倍までの格子点に、中心からの距離に応じた値を足す */
static void stamp(float field[N][N], float x, float z, float radius, float amount, int ring, float limit) {
    const float cx = (x + WATER_HALF) / WATER_CELL, cz = (z + WATER_HALF) / WATER_CELL;
    const float reach = 2.5f * radius / WATER_CELL, k = WATER_CELL * WATER_CELL / (radius * radius);
    const int x0 = (int)fmaxf(1, cx - reach + 1), x1 = (int)fminf(N - 2, cx + reach);
    const int z0 = (int)fmaxf(1, cz - reach + 1), z1 = (int)fminf(N - 2, cz + reach);
    for (int iz = z0; iz <= z1; ++iz) {
        for (int ix = x0; ix <= x1; ++ix) {
            const float dx = ix - cx, dz = iz - cz, q = (dx * dx + dz * dz) * k;
            field[iz][ix] = fminf(field[iz][ix] + amount * expf(-q) * (ring ? 1.0f - q : 1.0f), limit);
        }
    }
}

void water_push(float x, float z, float radius, float v) {
    stamp(velocity[cur], x, z, radius, v, 1, 1e9f);
}

void water_add_foam(float x, float z, float radius, float amount) {
    stamp(foam[cur], x, z, radius, amount, 0, 1.2f);
}

float water_height(float x, float z) {
    const float cx = (x + WATER_HALF) / WATER_CELL, cz = (z + WATER_HALF) / WATER_CELL;
    if (!(cx >= 0 && cz >= 0 && cx < N - 1 && cz < N - 1))
        return 0.0f;
    const int ix = (int)cx, iz = (int)cz;
    const float u = cx - ix, v = cz - iz, *a = &height[iz][ix], *b = a + N;
    return lerpf(lerpf(a[0], a[1], u), lerpf(b[0], b[1], u), v);
}

water_sample_t water_sample(float x, float z) {
    const float cx = (x + WATER_HALF) / WATER_CELL, cz = (z + WATER_HALF) / WATER_CELL;
    if (!(cx >= 0 && cz >= 0 && cx < N - 1 && cz < N - 1))
        return (water_sample_t){0, 0, 0, 0};
    const int ix = (int)cx, iz = (int)cz;
    const float u = cx - ix, v = cz - iz;
    const float w11 = u * v, w01 = u - w11, w10 = v - w11, w00 = 1.0f - u - w10;
    const water_sample_t *a = &samples[iz][ix], *b = a + N;
    return (water_sample_t){
        a[0].height * w00 + a[1].height * w01 + b[0].height * w10 + b[1].height * w11,
        a[0].slope_x * w00 + a[1].slope_x * w01 + b[0].slope_x * w10 + b[1].slope_x * w11,
        a[0].slope_z * w00 + a[1].slope_z * w01 + b[0].slope_z * w10 + b[1].slope_z * w11,
        a[0].foam * w00 + a[1].foam * w01 + b[0].foam * w10 + b[1].foam * w11,
    };
}
