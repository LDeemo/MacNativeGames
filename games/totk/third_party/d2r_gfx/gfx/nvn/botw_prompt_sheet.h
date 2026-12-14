/* Breath of the Wild button prompts. Menus, dialogs and the inventory draw them as characters of External_00.bffnt:
   one 256x1024 BC4 sheet, 50x50 cells, the same bytes in 1.8.2 and 1.9.0 (Savage Wind runtime/nvn/glyphs.c). The HUD's
   action button, paraglider and quick-menu pad are separate R8 masks (Layout/Common.sblarc). Both are redrawn on
   upload for the controller in use (runtime/input_prompts.m). Each font glyph is placed in that character's own box
   (left bearing and glyph width from the font); each HUD mask is placed in the lit area of the original picture. */
#pragma once
#include "input_prompts.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { BOTW_PROMPT_SHEET_W = 256, BOTW_PROMPT_SHEET_H = 1024, BOTW_PROMPT_CELL = 50, BOTW_PROMPT_COLS = 5 };
enum { BOTW_PROMPT_SHEET_BYTES = 0x20000 };
static const uint64_t BOTW_PROMPT_SHEET_HASH = 0x726127a3b63fbd95ull;

static int botw_prompt_sheet_candidate(const tex_t *t) {
    return t && t->mem && t->d.format == 0x49 && t->d.width == BOTW_PROMPT_SHEET_W && t->d.height == BOTW_PROMPT_SHEET_H
        && t->L.size >= BOTW_PROMPT_SHEET_BYTES;
}
/* HUD button masks: 48px action / shoulder / stick, 46px pad, 64px shortcut pad. */
static int botw_prompt_layout_candidate(const tex_t *t) {
    if (!t || !t->mem || t->d.format != 0x01 || t->d.width != t->d.height) return 0;
    unsigned w = t->d.width;
    return w == 48 || w == 46 || w == 64;
}

static uint64_t botw_prompt_fnv(const uint8_t *p, uint64_t n) {
    uint64_t h = 0xcbf29ce484222325ull;
    for (uint64_t i = 0; i < n; i++) h = (h ^ p[i]) * 0x100000001b3ull;
    return h;
}

static void botw_prompt_bc4_decode(const uint8_t *lin, uint8_t *img) {
    const uint32_t wb = BOTW_PROMPT_SHEET_W / 4, w = BOTW_PROMPT_SHEET_W;
    for (uint32_t by = 0; by < BOTW_PROMPT_SHEET_H / 4; by++)
        for (uint32_t bx = 0; bx < wb; bx++) {
            const uint8_t *b = lin + ((uint64_t)by * wb + bx) * 8;
            uint8_t r0 = b[0], r1 = b[1], pal[8] = {r0, r1};
            if (r0 > r1) for (int i = 1; i < 7; i++) pal[i + 1] = (uint8_t)(((7 - i) * r0 + i * r1) / 7);
            else { for (int i = 1; i < 5; i++) pal[i + 1] = (uint8_t)(((5 - i) * r0 + i * r1) / 5); pal[6] = 0; pal[7] = 255; }
            uint64_t bits = 0;
            for (int i = 0; i < 6; i++) bits |= (uint64_t)b[2 + i] << (8 * i);
            for (int i = 0; i < 16; i++) img[(uint64_t)(by * 4 + i / 4) * w + bx * 4 + i % 4] = pal[(bits >> (3 * i)) & 7];
        }
}
static void botw_prompt_bc4_encode(const uint8_t *img, uint8_t *lin) {
    const uint32_t wb = BOTW_PROMPT_SHEET_W / 4, w = BOTW_PROMPT_SHEET_W;
    for (uint32_t by = 0; by < BOTW_PROMPT_SHEET_H / 4; by++)
        for (uint32_t bx = 0; bx < wb; bx++) {
            uint8_t v[16], lo = 255, hi = 0;
            for (int i = 0; i < 16; i++) {
                v[i] = img[(uint64_t)(by * 4 + i / 4) * w + bx * 4 + i % 4];
                if (v[i] < lo) lo = v[i];
                if (v[i] > hi) hi = v[i];
            }
            uint8_t *b = lin + ((uint64_t)by * wb + bx) * 8;
            uint64_t bits = 0;
            if (hi > lo) {
                for (int i = 0; i < 16; i++) {
                    int t = ((hi - v[i]) * 7 + (hi - lo) / 2) / (hi - lo);
                    bits |= (uint64_t)(t == 0 ? 0 : t == 7 ? 1 : t + 1) << (3 * i);
                }
            }
            b[0] = hi; b[1] = lo;
            for (int i = 0; i < 6; i++) b[2 + i] = (uint8_t)(bits >> (8 * i));
        }
}

