#include <string.h>
#include "splash.h"
#include "water.h"

#define GRAVITY 9.8f
#define TWO_PI 6.2831853f
#define SURFACE 0.03f

/* しぶきの時間割 (衝突からの秒数) */
#define CROWN_DURATION 0.14f /* 王冠状に広がるしぶき */
#define JET_START 0.40f      /* 水面のくぼみが戻り、中央から水柱が上がる */
#define JET_DURATION 0.20f

#define CROWN_COUNT 1000.0f   /* 標準の衝突で出す粒の数 (間引く前) */
#define JET_COUNT 220.0f
#define MIST_COUNT 40.0f

/* 1 回の衝突で起こる一連のしぶき */
typedef struct {
    float x, z, radius, speed; /* ぶつかった場所と、球の半径・速さ */
    float age;
    float finger_phase;        /* 王冠の「指」の位置 */
    int fingers;
    float crown_carry, jet_carry, mist_carry; /* 1 ステップで出し切れない端数 */
    bool active;
} emitter_t;

particle_t particles[MAX_PARTICLES];
int particle_count;
ball_t balls[MAX_BALLS];
static emitter_t emitters[MAX_BALLS];
static uint32_t seed = 20261229;

static float rnd(float lo, float hi) {
    seed ^= seed << 13;
    seed ^= seed >> 17;
    seed ^= seed << 5;
    return lo + (hi - lo) * (seed >> 8) * (1.0f / 16777216.0f);
}

void splash_reset(void) {
    particle_count = 0;
    memset(balls, 0, sizeof(balls));
    memset(emitters, 0, sizeof(emitters));
}

void splash_drop_ball(float x, float z, float height, float radius) {
    for (int i = 0; i < MAX_BALLS; ++i) {
        if (!balls[i].active) {
            balls[i] = (ball_t){.position = {x, height, z}, .radius = radius, .color = (int)rnd(0, 3.99f), .active = true};
            return;
        }
    }
}

void splash_drop_random_ball(float height) {
    const float x = rnd(-1.5f, 1.5f), z = rnd(-1.0f, 1.5f);
    splash_drop_ball(x, z, height, rnd(0.26f, 0.40f));
}

static void spawn(particle_type_t type, vec3_t position, vec3_t velocity, float size, float life, float alpha,
                  bool secondary) {
    if (particle_count >= MAX_PARTICLES)
        return;
    particles[particle_count++] = (particle_t){
        .position = position, .velocity = velocity, .life = life, .size = size, .alpha = alpha,
        .rotation = rnd(0, TWO_PI), .spin = rnd(-0.8f, 0.8f), .type = type, .variant = (int)rnd(0, 3.99f),
        .secondary = secondary,
    };
}

/* ---- 1. ぶつかった場所と勢いを求める ------------------------------------ */

static void start_emitter(const ball_t *b, float speed) {
    for (int i = 0; i < MAX_BALLS; ++i) {
        if (!emitters[i].active) {
            emitters[i] = (emitter_t){
                .x = b->position.x, .z = b->position.z, .radius = b->radius, .speed = speed,
                .fingers = 11 + (int)rnd(0, 5.99f), .finger_phase = rnd(0, TWO_PI), .active = true,
            };
            return;
        }
    }
}

static void step_balls(float dt) {
    for (int i = 0; i < MAX_BALLS; ++i) {
        ball_t *b = &balls[i];
        if (!b->active)
            continue;
        b->velocity_y -= (b->hit_water ? GRAVITY * 0.25f : GRAVITY) * dt; /* 水中では浮力で軽くなる */
        if (b->hit_water)
            b->velocity_y /= 1.0f + 3.5f * dt; /* 水の抵抗 */
        b->position.y += b->velocity_y * dt;

        if (!b->hit_water && b->position.y < water_height(b->position.x, b->position.z) + b->radius * 0.3f) {
            b->hit_water = true;
            const float speed = -b->velocity_y;
            start_emitter(b, speed);
            water_push(b->position.x, b->position.z, b->radius * 1.5f, -speed * 0.60f);
            water_add_foam(b->position.x, b->position.z, b->radius * 1.6f, 0.9f);
        }
        if (b->position.y < -1.5f)
            b->active = false; /* 水面は不透明なので、沈んだ球はもう見えない */
    }
}

/* ---- 2. 勢いに応じて粒子を飛ばす ---------------------------------------- */

/* 毎秒 rate 個のペースで出すとき、このステップで出す数。端数は次へ持ち越す */
static int take(float *carry, float rate, float dt) {
    *carry += rate * dt;
    const int n = (int)*carry;
    *carry -= n;
    return n;
}

