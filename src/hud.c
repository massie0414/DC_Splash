#include <kos.h>
#include <dc/minifont.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include "hud.h"

#define TEX_W 512
#define ROW_H 16
#define TEX_H (HUD_ROWS * ROW_H)
#define MAX_CHARS (TEX_W / 8)
#define HUD_Z 100.0f /* 3D の物体の 1/w より必ず大きい = 手前 */

static pvr_ptr_t texture;
static pvr_poly_hdr_t rect_header, text_header;
static char shown[HUD_ROWS][MAX_CHARS + 1];

bool hud_init(void) {
    pvr_poly_cxt_t context;
    texture = pvr_mem_malloc(TEX_W * TEX_H * 2);
    if (!texture)
        return false;
    pvr_poly_cxt_col(&context, PVR_LIST_TR_POLY);
    context.gen.culling = PVR_CULLING_NONE;
    pvr_poly_compile(&rect_header, &context);
    pvr_poly_cxt_txr(&context, PVR_LIST_TR_POLY, PVR_TXRFMT_ARGB4444 | PVR_TXRFMT_NONTWIDDLED, TEX_W, TEX_H, texture,
                     PVR_FILTER_NONE);
    context.gen.culling = PVR_CULLING_NONE;
    pvr_poly_compile(&text_header, &context);
    return true;
}

void hud_set(int row, const char *format, ...) {
    static uint16_t pixels[TEX_W * ROW_H] __attribute__((aligned(32)));
    char text[MAX_CHARS + 1];
    va_list args;
    va_start(args, format);
    vsnprintf(text, sizeof(text), format, args);
    va_end(args);
    if (strcmp(text, shown[row]) == 0)
        return;
    strcpy(shown[row], text);
    memset(pixels, 0, sizeof(pixels));
    minifont_draw_str(pixels, TEX_W, text);
    pvr_txr_load(pixels, (uint8_t *)texture + row * sizeof(pixels), sizeof(pixels));
}

static void quad(float x, float y, float w, float h, float z, float u, float v0, float v1, uint32_t argb) {
    for (int i = 0; i < 4; ++i) {
        const pvr_vertex_t vertex = {
            .flags = i == 3 ? PVR_CMD_VERTEX_EOL : PVR_CMD_VERTEX,
            .x = x + (i & 1) * w, .y = y + (i >> 1) * h, .z = z,
            .u = (i & 1) * u, .v = i >> 1 ? v1 : v0, .argb = argb,
        };
        pvr_prim(&vertex, sizeof(vertex));
    }
}

void hud_rects_begin(void) { pvr_prim(&rect_header, sizeof(rect_header)); }

void hud_rect(float x, float y, float w, float h, int layer, uint32_t argb) {
    quad(x, y, w, h, HUD_Z + layer, 0, 0, 0, argb);
}

void hud_text_begin(void) { pvr_prim(&text_header, sizeof(text_header)); }

void hud_text(int row, float x, float y, uint32_t argb) {
    const float w = strlen(shown[row]) * 8.0f;
    quad(x, y, w, ROW_H, HUD_Z + 10, w / TEX_W, (float)row / HUD_ROWS, (float)(row + 1) / HUD_ROWS, argb);
}
