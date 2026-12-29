/* Dreamcast / PowerVR2 水しぶきのサンプル。
 *
 * 球を水面に落とし、ぶつかった場所と勢いから粒子を飛ばして、しぶき・霧・波紋・泡を描く。
 * 解説: https://massie0414.com/index.php/game_production/graphic/20461/
 *
 * 座標系: +X が右、+Y が上、+Z が奥 (太陽のある方角)。単位はメートル。水面は y = 0。 */
#include <kos.h>
#include <dc/fs_dcload.h>
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hud.h"
#include "splash.h"
#include "texture.h"
#include "vec.h"
#include "water.h"

KOS_INIT_FLAGS(INIT_DEFAULT);

#define SCREEN_W 640
#define SCREEN_H 480
#define CENTER_X 320.0f
#define CENTER_Y 240.0f
#define FOCAL 625.0f       /* 縦の画角 約 42 度 */
#define TARGET_Y 0.95f     /* カメラが見る点の高さ */
#define STEP (1.0f / 60.0f)
#define AUTO_INTERVAL 2.8f /* 自動で球を落とす間隔 [秒] */

/* ON/OFF できる要素 */
enum { ITEM_DROPS, ITEM_MIST, ITEM_WATER, ITEM_BACKLIGHT, ITEM_AUTO, ITEM_COUNT };
static const char *const item_names[ITEM_COUNT] = {"DROPS", "MIST", "RIPPLE+FOAM", "BACKLIGHT", "AUTO DROP"};

typedef struct {
    bool on[ITEM_COUNT];
    int selected;
    bool slow, show_hud;
    float yaw, pitch, distance; /* カメラ */
    float drop_height;
    float accumulator, auto_timer, time;
    float hud_wait, cpu_ms; /* 1 フレームの CPU の処理時間 */
    int frames;
    uint32_t buttons;
} state_t;

typedef struct {
    vec3_t eye, right, up, forward;
    float horizon; /* 地平線の画面上の高さ */
} camera_t;

static textures_t textures;
static pvr_poly_hdr_t sky_header, water_header, ball_header, foam_header, glint_header, particle_header;
static camera_t camera;

/* ---- 準備 ------------------------------------------------------------- */

static void compile_header(pvr_poly_hdr_t *header, pvr_list_t list, pvr_ptr_t texture, int size, uint32_t format,
                           pvr_uv_clamp_t clamp) {
    pvr_poly_cxt_t context;
    if (texture) {
        pvr_poly_cxt_txr(&context, list, format | PVR_TXRFMT_TWIDDLED, size, size, texture, PVR_FILTER_BILINEAR);
        context.txr.mipmap = PVR_MIPMAP_ENABLE;
        context.txr.env = PVR_TXRENV_MODULATEALPHA;
        context.txr.uv_clamp = clamp;
    } else {
        pvr_poly_cxt_col(&context, list);
    }
    context.gen.culling = PVR_CULLING_NONE;
    context.gen.specular = PVR_SPECULAR_ENABLE; /* テクスチャの色に oargb を足す */
    if (list == PVR_LIST_TR_POLY)
        context.depth.write = PVR_DEPTHWRITE_DISABLE; /* 奥から順に重ねるので、奥行きは書かない */
    pvr_poly_compile(header, &context);
}

