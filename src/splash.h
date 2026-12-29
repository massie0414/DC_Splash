/* 球の落下と、水しぶきの粒子の動き。Dreamcast には依存しない。 */
#ifndef SPLASH_H
#define SPLASH_H

#include <stdbool.h>
#include "vec.h"

#define MAX_PARTICLES 1536
#define MAX_BALLS 4

typedef enum {
    PARTICLE_DROP,    /* 水の塊 */
    PARTICLE_CLUSTER, /* 細かい水滴の集まり (1 枚の板に何粒も描いた絵) */
    PARTICLE_MIST,    /* 細かい霧 */
} particle_type_t;

typedef struct {
    vec3_t position, velocity;
    float age, life, size, alpha;
    float rotation, spin;
    uint8_t type, variant;
    bool secondary;   /* 水滴が落ちて跳ねた粒 (これ以上は増やさない) */
} particle_t;

typedef struct {
    vec3_t position;
    float radius, velocity_y;
    int color;
    bool active, hit_water;
} ball_t;

extern particle_t particles[MAX_PARTICLES]; /* 先頭の particle_count 個が生きている */
extern int particle_count;
extern ball_t balls[MAX_BALLS];

void splash_reset(void);
/* 水面からの高さ height [m] で球を放す */
void splash_drop_ball(float x, float z, float height, float radius);
void splash_drop_random_ball(float height);
void splash_step(float dt);
/* 粒子のいまの大きさ (半径) と不透明度 */
void splash_look(const particle_t *p, float *size, float *alpha);

#endif
