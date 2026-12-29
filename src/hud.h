/* 画面に重ねる文字と四角形。半透明リストの中で使う。 */
#ifndef HUD_H
#define HUD_H

#include <stdbool.h>
#include <stdint.h>

#define HUD_ROWS 16

bool hud_init(void);
/* 文字の行を用意する。pvr_scene_begin より前に呼ぶ (内容が変わった行だけ送る) */
void hud_set(int row, const char *format, ...) __attribute__((format(printf, 2, 3)));

void hud_rects_begin(void);
/* layer が大きいほど手前 (0..9) */
void hud_rect(float x, float y, float w, float h, int layer, uint32_t argb);
void hud_text_begin(void);
void hud_text(int row, float x, float y, uint32_t argb);

#endif