static void init_headers(void) {
    const uint32_t rgb = PVR_TXRFMT_RGB565, argb = PVR_TXRFMT_ARGB4444;
    compile_header(&sky_header, PVR_LIST_OP_POLY, textures.sky, SKY_SIZE, rgb, PVR_UVCLAMP_UV);
    compile_header(&water_header, PVR_LIST_OP_POLY, textures.sky, SKY_SIZE, rgb, PVR_UVCLAMP_UV);
    compile_header(&ball_header, PVR_LIST_OP_POLY, NULL, 0, 0, PVR_UVCLAMP_NONE);
    compile_header(&foam_header, PVR_LIST_TR_POLY, textures.foam, FOAM_SIZE, argb, PVR_UVCLAMP_NONE);
    compile_header(&particle_header, PVR_LIST_TR_POLY, textures.sprites, SPRITE_SIZE, argb, PVR_UVCLAMP_UV);

    pvr_poly_cxt_t context; /* 太陽の輝きだけは、加算で重ねる */
    pvr_poly_cxt_txr(&context, PVR_LIST_TR_POLY, rgb | PVR_TXRFMT_TWIDDLED, SKY_SIZE, SKY_SIZE, textures.glint,
                     PVR_FILTER_BILINEAR);
    context.txr.mipmap = PVR_MIPMAP_ENABLE;
    context.txr.uv_clamp = PVR_UVCLAMP_UV;
    context.gen.culling = PVR_CULLING_NONE;
    context.depth.write = PVR_DEPTHWRITE_DISABLE;
    context.blend.src = PVR_BLEND_ONE;
    context.blend.dst = PVR_BLEND_ONE;
    pvr_poly_compile(&glint_header, &context);
}

/* ---- 入力と更新 --------------------------------------------------------- */

static bool handle_input(state_t *s, float dt) {
    maple_device_t *device = maple_enum_type(0, MAPLE_FUNC_CONTROLLER);
    const cont_state_t *pad = device ? (const cont_state_t *)maple_dev_status(device) : NULL;
    if (!pad)
        return true;
    const uint32_t pressed = pad->buttons & ~s->buttons;
    s->buttons = pad->buttons;

    if (pressed & CONT_START)
        return false;
    if (pressed & CONT_A) {
        splash_drop_random_ball(s->drop_height);
        s->auto_timer = 0.0f;
    }
    if (pressed & CONT_B)
        s->slow = !s->slow;
    if (pressed & CONT_X)
        s->on[s->selected] = !s->on[s->selected];
    if (pressed & CONT_Y)
        s->show_hud = !s->show_hud;
    if (pressed & CONT_DPAD_RIGHT)
        s->selected = (s->selected + 1) % ITEM_COUNT;
    if (pressed & CONT_DPAD_LEFT)
        s->selected = (s->selected + ITEM_COUNT - 1) % ITEM_COUNT;
    if (pad->buttons & CONT_DPAD_UP)
        s->drop_height += dt * 3.0f;
    if (pad->buttons & CONT_DPAD_DOWN)
        s->drop_height -= dt * 3.0f;
    s->drop_height = clampf(s->drop_height, 1.0f, 8.0f);

    if (abs(pad->joyx) > 16)
        s->yaw += pad->joyx / 128.0f * dt;
    if (abs(pad->joyy) > 16)
        s->pitch -= pad->joyy / 128.0f * dt * 0.6f;
    s->yaw = clampf(s->yaw, -1.2f, 1.2f); /* 空の絵は太陽の側だけなので、真後ろへは回さない */
    s->pitch = clampf(s->pitch, 0.06f, 0.75f);
    s->distance = clampf(s->distance + (pad->ltrig - pad->rtrig) / 255.0f * dt * 4.0f, 5.0f, 12.0f);
    return true;
}

static void update(state_t *s, float dt) {
    /* 描画の速さによらず同じ動きになるよう、決まった時間ずつ進める */
    s->accumulator += dt * (s->slow ? 0.2f : 1.0f);
    for (int i = 0; s->accumulator >= STEP; ++i) {
        if (i == 2) { /* 追い付けないときは、遅らせて先へ進む */
            s->accumulator = 0.0f;
            break;
        }
        s->accumulator -= STEP;
        s->time += STEP;
        s->auto_timer += STEP;
        if (s->on[ITEM_AUTO] && s->auto_timer >= AUTO_INTERVAL) {
            s->auto_timer = 0.0f;
            splash_drop_random_ball(s->drop_height);
        }
        splash_step(STEP);
        water_step(STEP);
    }
    if (s->on[ITEM_WATER])
        water_prepare();
}

/* ---- カメラ ------------------------------------------------------------ */

