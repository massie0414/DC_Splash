/* 波紋と泡。高さの格子を波動方程式で動かす。Dreamcast には依存しない。 */
#ifndef WATER_H
#define WATER_H

#define WATER_SIZE 96                                /* 格子の数 (1 辺) */
#define WATER_CELL 0.125f                            /* 格子の間隔 [m] */
#define WATER_HALF (WATER_SIZE * WATER_CELL * 0.5f)  /* 原点から端まで [m] */

/* 描画用にまとめた、1 点分の水面の状態 */
typedef struct { float height, slope_x, slope_z, foam; } water_sample_t;

void water_reset(void);
void water_step(float dt);
/* 描画用の配列を作る。1 フレームに 1 回、描く前に呼ぶ */
void water_prepare(void);
/* 水面を上下に押す。中央を押した分だけ周囲が盛り上がる */
void water_push(float x, float z, float radius, float velocity);
void water_add_foam(float x, float z, float radius, float amount);
float water_height(float x, float z);
/* 格子の外では 0 を返す */
water_sample_t water_sample(float x, float z);

#endif