/* Glyph index of U+E040.. in External_00.bffnt, or -1. */
static int botw_prompt_glyph_index(unsigned code) {
    if (code >= 0xE040 && code <= 0xE04C) return (int)(code - 0xE040);
    if (code >= 0xE050 && code <= 0xE05B) return 13 + (int)(code - 0xE050);
    if (code >= 0xE05D && code <= 0xE067) return 25 + (int)(code - 0xE05D);
    if (code >= 0xE083 && code <= 0xE091) return 36 + (int)(code - 0xE083);
    return -1;
}

/* Font sheet plus the HUD masks. A style change reuploads every one of them; the guest bytes stay the originals. */
enum { BOTW_PROMPT_SLOTS = 48 };
static uint64_t g_botw_prompt_serials[BOTW_PROMPT_SLOTS];
static uint64_t g_botw_prompt_gen[BOTW_PROMPT_SLOTS];
static int g_botw_prompt_nsheets;

static int botw_prompt_serial_slot(uint64_t serial) {
    for (int i = 0; i < g_botw_prompt_nsheets; i++) if (g_botw_prompt_serials[i] == serial) return i;
    return -1;
}
static void botw_prompt_remember(uint64_t serial, uint64_t generation) {
    int slot = botw_prompt_serial_slot(serial);
    if (slot < 0) {
        if (g_botw_prompt_nsheets == BOTW_PROMPT_SLOTS) return;
        slot = g_botw_prompt_nsheets++;
        g_botw_prompt_serials[slot] = serial;
    }
    g_botw_prompt_gen[slot] = generation;
}
/* The uploaded sheet is the previous prompt set: the pool bytes did not change, so the texture looks clean. */
static int botw_prompt_sheet_stale(const tex_t *t) {
    if (!t) return 0;
    int slot = botw_prompt_serial_slot(t->serial);
    return slot >= 0 && g_botw_prompt_gen[slot] != runtime_prompt_generation();
}

static int botw_prompt_rewrite_sheet(uint64_t serial, uint8_t *bc4);

/* The pool may already be the linear sheet while the upload copy was deswizzled. Either byte string is accepted. */
static void botw_prompt_prepare_upload(uint64_t serial, const uint8_t *src, uint8_t *staging, size_t bytes) {
    if (!staging || bytes < BOTW_PROMPT_SHEET_BYTES) return;
    int src_hit = src && botw_prompt_fnv(src, BOTW_PROMPT_SHEET_BYTES) == BOTW_PROMPT_SHEET_HASH;
    int stg_hit = botw_prompt_fnv(staging, BOTW_PROMPT_SHEET_BYTES) == BOTW_PROMPT_SHEET_HASH;
    if (!src_hit && !stg_hit) {
        static int misses;
        if (misses++ < 4)
            fprintf(stderr, "[botw] 256x1024 BC4 is not the button sheet (pool %016llx, copy %016llx)\n",
                    (unsigned long long)(src ? botw_prompt_fnv(src, BOTW_PROMPT_SHEET_BYTES) : 0),
                    (unsigned long long)botw_prompt_fnv(staging, BOTW_PROMPT_SHEET_BYTES));
        return;
    }
    if (src_hit && !stg_hit) memcpy(staging, src, BOTW_PROMPT_SHEET_BYTES);
    botw_prompt_rewrite_sheet(serial, staging);
}

/* External_00.bffnt: left bearing and the width the game shows, one row per glyph index.
   Face buttons are 30px from x=1; shoulders, sticks and the pad each keep their own width. */