/* 世界の座標を、画面の座標 x 奥行き (w = 奥行き) に変える行列を SH-4 に読み込む */
static void setup_camera(const state_t *s) {
    const float sy = sinf(s->yaw), cy = cosf(s->yaw), sp = sinf(s->pitch), cp = cosf(s->pitch);
    camera_t *c = &camera;
    c->forward = v3(sy * cp, -sp, cy * cp);
    c->right = v3(cy, 0, -sy);
    c->up = v3(sy * sp, cp, cy * sp);
    c->eye = v_mad(v3(0, TARGET_Y, 0), c->forward, -s->distance);
    c->horizon = CENTER_Y - FOCAL * sp / cp;

    const vec3_t f = c->forward, r = c->right, u = c->up;
    const vec3_t row_x = v_mad(v_mul(f, CENTER_X), r, FOCAL), row_y = v_mad(v_mul(f, CENTER_Y), u, -FOCAL);
    const matrix_t m = {
        {row_x.x, row_y.x, 0, f.x},
        {row_x.y, row_y.y, 0, f.y},
        {row_x.z, row_y.z, 0, f.z},
        {-v_dot(row_x, c->eye), -v_dot(row_y, c->eye), 0, -v_dot(f, c->eye)},
    };
    mat_load(&m);
}

/* ---- 描画の道具 --------------------------------------------------------- */

static inline void send_vertex(float x, float y, float z, float u, float v, uint32_t argb, uint32_t oargb, bool last) {
    pvr_vertex_t *out = pvr_dr_target();
    out->flags = last ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX;
    out->x = x;
    out->y = y;
    out->z = z;
    out->u = u;
    out->v = v;
    out->argb = argb;
    out->oargb = oargb;
    pvr_dr_commit(out);
}

static inline uint32_t gray(float x) {
    const uint32_t i = x >= 1.0f ? 255 : (uint32_t)(x * 255.0f);
    return 0xff000000 | i << 16 | i << 8 | i;
}

/* 斜めから見るほど、水はよく反射する (フレネル) */
static inline float fresnel(float cosine) {
    const float k = 1.0f - clampf(cosine, 0, 1), k2 = k * k;
    return 0.02f + 0.98f * k2 * k2 * k;
}

/* ---- 空 ---------------------------------------------------------------- */

static void draw_sky(void) {
    enum { COLS = 16, ROWS = 8 };
    const float bottom = clampf(camera.horizon + 3.0f, 0, SCREEN_H);
    if (bottom <= 0.0f)
        return;
    pvr_prim(&sky_header, sizeof(sky_header));
    for (int row = 0; row < ROWS; ++row) {
        for (int i = 0; i < (COLS + 1) * 2; ++i) {
            const float x = (i >> 1) * (float)SCREEN_W / COLS, y = (row + (i & 1)) * bottom / ROWS;
            vec3_t d = v_mad(camera.forward, camera.right, (x - CENTER_X) / FOCAL);
            d = v_norm(v_mad(d, camera.up, (CENTER_Y - y) / FOCAL));
            d.y = fmaxf(d.y, 0.0f);
            float u, v;
            sky_uv(d, &u, &v);
            send_vertex(x, y, 0.0001f, u, v, 0xffffffff, 0, i == COLS * 2 + 1);
        }
    }
}

/* ---- 水面 --------------------------------------------------------------- */

/* 画面を等間隔に区切った格子を水面に投影する。近くも遠くも、画面上でほぼ同じ細かさになる */
#define WATER_COLS 64
#define WATER_ROWS 48
#define RIPPLE_SIZE 64

typedef struct {
    float x, y, z;          /* 画面の座標と 1/奥行き */
    float u, v;             /* 映り込む空の位置 */
    float foam_u, foam_v;
    float foam;             /* 泡の濃さ */
    uint32_t argb, oargb;   /* 反射の強さと、水そのものの色 */
    uint32_t glint;         /* 太陽の輝きの強さ。0 = 描かない */
} water_vertex_t;

static water_vertex_t grid[WATER_ROWS + 1][WATER_COLS + 1];
static struct { float x, z; } ripples[RIPPLE_SIZE][RIPPLE_SIZE]; /* さざ波の傾き (繰り返し) */

