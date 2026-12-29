#include <kos.h>
#include <string.h>
#include "texture.h"

#define MAX_SIZE 256
#define TILE (SPRITE_SIZE / 4)

typedef struct { float a, r, g, b; } color_t;

static color_t canvas[MAX_SIZE * MAX_SIZE];
static uint32_t seed = 12345;

static float rnd(float a, float b) {
    seed = seed * 1103515245u + 12345u;
    return a + (b - a) * (seed >> 16 & 0x7fff) / 32767.0f;
}

static float smooth(float a, float b, float x) {
    const float t = clampf((x - a) / (b - a), 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

/* 左右と上下がつながるノイズ (0..1)。cells は格子の数 (2 の累乗) */
static float tile_noise(float x, float y, int cells, uint32_t salt) {
    const float fx = x * cells, fy = y * cells;
    const int ix = (int)fx, iy = (int)fy;
    const float tx = smooth(0, 1, fx - ix), ty = smooth(0, 1, fy - iy);
    float result = 0.0f;
    for (int i = 0; i < 4; ++i) {
        const int dx = i & 1, dy = i >> 1;
        uint32_t h = ((ix + dx) & (cells - 1)) * 374761393u + ((iy + dy) & (cells - 1)) * 668265263u + salt * 97531u;
        h = (h ^ (h >> 13)) * 1274126177u;
        result += (dx ? tx : 1 - tx) * (dy ? ty : 1 - ty) * ((h >> 16) / 65535.0f);
    }
    return result;
}

/* PVR が速く読める順番 (ツイドル形式) の番号。x と y のビットを交互に並べる */
static uint32_t twiddle(uint32_t x, uint32_t y) {
    uint32_t result = 0;
    for (int i = 0; i < 10; ++i)
        result |= (y >> i & 1) << (i * 2) | (x >> i & 1) << (i * 2 + 1);
    return result;
}

/* canvas をミップマップ付きで VRAM へ送る。小さい絵から順に並べる決まり */
static pvr_ptr_t upload(int size, bool alpha) {
    static uint16_t pixels[MAX_SIZE * MAX_SIZE * 4 / 3 + 32] __attribute__((aligned(32)));
    const uint32_t total = 3 + (size * size * 4 - 1) / 3; /* 先頭の 3 画素は空き */
    const uint32_t bytes = (total * 2 + 31) & ~31;
    memset(pixels, 0, sizeof(pixels));
    for (int s = size; s > 0; s /= 2) {
        uint16_t *level = pixels + 3 + (s * s - 1) / 3;
        for (int y = 0; y < s; ++y) {
            for (int x = 0; x < s; ++x) {
                const color_t *c = &canvas[y * s + x];
                const int r = clampf(c->r, 0, 1) * 255, g = clampf(c->g, 0, 1) * 255, b = clampf(c->b, 0, 1) * 255;
                const int a = clampf(c->a, 0, 1) * 15 + 0.5f;
                level[twiddle(x, y)] = alpha ? a << 12 | (r >> 4) << 8 | (g >> 4) << 4 | b >> 4
                                             : (r >> 3) << 11 | (g >> 2) << 5 | b >> 3;
            }
        }
        for (int y = 0; y < s / 2; ++y) { /* 縦横半分に縮める */
            for (int x = 0; x < s / 2; ++x) {
                const color_t *p = &canvas[y * 2 * s + x * 2], *q = p + s;
                const color_t half = {
                    (p[0].a + p[1].a + q[0].a + q[1].a) / 4, (p[0].r + p[1].r + q[0].r + q[1].r) / 4,
                    (p[0].g + p[1].g + q[0].g + q[1].g) / 4, (p[0].b + p[1].b + q[0].b + q[1].b) / 4,
                };
                canvas[y * (s / 2) + x] = half;
            }
        }
    }
    pvr_ptr_t texture = pvr_mem_malloc(bytes);
    if (texture)
        pvr_txr_load(pixels, texture, bytes);
    return texture;
}

/* ---- 空 ---------------------------------------------------------------- */

/* 明るさを 0..1 に収め、画面用のガンマを掛ける */
static float tone(float x) {
    x *= 0.8f;
    return powf(clampf(x * (2.51f * x + 0.03f) / (x * (2.43f * x + 0.59f) + 0.14f), 0, 1), 1.0f / 2.2f);
}

static void draw_sky(bool glint) {
    for (int y = 0; y < SKY_SIZE; ++y) {
        for (int x = 0; x < SKY_SIZE; ++x) {
            float side = ((x + 0.5f) / SKY_SIZE - 0.5f) / 0.49f, up = clampf(((y + 0.5f) / SKY_SIZE - 0.01f) / 0.98f, 0, 1);
            const float len2 = side * side + up * up;
            if (len2 > 1.0f)
                side *= 1.0f / sqrtf(len2);
            const float ahead = sqrtf(clampf(1.0f - len2, 0, 1));
            const float s = clampf(up * sun_direction.y + ahead * SUN_FLAT, 0, 1);
            color_t *c = &canvas[y * SKY_SIZE + x];
            if (glint) {
                const float k = powf(s, 260.0f) * 1.03f - 0.03f;
                *c = (color_t){1, k, k * 0.86f, k * 0.62f};
                continue;
            }
            const float warm = s * s * s, high = 1.0f - expf(-up * 4.5f);
            const float glow = 5.0f * (0.05f * powf(s, 24.0f) + 0.5f * powf(s, 400.0f)) + 40.0f * smooth(0.9990f, 0.9995f, s);
            *c = (color_t){
                1,
                tone(lerpf(lerpf(0.13f, 0.62f, warm), 0.025f, high) + glow * 1.00f),
                tone(lerpf(lerpf(0.19f, 0.33f, warm), 0.070f, high) + glow * 0.78f),
                tone(lerpf(lerpf(0.27f, 0.17f, warm), 0.160f, high) + glow * 0.52f),
            };
        }
    }
}

/* ---- しぶきの絵 --------------------------------------------------------- */

typedef struct { float x, y, r; } blob_t;

/* 大小の球をなめらかにつなげた形 (メタボール) の厚み。0..1.2 */
static float blob_height(const blob_t *blobs, int count, float x, float y) {
    float sum = 0.0f;
    for (int i = 0; i < count; ++i) {
        const float dx = x - blobs[i].x, dy = y - blobs[i].y, k = 1.0f - (dx * dx + dy * dy) / (blobs[i].r * blobs[i].r);
        if (k > 0.0f)
            sum += k * k;
    }
    return sqrtf(fminf(sum, 1.4f));
}

/* 塊の形から色を決める。中央は透け、ふちが明るい。upper = 上側ほど 1 (空の映り込み) */
static color_t water_color(float h, float upper) {
    const float rim = clampf(1.15f - h, 0, 1), light = 0.66f + 0.30f * rim + 0.22f * upper;
    return (color_t){smooth(0.12f, 0.38f, h) * lerpf(0.72f, 1.0f, rim), light, light, light};
}

static void draw_sprites(void) {
    memset(canvas, 0, sizeof(canvas));
    for (int variant = 0; variant < 4; ++variant) {
        blob_t lump[5], drops[26];
        const int lumps = 2 + variant;
        lump[0] = (blob_t){0, -0.12f, 0.72f};
        for (int i = 1; i < lumps; ++i) {
            const float angle = rnd(0, 6.2831853f), d = rnd(0.25f, 0.65f);
            lump[i] = (blob_t){cosf(angle) * d * 0.7f, sinf(angle) * d, rnd(0.22f, 0.46f)};
        }
        const int count = sizeof(drops) / sizeof(drops[0]);
        for (int i = 0; i < count; ++i) { /* 中央ほど密に、大きさはばらばらに */
            const float angle = rnd(0, 6.2831853f), d = rnd(0, 0.82f), s = rnd(0, 1);
            drops[i] = (blob_t){cosf(angle) * d, sinf(angle) * d, 0.055f + 0.15f * s * s * s};
        }
        for (int y = 0; y < TILE; ++y) {
            for (int x = 0; x < TILE; ++x) {
                const float px = (x + 0.5f) / TILE * 2 - 1, py = 1 - (y + 0.5f) / TILE * 2, up = 0.5f + 0.5f * py;
                color_t *c = &canvas[y * SPRITE_SIZE + variant * TILE + x];
                c[0] = water_color(blob_height(lump, lumps, px, py), up);
                c[TILE * SPRITE_SIZE] = water_color(blob_height(drops, count, px, py), 0.5f);

                /* 霧: 円形のぼかしにノイズでむらを付ける */
                const float u = (x + 0.5f) / TILE, v = (y + 0.5f) / TILE, salt = 20 + variant * 5;
                const float n = tile_noise(u, v, 4, salt) * 0.55f + tile_noise(u, v, 8, salt + 1) * 0.30f +
                                tile_noise(u, v, 16, salt + 2) * 0.15f;
                const float falloff = 1.0f - smooth(0.0f, 0.96f, sqrtf(px * px + py * py));
                c[2 * TILE * SPRITE_SIZE] = (color_t){falloff * smooth(0.15f, 0.75f, n), 1, 1, 1};
            }
        }
    }
}

/* ---- 泡 ---------------------------------------------------------------- */

static void draw_foam(void) {
    for (int y = 0; y < FOAM_SIZE; ++y) {
        for (int x = 0; x < FOAM_SIZE; ++x) {
            const float u = (float)x / FOAM_SIZE, v = (float)y / FOAM_SIZE;
            /* 細かさの違うノイズを重ね、高い所だけを残して、ちぎれた泡の形にする */
            const float bend = tile_noise(u, v, 8, 3) * 0.10f;
            const float n = tile_noise(u + bend, v, 8, 1) * 0.40f + tile_noise(u, v + bend, 16, 2) * 0.32f +
                            tile_noise(u + bend, v + bend, 32, 6) * 0.28f;
            const float grain = 0.35f + 0.65f * tile_noise(u, v, 64, 4); /* 細かい泡の粒 */
            canvas[y * FOAM_SIZE + x] = (color_t){smooth(0.42f, 0.74f, n) * grain, 1, 1, 1};
        }
    }
}

bool textures_init(textures_t *t) {
    draw_sky(false);
    t->sky = upload(SKY_SIZE, false);
    draw_sky(true);
    t->glint = upload(SKY_SIZE, false);
    draw_sprites();
    t->sprites = upload(SPRITE_SIZE, true);
    draw_foam();
    t->foam = upload(FOAM_SIZE, true);
    return t->sky && t->glint && t->sprites && t->foam;
}
