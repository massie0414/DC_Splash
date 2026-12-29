/* 起動時に計算で作るテクスチャ */
#ifndef TEXTURE_H
#define TEXTURE_H

#include <dc/pvr.h>
#include <stdbool.h>
#include "vec.h"

#define SKY_SIZE 256
#define SPRITE_SIZE 256   /* 4 x 4 枚の絵を並べる */
#define FOAM_SIZE 128

typedef struct {
    pvr_ptr_t sky;     /* 向きごとの空の色 */
    pvr_ptr_t glint;   /* 向きごとの太陽の輝き (水面に加算する) */
    pvr_ptr_t sprites; /* しぶきの絵。上から水の塊、水滴の集まり、霧 */
    pvr_ptr_t foam;    /* 泡の模様 (繰り返し) */
} textures_t;

/* 太陽へ向かう向き (長さ 1) と、その水平方向の長さ */
#define SUN_X 0.20779f
#define SUN_Y 0.25501f
#define SUN_Z 0.94449f
#define SUN_FLAT 0.96707f
static const vec3_t sun_direction = {SUN_X, SUN_Y, SUN_Z};

bool textures_init(textures_t *textures);
/* 空の向き (長さ 1) を sky と glint のテクスチャの位置に変える。
 * u は太陽の方角から左右へのずれ、v は高さ。太陽と反対側の空は、左右の端の色で代用する */
static inline void sky_uv(vec3_t d, float *u, float *v) {
    float side = d.x * (SUN_Z / SUN_FLAT) - d.z * (SUN_X / SUN_FLAT);
    if (d.x * SUN_X + d.z * SUN_Z < 0.0f)
        side = side < 0.0f ? -1.0f : 1.0f;
    *u = 0.5f + 0.49f * side;
    *v = 0.01f + 0.98f * d.y;
}

#endif