static void init_ripples(void) {
    static float h[RIPPLE_SIZE][RIPPLE_SIZE];
    const float k = 6.2831853f / RIPPLE_SIZE;
    uint32_t seed = 7;
    /* 向きと細かさの違う波を重ねる。波の数が整数なら、端がつながる */
    for (int wave = 0; wave < 22; ++wave) {
        int r[3];
        for (int i = 0; i < 3; ++i) {
            seed = seed * 1103515245u + 12345u;
            r[i] = seed >> 16 & 0x7fff;
        }
        const int nx = r[0] % 13 - 6, nz = r[1] % 9 + 1;
        const float phase = r[2] * 0.001f, amplitude = 1.0f / (nx * nx + nz * nz + 3.0f);
        for (int z = 0; z < RIPPLE_SIZE; ++z)
            for (int x = 0; x < RIPPLE_SIZE; ++x)
                h[z][x] += sinf((nx * x + nz * z) * k + phase) * amplitude;
    }
    const int mask = RIPPLE_SIZE - 1;
    for (int z = 0; z < RIPPLE_SIZE; ++z) {
        for (int x = 0; x < RIPPLE_SIZE; ++x) {
            ripples[z][x].x = (h[z][(x + 1) & mask] - h[z][(x - 1) & mask]) * 0.5f;
            ripples[z][x].z = (h[(z + 1) & mask][x] - h[(z - 1) & mask][x]) * 0.5f;
        }
    }
}

static inline void add_ripple(float x, float z, float strength, float *slope_x, float *slope_z) {
    x += 65536.0f; /* 正の数にして、切り捨ての向きをそろえる */
    z += 65536.0f;
    const int ix = (int)x, iz = (int)z, mask = RIPPLE_SIZE - 1;
    const float u = x - ix, v = z - iz;
    const float w11 = u * v, w01 = u - w11, w10 = v - w11, w00 = 1.0f - u - w10;
    const int x0 = ix & mask, x1 = (ix + 1) & mask, z0 = iz & mask, z1 = (iz + 1) & mask;
    *slope_x += strength * (ripples[z0][x0].x * w00 + ripples[z0][x1].x * w01 + ripples[z1][x0].x * w10 + ripples[z1][x1].x * w11);
    *slope_z += strength * (ripples[z0][x0].z * w00 + ripples[z0][x1].z * w01 + ripples[z1][x0].z * w10 + ripples[z1][x1].z * w11);
}