static const uint8_t k_botw_glyph_box[51][2] = {
    {1,30},{1,30},{1,30},{1,30},{3,31},{3,31},{3,30},{3,30},{3,26},{3,30},{3,30},{2,26},{2,26},
    {7,36},{7,36},{7,36},{7,36},{7,38},{7,38},{7,34},{7,34},{7,38},{7,38},{7,38},{7,38},{7,35},{7,34},{7,34},
    {3,30},{3,30},{2,31},{3,31},{3,30},{2,32},{2,44},{3,32},{3,37},{12,20},{9,30},{9,30},{9,26},{9,26},{9,26},{9,26},
    {9,23},{12,23},{12,23},{12,23},{4,36},{0,50},{0,50},
};

/* bc4 is the sheet about to be uploaded, SHEET_BYTES, block rows top to bottom. Returns 1 when it is External_00. */
static int botw_prompt_rewrite_sheet(uint64_t serial, uint8_t *bc4) {
    if (botw_prompt_fnv(bc4, BOTW_PROMPT_SHEET_BYTES) != BOTW_PROMPT_SHEET_HASH) return 0;
    uint64_t generation = runtime_prompt_generation();
    botw_prompt_remember(serial, generation);
    if (runtime_prompt_off()) return 1;
    PromptBindings bindings;
    runtime_prompt_snapshot(&bindings);
    uint8_t *img = malloc((size_t)BOTW_PROMPT_SHEET_W * BOTW_PROMPT_SHEET_H);
    if (!img) return 1;
    botw_prompt_bc4_decode(bc4, img);
    int drawn = 0;
    for (unsigned code = 0xE040; code <= 0xE091; code++) {
        int index = botw_prompt_glyph_index(code);
        if (index < 0) continue;
        PromptIcon icon;
        if (!prompt_resolve(&bindings, code, &icon)) continue;
        int usable = 0;
        for (unsigned i = 0; i < icon.count; i++) if (icon.input[i] >= 0) usable = 1;
        if (!usable) continue;
        int x0 = (index % BOTW_PROMPT_COLS) * (BOTW_PROMPT_CELL + 1);
        int y0 = (index / BOTW_PROMPT_COLS) * (BOTW_PROMPT_CELL + 1);
        if (index >= (int)(sizeof k_botw_glyph_box / sizeof k_botw_glyph_box[0])) continue;
        if (x0 < 0 || y0 < 0 || x0 + BOTW_PROMPT_CELL > BOTW_PROMPT_SHEET_W || y0 + BOTW_PROMPT_CELL > BOTW_PROMPT_SHEET_H) continue;
        int left = k_botw_glyph_box[index][0];
        int side = k_botw_glyph_box[index][1];
        if (side < 8) continue;
        if (side > BOTW_PROMPT_CELL) side = BOTW_PROMPT_CELL;
        if (left < 0) left = 0;
        if (left + side > BOTW_PROMPT_CELL) left = BOTW_PROMPT_CELL - side;
        int top = (BOTW_PROMPT_CELL - side) / 2;
        uint8_t *mark = malloc((size_t)side * (size_t)side);
        if (!mark) continue;
        if (!runtime_prompt_draw(&bindings, code, mark, (unsigned)side, (unsigned)side, (size_t)side)) { free(mark); continue; }
        for (int y = 0; y < BOTW_PROMPT_CELL; y++)
            memset(img + (size_t)(BOTW_PROMPT_SHEET_H - 1 - (y0 + y)) * BOTW_PROMPT_SHEET_W + x0, 0, BOTW_PROMPT_CELL);
        for (int y = 0; y < side; y++) {
            int row = BOTW_PROMPT_SHEET_H - 1 - (y0 + top + y);
            if (row < 0 || row >= BOTW_PROMPT_SHEET_H) continue;
            memcpy(img + (size_t)row * BOTW_PROMPT_SHEET_W + x0 + left, mark + (size_t)y * (size_t)side, (size_t)side);
        }
        free(mark);
        drawn++;
    }
    if (drawn) botw_prompt_bc4_encode(img, bc4);
    free(img);
    static int logged;
    if (logged++ < 4) fprintf(stderr, "[botw] button prompts: External_00 sheet, %d glyphs for the controller in use\n", drawn);
    return 1;
}