/* 王冠: 輪の上から外側と上へ飛ばす。輪は時間とともに広がり、勢いは弱まる */
static void emit_crown(emitter_t *e, float scale, float dt) {
    const float t = e->age / CROWN_DURATION, ring = e->radius * (1.0f + 0.55f * t), fade = 1.0f - 0.55f * t;
    const float size_scale = sqrtf(e->radius / 0.32f);
    for (int i = take(&e->crown_carry, CROWN_COUNT * scale / CROWN_DURATION, dt); i > 0; --i) {
        /* 向きごとに勢いと数を変えると、王冠のギザギザ (指) になる */
        const float angle = rnd(0, TWO_PI);
        const float wave = 0.5f + 0.5f * cosf(angle * e->fingers + e->finger_phase + 0.7f * sinf(angle * 3.0f));
        if (rnd(0, 1) > 0.25f + 0.75f * wave)
            continue;
        const float power = sqrtf(rnd(0.04f, 1.0f)), c = cosf(angle), s = sinf(angle), r = ring * rnd(0.94f, 1.06f);
        const float up = e->speed * 0.74f * (0.42f + 0.58f * wave * wave) * fade * power;
        const float out = e->speed * 0.22f * rnd(0.75f, 1.25f) * (0.5f + 0.5f * power);
        const bool cluster = rnd(0, 1) < 0.5f;
        const float small = rnd(0, 1), size = cluster ? rnd(0.10f, 0.19f) : 0.016f + 0.050f * small * small;
        spawn(cluster ? PARTICLE_CLUSTER : PARTICLE_DROP, v3(e->x + c * r, SURFACE, e->z + s * r),
              v3(c * out, up, s * out), size * size_scale, rnd(0.9f, 1.7f), cluster ? 0.80f : 0.95f, false);
    }
    for (int i = take(&e->mist_carry, MIST_COUNT * scale / CROWN_DURATION, dt); i > 0; --i) {
        const float angle = rnd(0, TWO_PI), c = cosf(angle), s = sinf(angle);
        const float up = e->speed * rnd(0.10f, 0.75f) * fade, out = e->speed * rnd(0.05f, 0.35f);
        spawn(PARTICLE_MIST, v3(e->x + c * ring, SURFACE + 0.05f, e->z + s * ring), v3(c * out, up, s * out),
              rnd(0.16f, 0.30f), rnd(0.8f, 2.0f), rnd(0.24f, 0.46f), false);
    }
}

/* 水柱: 中央からまっすぐ上へ。先に出た粒ほど速く細いので、先のとがった柱になる */
static void emit_jet(emitter_t *e, float scale, float dt) {
    const float t = (e->age - JET_START) / JET_DURATION, y = water_height(e->x, e->z) + SURFACE;
    for (int i = take(&e->jet_carry, JET_COUNT * scale / JET_DURATION, dt); i > 0; --i) {
        const float angle = rnd(0, TWO_PI), c = cosf(angle), s = sinf(angle);
        const float r = e->radius * (0.10f + 0.34f * t) * rnd(0, 1);
        const float up = e->speed * 0.68f * (1.0f - 0.80f * t) * rnd(0.72f, 1.0f), out = rnd(0, 0.12f + 0.30f * t);
        const bool cluster = rnd(0, 1) < 0.35f;
        spawn(cluster ? PARTICLE_CLUSTER : PARTICLE_DROP, v3(e->x + c * r, y, e->z + s * r), v3(c * out, up, s * out),
              cluster ? rnd(0.08f, 0.13f) : rnd(0.020f, 0.060f), rnd(1.0f, 1.7f), 0.90f, false);
    }
}

static void step_emitters(float dt) {
    for (int i = 0; i < MAX_BALLS; ++i) {
        emitter_t *e = &emitters[i];
        if (!e->active)
            continue;
        const float size = e->radius / 0.32f, scale = size * size * clampf(e->speed / 9.0f, 0.2f, 1.6f);
        if (e->age < CROWN_DURATION)
            emit_crown(e, scale, dt);
        else if (e->age > JET_START && e->age < JET_START + JET_DURATION)
            emit_jet(e, scale, dt);
        e->age += dt;
        e->active = e->age < JET_START + JET_DURATION;
    }
}

/* ---- 3. 重力で落とす ---------------------------------------------------- */

static void step_particles(float dt) {
    const float drop_drag = 1.0f / (1.0f + 0.25f * dt), mist_drag = 1.0f / (1.0f + 2.8f * dt);
    for (int i = 0; i < particle_count;) {
        particle_t *p = &particles[i];
        /* 霧は軽いので、空気抵抗を強く、重力を弱くして漂わせる */
        const bool mist = p->type == PARTICLE_MIST;
        p->velocity.y -= (mist ? GRAVITY * 0.22f : GRAVITY) * dt;
        p->velocity = v_mul(p->velocity, mist ? mist_drag : drop_drag);
        p->position = v_mad(p->position, p->velocity, dt);
        p->rotation += p->spin * dt;
        p->age += dt;

        bool dead = p->age >= p->life;
        if (!mist && !dead && p->velocity.y < 0.0f && p->position.y < 0.5f &&
            p->position.y < water_height(p->position.x, p->position.z)) {
            /* 水面に戻った水滴は、小さな波紋と泡を残して消える */
            const float mass = p->type == PARTICLE_CLUSTER ? p->size * 0.30f : p->size;
            const float x = p->position.x, z = p->position.z, fall = p->velocity.y;
            dead = true;
            water_push(x, z, 0.15f, fall * mass * 0.8f);
            water_add_foam(x, z, 0.16f, mass * 2.4f);
            if (!p->secondary && mass > 0.03f && rnd(0, 1) < 0.5f)
                spawn(PARTICLE_DROP, v3(x, p->position.y + 0.02f, z),
                      v3(rnd(-0.6f, 0.6f), -fall * rnd(0.15f, 0.35f), rnd(-0.6f, 0.6f)), rnd(0.014f, 0.028f), 0.6f, 0.9f,
                      true);
        }
        if (dead)
            particles[i] = particles[--particle_count]; /* 末尾と入れ替えて詰める */
        else
            ++i;
    }
}

void splash_step(float dt) {
    step_balls(dt);
    step_emitters(dt);
    step_particles(dt);
}

void splash_look(const particle_t *p, float *size, float *alpha) {
    const float t = p->age / p->life;
    if (p->type == PARTICLE_MIST) { /* 霧は、広がりながら薄くなる */
        *size = p->size * (1.0f + 2.2f * sqrtf(t));
        *alpha = p->alpha * fminf(t * 12.0f, 1.0f) * (1.0f - t) * (1.0f - t);
    } else {                        /* 水は、少しずつ小さく薄くなる */
        *size = p->size * (1.0f - 0.55f * t);
        *alpha = p->alpha * (1.0f - t * t);
    }
}