static void build_water(const state_t *s) {
    const camera_t *c = &camera;
    const float top = fmaxf(c->horizon + 0.7f, -8.0f), span = SCREEN_H + 30.0f - top, t = s->time;
    const bool effect = s->on[ITEM_WATER];
    const float light = s->on[ITEM_BACKLIGHT] ? 1.0f : 0.0f;

    for (int row = 0; row <= WATER_ROWS; ++row) {
        const float r = (float)row / WATER_ROWS, y = top + span * r * (0.45f + 0.55f * r); /* 遠くほど細かく */
        const vec3_t ray = v_mad(c->forward, c->up, (CENTER_Y - y) / FOCAL);
        const float depth = c->eye.y / -ray.y; /* カメラは傾かないので、同じ行なら奥行きも同じ */
        const vec3_t center = v_mad(c->eye, ray, depth);
        const float left = -(CENTER_X + 12.0f) / FOCAL * depth, step = (SCREEN_W + 24.0f) / WATER_COLS / FOCAL * depth;
        /* 格子より細かい波はちらつくので、遠くほど弱める */
        const float coarse = 0.85f / (1.0f + depth * depth * 0.0016f), fine = 0.75f / (1.0f + depth * depth * 0.012f);
        const bool show_fine = fine > 0.03f;
        /* 地平線では水の色を消し、映り込んだ空となめらかにつなげる */
        const float body = 1.0f / (1.0f + depth * depth * 0.0012f), glint = 1.7f * (0.35f + 0.65f * body);
        const uint32_t still = pack_argb(0, 0.012f * body, 0.070f * body, 0.100f * body);

        for (int col = 0; col <= WATER_COLS; ++col) {
            water_vertex_t *out = &grid[row][col];
            vec3_t p = v_mad(center, c->right, left + step * col);
            water_sample_t w = {0, 0, 0, 0};
            if (effect)
                w = water_sample(p.x, p.z);
            p.y = w.height;
            float slope_x = w.slope_x, slope_z = w.slope_z;
            add_ripple(p.x * 7.0f + t * 2.6f, p.z * 7.0f + t * 1.7f, coarse, &slope_x, &slope_z);
            if (show_fine)
                add_ripple(p.x * 19.0f - t * 6.0f, p.z * 19.0f + t * 7.5f, fine, &slope_x, &slope_z);

            /* 視線を水面で反射させ、その向きの空の色を映す */
            const vec3_t n = v_norm(v3(-slope_x, 1.0f, -slope_z)), view = v_norm(v_sub(c->eye, p));
            const float cosine = v_dot(n, view);
            vec3_t reflected = v_sub(v_mul(n, 2.0f * cosine), view);
            reflected.y = fabsf(reflected.y);
            sky_uv(reflected, &out->u, &out->v);
            const float f = sqrtf(fresnel(cosine)); /* 色はガンマが掛かっているので、反射率にも掛ける */
            out->argb = gray(f);
            const float sun = v_dot(reflected, sun_direction);
            out->glint = sun > 0.90f ? gray(f * glint) : 0;

            /* 盛り上がった水は、向こうからの光を通して明るく見える */
            out->oargb = still;
            if (w.height > 0.005f) {
                const float toward = fmaxf(-v_dot(view, sun_direction), 0.0f);
                const float through = fminf(w.height * 2.4f, 1.0f) * (0.25f + 0.75f * light * toward);
                out->oargb = pack_argb(0, 0.012f + 0.22f * through, 0.070f + 0.42f * through, 0.100f + 0.36f * through);
            }
            out->foam = clampf(w.foam * 1.25f - 0.02f, 0, 1);
            out->foam_u = p.x * 0.42f;
            out->foam_v = p.z * 0.42f;

            float px = p.x, py = p.y, pz = p.z;
            mat_trans_single(px, py, pz);
            out->x = px;
            out->y = py;
            out->z = pz;
        }
    }
}

static void draw_water(void) {
    pvr_prim(&water_header, sizeof(water_header));
    for (int row = 0; row < WATER_ROWS; ++row) {
        for (int col = 0; col <= WATER_COLS; ++col) {
            const water_vertex_t *a = &grid[row][col], *b = &grid[row + 1][col];
            send_vertex(a->x, a->y, a->z, a->u, a->v, a->argb, a->oargb, false);
            send_vertex(b->x, b->y, b->z, b->u, b->v, b->argb, b->oargb, col == WATER_COLS);
        }
    }
}

/* 泡と太陽の輝きは、水面と同じ格子のうち必要な所だけを重ねて描く */
static void draw_water_overlay(bool foam, uint32_t foam_color) {
    pvr_prim(foam ? &foam_header : &glint_header, sizeof(pvr_poly_hdr_t));
    for (int row = 0; row < WATER_ROWS; ++row) {
        const water_vertex_t *a = grid[row], *b = grid[row + 1];
        bool open = false;
        for (int col = 0; col <= WATER_COLS; ++col, ++a, ++b) {
            const bool here = foam ? a->foam > 0.02f || b->foam > 0.02f : a->glint || b->glint;
            const bool next = col < WATER_COLS && (foam ? a[1].foam > 0.02f || b[1].foam > 0.02f : a[1].glint || b[1].glint);
            if (!open && !(next || (here && col < WATER_COLS)))
                continue;
            const bool last = !(here || next) || col == WATER_COLS; /* 必要な所の隣で帯を閉じる */
            for (int i = 0; i < 2; ++i) {
                const water_vertex_t *p = i ? b : a;
                const bool end = i && open && last;
                if (foam)
                    send_vertex(p->x, p->y, p->z * 1.0004f, p->foam_u, p->foam_v,
                                foam_color | (uint32_t)(p->foam * 255.0f) << 24, 0, end);
                else
                    send_vertex(p->x, p->y, p->z * 1.0002f, p->u, p->v, p->glint ? p->glint : 0xff000000, 0, end);
            }
            open = !(open && last);
        }
    }
}