/* The HUD masks, FNV-1a of the deswizzled R8 texels (Savage Wind runtime/nvn/glyphs.c k_layout_icons). */
typedef struct { uint16_t w, h; uint64_t hash; unsigned code; } BotwLayoutIcon;
static const BotwLayoutIcon k_botw_layout_icons[] = {
    {48, 48, 0x3cf281fb77fe6e1full, 0xE040},  /* action A */
    {48, 48, 0x5c11641d8572ef3eull, 0xE041},  /* action B */
    {48, 48, 0x80ac73dec7998dc2ull, 0xE042},  /* action X */
    {48, 48, 0x4d2a26b5991ee454ull, 0xE043},  /* action Y */
    {48, 48, 0x01ba4a1c31788ef6ull, 0xE044},  /* L */
    {48, 48, 0xc85329ba2d18b0cbull, 0xE046},  /* ZL */
    {48, 48, 0xc3719621a38a3959ull, 0xE05E},  /* left stick */
    {48, 48, 0x0d90f7505ab43e59ull, 0xE052},  /* left stick, up */
    {46, 46, 0xde6c79012595283cull, 0xE049},  /* d-pad */
    {64, 64, 0xc171fee97aa2e0b1ull, 0xE049},  /* d-pad, shortcuts */
};

static uint64_t botw_prompt_fnv_rows(const uint8_t *p, unsigned w, unsigned h, size_t pitch) {
    uint64_t hash = 0xcbf29ce484222325ull;
    for (unsigned y = 0; y < h; y++)
        for (unsigned x = 0; x < w; x++) hash = (hash ^ p[(size_t)y * pitch + x]) * 0x100000001b3ull;
    return hash;
}

/* px is the deswizzled R8 image, row 0 at the top, rows `pitch` apart. A matching mask is redrawn into its lit box. */
static void botw_prompt_prepare_layout(uint64_t serial, uint8_t *px, unsigned w, unsigned h, size_t pitch) {
    if (!px || !w || !h || pitch < w) return;
    uint64_t hash = botw_prompt_fnv_rows(px, w, h, pitch);
    const BotwLayoutIcon *icon = NULL;
    for (unsigned i = 0; i < sizeof k_botw_layout_icons / sizeof k_botw_layout_icons[0]; i++)
        if (k_botw_layout_icons[i].w == w && k_botw_layout_icons[i].h == h && k_botw_layout_icons[i].hash == hash)
            icon = &k_botw_layout_icons[i];
    if (!icon) {
        static uint64_t seen[16];
        static int nseen;
        int known = 0;
        for (int i = 0; i < nseen; i++) if (seen[i] == hash) known = 1;
        if (!known && nseen < 16) {
            seen[nseen++] = hash;
            fprintf(stderr, "[botw] R8 %ux%u is not a HUD button (hash %016llx)\n", w, h, (unsigned long long)hash);
        }
        return;
    }
    botw_prompt_remember(serial, runtime_prompt_generation());
    if (runtime_prompt_off()) return;
    PromptBindings bindings;
    runtime_prompt_snapshot(&bindings);
    int x0 = (int)w, y0 = (int)h, x1 = -1, y1 = -1;
    for (unsigned y = 0; y < h; y++)
        for (unsigned x = 0; x < w; x++)
            if (px[(size_t)y * pitch + x] > 96) {
                if ((int)x < x0) x0 = (int)x;
                if ((int)x > x1) x1 = (int)x;
                if ((int)y < y0) y0 = (int)y;
                if ((int)y > y1) y1 = (int)y;
            }
    if (x1 < x0 || y1 < y0) return;
    unsigned bw = (unsigned)(x1 - x0 + 1), bh = (unsigned)(y1 - y0 + 1);
    uint8_t *mark = malloc((size_t)bw * bh);
    if (!mark) return;
    if (!runtime_prompt_draw(&bindings, icon->code, mark, bw, bh, bw)) { free(mark); return; }
    for (unsigned y = 0; y < h; y++) memset(px + (size_t)y * pitch, 0, w);
    for (unsigned y = 0; y < bh; y++)
        memcpy(px + (size_t)(y0 + y) * pitch + x0, mark + (size_t)y * bw, bw);
    free(mark);
    static int logged;
    if (logged++ < 16)
        fprintf(stderr, "[botw] HUD button %ux%u U+%04X placed in its %ux%u box\n", w, h, icon->code, bw, bh);
}