/* ---- 球 ---------------------------------------------------------------- */

static void draw_balls(void) {
    static const vec3_t colors[4] = {{0.95f, 0.34f, 0.22f}, {1.00f, 0.72f, 0.22f}, {0.95f, 0.93f, 0.88f}, {0.28f, 0.55f, 0.92f}};
    enum { SLICES = 16, STACKS = 10 };
    for (int i = 0; i < MAX_BALLS; ++i) {
        const ball_t *b = &balls[i];
        if (!b->active || b->position.y > 8.5f)
            continue;
        pvr_prim(&ball_header, sizeof(ball_header));
        for (int stack = 0; stack < STACKS; ++stack) {
            for (int k = 0; k < (SLICES + 1) * 2; ++k) {
                const float a = (stack + (k & 1)) * 3.1415927f / STACKS, o = (k >> 1) * 6.2831853f / SLICES;
                const vec3_t n = v3(sinf(a) * cosf(o), cosf(a), sinf(a) * sinf(o));
                vec3_t p = v_mad(b->position, n, b->radius);
                const vec3_t view = v_norm(v_sub(camera.eye, p));
                const float rim = 1.0f - clampf(v_dot(n, view), 0, 1);
                const float light = 0.42f + 0.16f * n.y + 0.75f * clampf(v_dot(n, sun_direction), 0, 1);
                const vec3_t c = v_mul(colors[b->color], light);
                mat_trans_single(p.x, p.y, p.z);
                send_vertex(p.x, p.y, p.z, 0, 0, pack_argb(1, c.x + rim * rim * 0.25f, c.y + rim * rim * 0.18f, c.z + rim * rim * 0.12f),
                            0, k == SLICES * 2 + 1);
            }
        }
    }
}

/* ---- 粒子 --------------------------------------------------------------- */

#define BUCKETS 512
#define DEPTH_MIN 1.0f
#define DEPTH_MAX 22.0f

/* 奥行きごとの箱に振り分ける。半透明は、奥の箱から順に描けば正しく重なる */
static int16_t bucket_head[BUCKETS], bucket_next[MAX_PARTICLES];

static void sort_particles(const state_t *s) {
    memset(bucket_head, -1, sizeof(bucket_head));
    for (int i = 0; i < particle_count; ++i) {
        const particle_t *p = &particles[i];
        if (!s->on[p->type == PARTICLE_MIST ? ITEM_MIST : ITEM_DROPS])
            continue;
        const float depth = v_dot(v_sub(p->position, camera.eye), camera.forward);
        if (depth < DEPTH_MIN)
            continue;
        const int bucket = fminf((depth - DEPTH_MIN) * (BUCKETS / (DEPTH_MAX - DEPTH_MIN)), BUCKETS - 1);
        bucket_next[i] = bucket_head[bucket];
        bucket_head[bucket] = i;
    }
}

static void draw_particle(const particle_t *p, bool backlight) {
    float size, alpha;
    splash_look(p, &size, &alpha);
    if (p->type == PARTICLE_MIST) /* 水面と交わる所に板の切れ目が見えないよう、低い霧を薄くする */
        alpha *= clampf(p->position.y / (size * 0.9f), 0, 1);
    if (alpha < 0.01f)
        return;

    /* 逆光: 太陽のほうを見ているほど、水を通り抜けた光が目に届く */
    const float toward = clampf(v_dot(v_norm(v_sub(p->position, camera.eye)), sun_direction), 0, 1);
    const float t4 = toward * toward * toward * toward;
    const float light = backlight ? 0.55f + 0.45f * t4 : 0.0f;
    const float shade = 0.70f + 0.11f * p->variant; /* 粒ごとに明るさを変え、密集しても白く潰れないようにする */
    const uint32_t argb = p->type == PARTICLE_MIST
        ? pack_argb(alpha, 0.46f + 0.54f * light, 0.52f + 0.38f * light, 0.60f + 0.18f * light)
        : pack_argb(alpha, (0.40f + 0.75f * light) * shade, (0.50f + 0.56f * light) * shade, (0.56f + 0.38f * light) * shade);

    float x = p->position.x, y = p->position.y, z = p->position.z;
    mat_trans_single(x, y, z);
    const float radius = size * FOCAL * z;
    if (x < -radius * 3 || x > SCREEN_W + radius * 3 || y < -radius * 3 || y > SCREEN_H + radius * 3)
        return;

    /* カメラに向けた板 (ビルボード)。水の塊は、画面上の速度の向きへ引き伸ばす */
    float ax = sinf(p->rotation), ay = cosf(p->rotation), stretch = 1.0f;
    if (p->type == PARTICLE_DROP) {
        const float vx = v_dot(p->velocity, camera.right), vy = -v_dot(p->velocity, camera.up);
        const float speed = sqrtf(vx * vx + vy * vy + 1e-6f), k = clampf(speed * 0.7f, 0, 1);
        ax = lerpf(ax, vx / speed, k);
        ay = lerpf(ay, vy / speed, k);
        const float inv = 1.0f / sqrtf(ax * ax + ay * ay + 1e-6f);
        ax *= inv;
        ay *= inv;
        stretch = 1.0f + fminf(speed * 0.30f, 2.0f);
    }
    const float ux = ax * radius * stretch, uy = ay * radius * stretch, rx = -ay * radius, ry = ax * radius;
    const float u0 = p->variant * 0.25f + 0.004f, v0 = p->type * 0.25f + 0.004f, u1 = u0 + 0.242f, v1 = v0 + 0.242f;
    send_vertex(x - rx + ux, y - ry + uy, z, u0, v0, argb, 0, false);
    send_vertex(x + rx + ux, y + ry + uy, z, u1, v0, argb, 0, false);
    send_vertex(x - rx - ux, y - ry - uy, z, u0, v1, argb, 0, false);
    send_vertex(x + rx - ux, y + ry - uy, z, u1, v1, argb, 0, true);
}

static void draw_particles(const state_t *s) {
    pvr_prim(&particle_header, sizeof(particle_header));
    for (int bucket = BUCKETS - 1; bucket >= 0; --bucket)
        for (int i = bucket_head[bucket]; i >= 0; i = bucket_next[i])
            draw_particle(&particles[i], s->on[ITEM_BACKLIGHT]);
}

/* ---- 文字 ------------------------------------------------------------- */

enum { ROW_STATUS, ROW_HELP1, ROW_HELP2, ROW_ITEM };

static void update_hud(state_t *s, float dt) {
    s->hud_wait -= dt;
    ++s->frames;
    if (s->hud_wait <= 0.0f) { /* 数字は読みやすいよう、1 秒に 2 回だけ変える */
        const float elapsed = 0.5f - s->hud_wait;
        const int fps = (int)(s->frames / elapsed + 0.5f);
        s->hud_wait = 0.5f;
        s->frames = 0;
        hud_set(ROW_STATUS, "PARTICLES %4d  HEIGHT %.1fm  %-6s  %2d FPS  CPU %4.1fms", particle_count, (double)s->drop_height,
                s->slow ? "SLOW" : "NORMAL", fps, (double)s->cpu_ms);
    }
    hud_set(ROW_HELP1, "A:DROP  B:SLOW  PAD L/R:SELECT  X:ON/OFF  PAD U/D:HEIGHT");
    hud_set(ROW_HELP2, "STICK:CAMERA  L/R:ZOOM  Y:HIDE TEXT  START:EXIT");
    for (int i = 0; i < ITEM_COUNT; ++i)
        hud_set(ROW_ITEM + i, "%c %-11s %s", i == s->selected ? '>' : ' ', item_names[i], s->on[i] ? "ON" : "OFF");
}

static void draw_hud(const state_t *s) {
    if (!s->show_hud)
        return;
    hud_rects_begin();
    hud_rect(24, 24, 152, 16 * ITEM_COUNT + 12, 0, 0x90101420);
    hud_rect(24, 396, 592, 60, 0, 0x90101420);
    hud_text_begin();
    for (int i = 0; i < ITEM_COUNT; ++i)
        hud_text(ROW_ITEM + i, 32, 30 + i * 16, i == s->selected ? 0xffffd860 : s->on[i] ? 0xffffffff : 0xff8890a0);
    hud_text(ROW_STATUS, 40, 402, 0xffffffff);
    hud_text(ROW_HELP1, 40, 418, 0xffc8d0dc);
    hud_text(ROW_HELP2, 40, 434, 0xffc8d0dc);
}

/* ---- メインループ ------------------------------------------------------ */

static void draw(const state_t *s) {
    pvr_scene_begin();
    pvr_list_begin(PVR_LIST_OP_POLY);
    draw_sky();
    draw_water();
    draw_balls();
    pvr_list_finish();

    /* 半透明は送った順に重なる (autosort_disabled)。水面の上に、奥の粒子から順に描く */
    pvr_list_begin(PVR_LIST_TR_POLY);
    draw_water_overlay(false, 0);
    if (s->on[ITEM_WATER])
        draw_water_overlay(true, s->on[ITEM_BACKLIGHT] ? 0xe8dccc : 0xb4c0cc);
    draw_particles(s);
    draw_hud(s);
    pvr_list_finish();
    pvr_scene_finish();
}

int main(void) {
    static const pvr_init_params_t pvr_params = {
        /* 不透明、(修飾)、半透明、(修飾)、パンチスルー */
        .opb_sizes = {PVR_BINSIZE_32, PVR_BINSIZE_0, PVR_BINSIZE_32, PVR_BINSIZE_0, PVR_BINSIZE_0},
        .vertex_buf_size = 1024 * 1024,
        .autosort_disabled = true, /* 画素ごとの自動の並べ替えを使わず、CPU で並べた順に描く */
        .opb_overflow_count = 4,
    };
    static state_t state = {
        .on = {true, true, true, true, true}, .show_hud = true,
        .pitch = 0.17f, .distance = 7.5f, .drop_height = 4.0f, .auto_timer = AUTO_INTERVAL - 0.5f,
    };

    vid_set_mode(DM_640x480, PM_RGB565);
    if (pvr_init(&pvr_params) < 0 || !textures_init(&textures) || !hud_init()) {
        printf("initialization failed (free video memory: %lu bytes)\n", (unsigned long)pvr_mem_available());
        return 1;
    }
    init_headers();
    init_ripples();
    water_reset();
    splash_reset();
    printf("free video memory: %lu bytes\n", (unsigned long)pvr_mem_available());

    uint64_t last = timer_us_gettime64();
    for (;;) {
        const uint64_t now = timer_us_gettime64();
        const float dt = clampf((now - last) * 1e-6f, 0.001f, 0.1f);
        last = now;
        if (!handle_input(&state, dt))
            break;
        update(&state, dt);
        setup_camera(&state);
        build_water(&state);
        sort_particles(&state);
        const uint64_t wait_start = timer_us_gettime64();
        pvr_wait_ready();
        const uint64_t wait_end = timer_us_gettime64();
        update_hud(&state, dt);
        draw(&state);
        const uint64_t busy = timer_us_gettime64() - now - (wait_end - wait_start);
        state.cpu_ms += (busy * 0.001f - state.cpu_ms) * 0.1f;
    }
    pvr_shutdown();
    /* PC から転送したときは転送ツールへ、CD から起動したときは BIOS のメニューへ戻る */
    if (dcload_type == DCLOAD_TYPE_NONE)
        arch_set_exit_path(ARCH_EXIT_MENU);
    return 0;
}
