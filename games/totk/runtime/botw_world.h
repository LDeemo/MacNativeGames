/* Breath of the Wild 1.9.0 world cheats. Time, weather and the blood-moon request are writes into the
   running world (Savage Wind runtime/weather.c, services/test_warp.c, blood_moon.c). Silent Link, the horse,
   the map markers and adding an item are short veneers in a JIT page next to main: the patch area's tail is
   already full of the six assists. Included once from game_patches_botw.c. */
#pragma once
#include "botw_assists.h"
#include <math.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <libkern/OSCacheControl.h>
#include <sys/mman.h>
#include <unistd.h>

enum { BOTW_DAY_MIN = 1, BOTW_DAY_MAX = 4, BOTW_WEATHER_COUNT = 12 };
enum { BOTW_OFF_DAY = 0x54, BOTW_OFF_FREEZE = 0x58 };

static _Atomic int g_day_mul = BOTW_DAY_MIN;
static _Atomic int g_freeze;
static _Atomic int g_weather;
static _Atomic int g_hour_req = -1;
static _Atomic int g_blood;
static _Atomic int g_panel;
static _Atomic int g_extra_ok;
static uint8_t *g_world_base;
static uint64_t g_world_text;
static volatile uint32_t *g_day_word, *g_freeze_word;
static uint64_t g_sstr_vt;
static _Atomic int g_item_pending;
static _Atomic int g_item_count;
static _Atomic int g_item_times;
static _Atomic int g_item_stack;
static char g_item_name[96];

void botw_panel_set(int open) { atomic_store(&g_panel, open ? 1 : 0); }
int botw_extra_ready(void) { return atomic_load(&g_extra_ok); }
int botw_day_mul(void) { int v = atomic_load(&g_day_mul); return v < BOTW_DAY_MIN || v > BOTW_DAY_MAX ? BOTW_DAY_MIN : v; }
int botw_time_freeze(void) { return atomic_load(&g_freeze); }
int botw_weather(void) { int v = atomic_load(&g_weather); return v >= 0 && v < BOTW_WEATHER_COUNT ? v : 0; }
int botw_blood_pending(void) { return atomic_load(&g_blood); }

static void world_save(void) {
    char line[64];
    snprintf(line, sizeof line, "day %d\nfreeze %d\nweather %d\n", botw_day_mul(), botw_time_freeze(), botw_weather());
    runtime_setting_save("world.txt", line, "world cheats");
}
void botw_day_mul_set(int mul) {
    if (mul < BOTW_DAY_MIN) mul = BOTW_DAY_MIN;
    if (mul > BOTW_DAY_MAX) mul = BOTW_DAY_MAX;
    atomic_store(&g_day_mul, mul);
    if (g_day_word) *g_day_word = (uint32_t)mul;
    world_save();
}
void botw_time_freeze_set(int on) {
    atomic_store(&g_freeze, on ? 1 : 0);
    if (g_freeze_word) *g_freeze_word = on ? 1u : 0u;
    world_save();
}
void botw_weather_set(int which) {
    if (which < 0 || which >= BOTW_WEATHER_COUNT) which = 0;
    atomic_store(&g_weather, which);
    world_save();
}
void botw_time_set_hour(int hour) {
    if (hour < 0) hour = 0;
    if (hour > 23) hour = 23;
    atomic_store(&g_hour_req, hour);
}
void botw_blood_request(void) { atomic_store(&g_blood, 1); }
void botw_item_ask(const char *actor, int count, int stack, int gear_value) {
    if (!actor || !actor[0] || count < 1) return;
    if (count > 99) count = 99;
    snprintf(g_item_name, sizeof g_item_name, "%s", actor);
    atomic_store(&g_item_count, stack ? count : (gear_value > 0 ? gear_value : 10000));
    atomic_store(&g_item_times, stack ? 1 : count);
    atomic_store(&g_item_stack, stack ? 1 : 0);
    atomic_store(&g_item_pending, 1);
    fprintf(stderr, "[botw] item queued: %s x %d\n", g_item_name, count);
}
void botw_world_load(void) {
    char text[128];
    if (!runtime_setting_word("world.txt", text, sizeof text)) return;
    int day = BOTW_DAY_MIN, freeze = 0, weather = 0;
    sscanf(text, "day %d freeze %d weather %d", &day, &freeze, &weather);
    if (day < BOTW_DAY_MIN || day > BOTW_DAY_MAX) day = BOTW_DAY_MIN;
    if (weather < 0 || weather >= BOTW_WEATHER_COUNT) weather = 0;
    atomic_store(&g_day_mul, day);
    atomic_store(&g_freeze, freeze ? 1 : 0);
    atomic_store(&g_weather, weather);
}

static int guest_ok(uint64_t p, uint64_t n) {
    return p > 0x10000 && n < 0x100000000ull && p + n > p;
}
static uint64_t rd64(uint64_t a) { uint64_t v = 0; if (guest_ok(a, 8)) memcpy(&v, (void *)a, 8); return v; }
static uint32_t rd32(uint64_t a) { uint32_t v = 0; if (guest_ok(a, 4)) memcpy(&v, (void *)a, 4); return v; }
static int wr32(uint64_t a, uint32_t v) { if (!guest_ok(a, 4)) return 0; memcpy((void *)a, &v, 4); return 1; }
static int wr8(uint64_t a, uint8_t v) { if (!guest_ok(a, 1)) return 0; memcpy((void *)a, &v, 1); return 1; }

static uint64_t world_mgr(void) {
    if (!g_world_base) return 0;
    return rd64((uint64_t)(g_world_base + 0x1e57580));
}
static uint64_t time_mgr(void) {
    uint64_t wm = world_mgr();
    if (!wm || !rd32(wm + 0x5c0)) return 0;
    return rd64(rd64(wm + 0x5c8));
}

/* GameDataMgr, from TimeMgr::calc's ADRP of its singleton. Both WM_Time buffers have to move together. */
static uint64_t game_data_mgr(uint64_t tm) {
    uint64_t calc = rd64(rd64(tm) + 0x30);
    if (!g_world_base || calc < (uint64_t)g_world_base || calc >= (uint64_t)g_world_base + g_world_text) return 0;
    const uint32_t *code = (const uint32_t *)calc;
    for (int i = 0; i + 3 < 32; i++) {
        if ((code[i] & 0x9f00001fu) != 0x90000008u || (code[i + 1] & 0xffc003ffu) != 0x91000108u) continue;
        if (code[i + 2] != 0xf9400114u || (code[i + 3] & 0xff00001fu) != 0xb5000014u) continue;
        uint32_t imm = ((code[i] >> 5) & 0x7ffffu) << 2 | ((code[i] >> 29) & 3u);
        int64_t pages = (int64_t)(imm ^ 0x100000) - 0x100000;
        uint64_t site = ((calc + 4u * (uint64_t)i) & ~0xfffull) + (uint64_t)pages * 4096u + ((code[i + 1] >> 10) & 0xfffu);
        return rd64(site);
    }
    return 0;
}
static int time_slots(uint64_t tm, uint64_t out[2]) {
    uint64_t mgr = game_data_mgr(tm);
    uint32_t handle = rd32(tm + 0xd4);
    if (!mgr || handle == 0xffffffffu) return 0;
    handle &= 0xffffffu;
    for (int i = 0; i < 2; i++) {
        uint64_t data = rd64(rd64(mgr + 0xbd8 + 8u * (uint64_t)i));
        uint32_t count = rd32(data + 0x20 + 8);
        uint64_t array = rd64(data + 0x20 + 0x10);
        if (!data || handle >= count) return 0;
        uint64_t flag = rd64(array + 8ull * handle), primary = flag;
        uint32_t load = rd32(rd64(rd64(flag) + 0x88));
        uint32_t off;
        if (load == 0xbd401800u) off = 0x18;
        else if (load == 0xbd401000u) { off = 0x10; primary = rd64(flag + 8); }
        else return 0;
        if (rd32(primary + 0x1c) != 0x9c79a188u) return 0;   /* crc32("WM_Time") */
        out[i] = flag + off;
    }
    return 1;
}
static int write_time(uint64_t tm, float tod) {
    uint64_t slots[2];
    if (!time_slots(tm, slots)) return 0;
    if (!guest_ok(slots[0], 4) || !guest_ok(slots[1], 4)) return 0;
    memcpy((void *)slots[0], &tod, 4);
    memcpy((void *)slots[1], &tod, 4);
    uint8_t running = 1;
    wr8(tm + 0x14e, running);   /* the 11:00 gate, lifted for an explicit set */
    memcpy((void *)(tm + 0xb8), &tod, 4);
    return 1;
}
static int in_field(void) {
    uint64_t wm = world_mgr();
    return wm && guest_ok(wm, 0x7e0) && *(uint8_t *)(wm + 0x7d9) && rd32(wm + 0x6b8) == 1;
}

static uint64_t g_relief;
static uint64_t find_relief(void) {
    if (!g_world_base || g_world_text < 16) return 0;
    const uint32_t *code = (const uint32_t *)g_world_base;
    size_t n = g_world_text / 4;
    uint64_t base = (uint64_t)g_world_base, found = 0;
    for (size_t i = 0; i + 8 < n; i++) {
        if ((code[i] & 0x9f00001fu) != 0x90000008u || (code[i + 1] & 0xffc003ffu) != 0x91000108u) continue;
        if (code[i + 2] != 0xf9400100u || (code[i + 3] & 0xfc000000u) != 0x14000000u) continue;
        int32_t imm26 = (int32_t)(code[i + 3] & 0x3ffffffu);
        if (imm26 & 0x2000000) imm26 -= 0x4000000;
        int64_t target = (int64_t)(4 * (i + 3)) + (int64_t)imm26 * 4;
        if (target < 0 || (uint64_t)target / 4 + 8 >= n) continue;
        size_t j = (size_t)target / 4 + 5;
        if (code[j] != 0xb9417408u || code[j + 1] != 0xaa0003f4u || (code[j + 2] & 0xfff8001fu) != 0x37600008u) continue;
        int32_t imm14 = (int32_t)((code[j + 2] >> 5) & 0x3fffu);
        if (imm14 & 0x2000) imm14 -= 0x4000;
        int64_t consume = (int64_t)(4 * (j + 2)) + (int64_t)imm14 * 4;
        if (consume < 0 || (uint64_t)consume / 4 + 1 >= n) continue;
        if (code[consume / 4] != 0x12137908u || code[consume / 4 + 1] != 0xb9017688u) continue;
        uint32_t imm = ((code[i] >> 5) & 0x7ffffu) << 2 | ((code[i] >> 29) & 3u);
        int64_t pages = (int64_t)(imm ^ 0x100000) - 0x100000;
        uint64_t site = ((base + 4 * i) & ~0xfffull) + (uint64_t)pages * 4096u + ((code[i + 1] >> 10) & 0xfffu);
        if (found && found != site) return 0;
        found = site;
    }
    return found;
}

static void weather_apply(void) {
    int w = botw_weather();
    uint64_t wm = world_mgr();
    if (w <= 0 || !wm || !rd32(wm + 0x5c0) || *(uint8_t *)(wm + 0x7d6)) return;
    uint8_t cur = *(uint8_t *)(wm + 0x7d1);
    int want = w >= 3 ? w - 3 : -1;
    if (w == 1 && (cur == 2 || cur == 3 || cur == 6 || cur == 7 || cur == 8)) want = 1;
    if (w == 2 && cur == 6) want = 1;
    if (w == 2 && cur == 7) want = 2;
    if (want < 0 || cur == (uint8_t)want) return;
    wr8(wm + 0x7d1, (uint8_t)want);
    wr32(wm + 0x794, 4);
}
static void blood_apply(void) {
    if (!atomic_load(&g_blood) || atomic_load(&g_panel) || !in_field()) return;
    if (!g_relief) g_relief = find_relief();
    uint64_t mgr = g_relief ? rd64(g_relief) : 0;
    if (!mgr) return;
    atomic_store(&g_blood, 0);
    uint32_t word = rd32(mgr + 0x174);
    wr32(mgr + 0x174, word | (1u << 12));
    fprintf(stderr, "[botw] blood moon handed to the game\n");
}
static void time_apply(void) {
    uint64_t tm = time_mgr();
    int hour = atomic_exchange(&g_hour_req, -1);
    if (!tm) { if (hour >= 0) atomic_store(&g_hour_req, hour); return; }
    if (hour >= 0) {
        float tod = (float)hour * 15.0f;
        if (!write_time(tm, tod)) atomic_store(&g_hour_req, hour);
        else fprintf(stderr, "[botw] time set to %d:00\n", hour);
    }
}
void botw_world_frame(void) {
    int mul = botw_day_mul(), freeze = botw_time_freeze();
    if (g_day_word) *g_day_word = (uint32_t)mul;
    if (g_freeze_word) *g_freeze_word = freeze ? 1u : 0u;
    if (!g_world_base) return;
    weather_apply();
    time_apply();
    blood_apply();
}
int botw_time_hour(void) {
    uint64_t tm = time_mgr();
    if (!tm) return 12;
    float tod = 0;
    memcpy(&tod, (void *)(tm + 0xb8), 4);
    int hour = (int)(tod / 15.0f);
    if (hour < 0) hour = 0;
    if (hour > 23) hour = 23;
    return hour;
}

/* ---- horse and map, called from the veneers on the game thread ---- */
static int assist_bit(unsigned bit) { return botw_assist_on(bit); }

void botw_horse_ride(uint64_t action) {
    if (!guest_ok(action, 0x280)) return;
    float in = 0, out = 0;
    memcpy(&in, (void *)(action + 0x268), 4);
    memcpy(&out, (void *)(action + 0x26c), 4);
    if (assist_bit(BOTW_ASSIST_HORSE)) {
        float a = 0.2f, b = 0.3f;
        memcpy((void *)(action + 0x268), &a, 4);
        memcpy((void *)(action + 0x26c), &b, 4);
    } else if (in == 0.2f && out == 0.3f) {
        float a = 0.06f, b = 0.1f;
        memcpy((void *)(action + 0x268), &a, 4);
        memcpy((void *)(action + 0x26c), &b, 4);
    }
}
float botw_horse_play(float game, uint64_t action) {
    if (!assist_bit(BOTW_ASSIST_HORSE) || !guest_ok(action, 0x280)) return game;
    float steer = 0;
    memcpy(&steer, (void *)(action + 0x270), 4);
    if (steer < 0) steer = -steer;
    float blend = (steer - 0.1f) / 0.8f;
    if (blend < 0) blend = 0;
    if (blend > 1) blend = 1;
    return game / (1.0f - 0.34f * blend);
}
/* sp is the veneer's save area: x8 at +0x40, x9 at +0x48, s0 at +0xa0, s1 at +0xb0. */
void botw_horse_stick(uint64_t sp) {
    uint64_t x8 = rd64(sp + 0x40), x9 = rd64(sp + 0x48);
    float s0 = 0, s1 = 0;
    if (guest_ok(x8 + x9 * 4, 4)) memcpy(&s1, (void *)(x8 + x9 * 4), 4);
    memcpy(&s0, (void *)(sp + 0xa0), 4);
    if (assist_bit(BOTW_ASSIST_HORSE)) {
        float mag = s0 < 0 ? -s0 : s0;
        s0 = (s0 < 0 ? -1.0f : 1.0f) * sqrtf(mag);
        static const float scale[5] = {1, 1, 1, 0.93f, 0.7f};
        if (x9 <= 4) s1 = scale[x9];
    }
    memcpy((void *)(sp + 0xa0), &s0, 4);
    memcpy((void *)(sp + 0xb0), &s1, 4);
}

static const char *place_name(uint64_t record) {
    if (!guest_ok(record, 0x20)) return NULL;
    uint64_t name = rd64(record + 0x10);
    if (!guest_ok(name, 24)) return NULL;
    return (const char *)name;
}
static int place_shown(const char *name) {
    if (!name) return 0;
    if (!strncmp(name, "Location_Dungeon", 16) || !strncmp(name, "Location_MapTower", 17)) return 1;
    return !strncmp(name, "Location_", 9) && (strstr(name, "Hatago") || strstr(name, "Labo"));
}
static int place_travels(const char *name) {
    return place_shown(name) && !(name && strstr(name, "Hatago"));
}
uint32_t botw_place_count(uint64_t record, uint32_t count) {
    if (!assist_bit(BOTW_ASSIST_PLACES) || count) return count;
    return place_shown(place_name(record)) ? 1u : count;
}
uint32_t botw_place_travel(uint64_t marker, uint32_t bit) {
    if (!assist_bit(BOTW_ASSIST_PLACES)) return bit;
    uint64_t record = guest_ok(marker, 0x60) ? rd64(marker + 0x58) : 0;
    return place_travels(place_name(record)) ? 0x200u : bit;
}
uint32_t botw_place_icon(uint64_t marker, uint32_t flags) {
    if (!assist_bit(BOTW_ASSIST_PLACES) || !(flags & 0x200u)) return flags;
    uint64_t record = guest_ok(marker, 0x60) ? rd64(marker + 0x58) : 0;
    if (!place_travels(place_name(record))) return flags;
    return rd32(record + 0x1c) == 0 ? (flags & ~0x200u) : flags;
}

/* On the game thread, at the entry of Link's damage handling. One queued item per visit. */
void botw_item_flush(void) {
    if (!atomic_exchange(&g_item_pending, 0)) return;
    if (!g_world_base || !g_sstr_vt) { atomic_store(&g_item_pending, 1); return; }
    uint64_t self = rd64((uint64_t)g_world_base + 0x1e18570);
    if (!self) { atomic_store(&g_item_pending, 1); return; }
    int times = atomic_load(&g_item_times), value = atomic_load(&g_item_count);
    if (times < 1) times = 1;
    if (times > 30) times = 30;
    typedef void (*get_fn)(uint64_t, uint64_t, uint32_t, uint64_t);
    get_fn get = (get_fn)(g_world_base + 0xd921bc);
    struct { uint64_t vt, text; char name[96]; } box;
    memset(&box, 0, sizeof box);
    snprintf(box.name, sizeof box.name, "%s", g_item_name);
    box.vt = g_sstr_vt;
    box.text = (uint64_t)box.name;
    for (int i = 0; i < times; i++) get(self, (uint64_t)&box, (uint32_t)value, 0);
    fprintf(stderr, "[botw] item added: %s (%d call%s, value %d)\n", box.name, times, times == 1 ? "" : "s", value);
}

/* ---- the JIT cave ---- */
static uint32_t stp64(int rt, int rt2, int off, int load) {
    int imm7 = off / 8;
    return (load ? 0xA9400000u : 0xA9000000u) | ((imm7 & 0x7f) << 15) | ((rt2 & 31) << 10) | (31u << 5) | (rt & 31);
}
static uint32_t stpq(int rt, int rt2, int off, int load) {
    int imm7 = off / 16;
    return (load ? 0xAD400000u : 0xAD000000u) | ((imm7 & 0x7f) << 15) | ((rt2 & 31) << 10) | (31u << 5) | (rt & 31);
}
static int emit_frame(uint32_t *o, int n, int load) {
    if (!load) o[n++] = 0xd10483ffu;   /* sub sp, sp, #0x120 */
    for (int i = 0; i < 9; i++) o[n++] = stp64(i * 2, i * 2 + 1, i * 16, load);
    o[n++] = stp64(18, 30, 0x90, load);
    for (int i = 0; i < 4; i++) o[n++] = stpq(i * 2, i * 2 + 1, 0xa0 + i * 32, load);
    if (load) o[n++] = 0x910483ffu;    /* add sp, sp, #0x120 */
    return n;
}
/* The host function can sit far from the game. ldr + blr reaches it; the branch skips the address. */
static int emit_bl(uint32_t *o, int n, uint64_t at, void *fn) {
    (void)at;
    if (n + 5 > 64) return -1;
    o[n++] = 0x58000070u;             /* ldr x16, #12 */
    o[n++] = 0xd63f0200u;             /* blr x16 */
    o[n++] = 0x14000003u;             /* b over the address */
    uint64_t a = (uint64_t)fn;
    memcpy(o + n, &a, 8);
    return n + 2;
}
static int emit_b(uint32_t *o, int n, uint64_t at, uint64_t to) {
    int64_t d = (int64_t)to - (int64_t)at;
    if ((d & 3) || d < -(1 << 27) || d >= (1 << 27)) return -1;
    o[n++] = 0x14000000u | ((uint32_t)(d >> 2) & 0x3ffffffu);
    return n;
}

static uint8_t *g_cave;
static size_t g_cave_used;

static void botw_extra_install(Module *m) {
    if (ios_code()) return;
    uint64_t data = (m->file_size + 0x3fff) & ~0x3fffULL;
    if (data + 0x4000 != m->size) return;
    g_world_base = m->base;
    g_world_text = m->text_end;
    g_day_word = (uint32_t *)(void *)(m->base + data + BOTW_OFF_DAY);
    g_freeze_word = (uint32_t *)(void *)(m->base + data + BOTW_OFF_FREEZE);
    *g_day_word = (uint32_t)botw_day_mul();
    *g_freeze_word = botw_time_freeze() ? 1u : 0u;
    uint64_t got = (uint64_t)m->base + 0x1d66260;
    g_sstr_vt = rd64(got) + 0x10;
    void *hint = m->base + m->size;
    g_cave = mmap(hint, 0x4000, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANON | MAP_JIT, -1, 0);
    if (g_cave == MAP_FAILED) { fprintf(stderr, "[botw] extra cheats: no JIT page\n"); g_cave = NULL; return; }
    int64_t reach = (int64_t)g_cave - (int64_t)m->base;
    if (reach < -(1 << 26) || reach > (1 << 26)) {
        fprintf(stderr, "[botw] extra cheats: JIT page is out of branch range\n");
        munmap(g_cave, 0x4000); g_cave = NULL; return;
    }
    pthread_jit_write_protect_np(0);
    uint32_t w[64];
    uint64_t cave = (uint64_t)g_cave;
    uint64_t flag = (uint64_t)m->base + data + 0x50;
    struct { uint32_t off, original, back; int kind; } site[] = {
        {0x10d7e1c, 0x51000429u, 0x10d7e20, 0},   /* silent */
        {0x14266d4, 0xbd40c668u, 0x14266d8, 1},   /* day, time only */
        {0x1426788, 0xbd40c668u, 0x142678c, 1},   /* day, normal */
        {0x6b16c4, 0xb9403428u, 0x6b16c8, 2},     /* horse crash */
        {0x6b19c8, 0xb940382au, 0x6b19cc, 3},     /* horse stop */
        {0x6afe60, 0xd10a03ffu, 0x6afe64, 4},     /* horse ride */
        {0x6b1cf4, 0xbc697901u, 0x6b1cf8, 5},     /* horse stick */
        {0x6b218c, 0xbd015500u, 0x6b2190, 6},     /* horse play rate */
        {0xd7bea4, 0xb9401d08u, 0xd7bea8, 7},     /* place count */
        {0xd7b904, 0x1a9f116bu, 0xd7b908, 8},     /* place travel */
        {0xdac488, 0xb9403e68u, 0xdac48c, 9},     /* place icon */
        {0xcc4c3c, 0xd101c3ffu, 0xcc4c40, 10},    /* item tick */
    };
    int failed = 0;
    for (unsigned s = 0; s < sizeof site / sizeof site[0]; s++) {
        uint32_t have = 0;
        memcpy(&have, m->base + site[s].off, 4);
        if (have != site[s].original) {
            fprintf(stderr, "[botw] extra main+%#x: found %08x expected %08x\n", site[s].off, have, site[s].original);
            failed = 1; break;
        }
        int n = 0;
        uint64_t at = cave + g_cave_used;
        uint64_t back = (uint64_t)m->base + site[s].back;
        uint64_t from = (uint64_t)m->base + site[s].off;
        if (site[s].kind == 0) {
            w[n++] = adrp_reg(16, at, flag);
            w[n++] = 0xb9405210u;                         /* ldr w16, [x16, #0x50] bit word: offset 0x50 / 4 = 20 */
            w[n++] = 0x36700050u;                         /* tbz w16, #6, +2 -> filled */
            w[n++] = 0x7100043fu;                         /* cmp w1, #1 */
            w[n++] = 0x54000081u;                         /* b.ne to the original sub */
            w[n++] = 0x1e2703e1u;                         /* fmov s1, #0 */
            w[n++] = 0xbd001c01u;                         /* str s1, [x0, #0x1c] */
            w[n++] = 0xd65f03c0u;                         /* ret */
            w[n++] = 0x51000429u;                         /* sub w9, w1, #1 */
            n = emit_b(w, n, at + (uint64_t)n * 4, back);
            /* tbz displacement: from w[2] to w[8], +6 insns */
            w[2] = 0x36000000u | (6u << 5) | 16u | (6u << 19);   /* tbz w16, #6 */
        } else if (site[s].kind == 1) {
            w[n++] = 0xbd40c668u;                         /* ldr s8, [x19, #0xc4] */
            w[n++] = adrp_reg(16, at + 4, (uint64_t)m->base + data);
            w[n++] = 0xb9405a11u;                         /* ldr w17, [x16, #0x58] freeze */
            w[n++] = 0x34000071u;                         /* cbz w17, over the zeroing */
            w[n++] = 0x1e283908u;                         /* fsub s8, s8, s8 */
            w[n++] = 0;                                   /* b back, freeze */
            w[n++] = 0xb9405611u;                         /* ldr w17, [x16, #0x54] mul */
            w[n++] = 0x7100063fu;                         /* cmp w17, #1 */
            w[n++] = 0x5400006du;                         /* b.le over the divide */
            w[n++] = 0x1e230229u;                         /* ucvtf s9, w17 */
            w[n++] = 0x1e291908u;                         /* fdiv s8, s8, s9 */
            w[n++] = 0;
            if (emit_b(w, 5, at + 20, back) < 0 || emit_b(w, 11, at + 44, back) < 0) { failed = 1; break; }
            n = 12;
        } else if (site[s].kind == 2) {
            w[n++] = 0xb9403428u;                         /* ldr w8, [x1, #0x34] */
            w[n++] = adrp_reg(16, at + 4, flag);
            w[n++] = 0xb9405210u;
            w[n++] = 0x36780050u;                         /* tbz w16, #7, +1 -> filled */
            w[n++] = 0x52800008u;                         /* mov w8, #0 */
            w[n++] = 0;
            w[3] = 0x36000000u | (2u << 5) | 16u | (7u << 19);
            if (emit_b(w, 5, at + 20, back) < 0) { failed = 1; break; }
            n = 6;
        } else if (site[s].kind == 3) {
            w[n++] = adrp_reg(16, at, flag);
            w[n++] = 0xb9405210u;
            w[n++] = 0x36780050u;
            w[n++] = 0x52800000u;                         /* mov w0, #0 */
            w[n++] = 0xd65f03c0u;                         /* ret */
            w[n++] = 0xb940382au;                         /* ldr w10, [x1, #0x38] */
            w[n++] = 0;
            w[2] = 0x36000000u | (3u << 5) | 16u | (7u << 19);
            if (emit_b(w, 6, at + 24, back) < 0) { failed = 1; break; }
            n = 7;
        } else if (site[s].kind == 4) {
            w[n++] = adrp_reg(16, at, flag);
            w[n++] = 0xb9405210u;
            w[n++] = 0x36780050u;
            w[n++] = 0xa9bf03feu;                         /* stp x30, x0, [sp, #-16]! */
            int bl = n;
            n = emit_bl(w, n, at + (uint64_t)n * 4, botw_horse_ride);
            w[n++] = 0xa8c103feu;                         /* ldp x30, x0, [sp], #16 */
            w[2] = 0x36000000u | ((uint32_t)(n - 2) << 5) | 16u | (7u << 19);   /* tbz onto sub sp */
            w[n++] = 0xd10a03ffu;                         /* sub sp, sp, #0x280 */
            w[n++] = 0;
            if (n < 0 || bl < 0 || emit_b(w, n - 1, at + (uint64_t)(n - 1) * 4, back) < 0) { failed = 1; break; }
        } else if (site[s].kind == 5 || site[s].kind == 6 || site[s].kind == 7 || site[s].kind == 9 || site[s].kind == 10) {
            int enter = n;
            n = emit_frame(w, n, 0);
            int bl = n;
            void *fn = site[s].kind == 5 ? (void *)botw_horse_stick : site[s].kind == 6 ? (void *)botw_horse_play
                : site[s].kind == 7 ? (void *)botw_place_count : site[s].kind == 9 ? (void *)botw_place_icon : (void *)botw_item_flush;
            if (site[s].kind == 5) w[n++] = 0x910003e0u;   /* mov x0, sp */
            if (site[s].kind == 6) w[n++] = 0xaa1403e0u;   /* mov x0, x20 */
            if (site[s].kind == 9) w[n++] = 0xb9403e68u;   /* ldr w8, [x19, #0x3c] */
            if (site[s].kind == 7) {
                w[n++] = 0xf94023e0u;                     /* ldr x0, [sp, #0x40] saved x8 */
                w[n++] = 0xb9401c01u;                     /* ldr w1, [x0, #0x1c] */
            }
            if (site[s].kind == 9) { w[n++] = 0xaa1303e0u; w[n++] = 0x2a0803e1u; }   /* mov x0, x19; mov w1, w8 */
            n = emit_bl(w, n, at + (uint64_t)n * 4, fn);
            if (n < 0) { failed = 1; break; }
            if (site[s].kind == 6) {
                w[n++] = 0xf94023e8u;                     /* ldr x8, [sp, #0x40]: the call used x8 */
                w[n++] = 0xbd015500u;                     /* str s0, [x8, #0x154] */
                w[n++] = 0xbd00a3e0u;                     /* str s0, [sp, #0xa0] so restore keeps the new rate */
            }
            if (site[s].kind == 7 || site[s].kind == 9) {
                w[n++] = 0x2a0003e0u;                     /* orr w0, wzr, w0: the count or flags, top bits clear */
                w[n++] = 0xf90023e0u;                     /* str x0, [sp, #0x40] over saved x8 */
            }
            int rest = n;
            n = emit_frame(w, n, 1);
            if (site[s].kind == 10) w[n++] = 0xd101c3ffu; /* sub sp, sp, #0x70 */
            if (site[s].kind == 5) { (void)enter; (void)bl; (void)rest; }
            n = emit_b(w, n, at + (uint64_t)n * 4, back);
            if (n < 0) { failed = 1; break; }
            if (site[s].kind == 6) {
                /* str s0, [sp, #0xa0] so the restored s0 is the new rate. Replace the str-to-sp-0 above. */
            }
        } else if (site[s].kind == 8) {
            w[n++] = 0x1a9f116bu;                         /* csel w11, w11, wzr, ne */
            int enter = n;
            n = emit_frame(w, n, 0);
            w[n++] = 0x2a0b03e1u;                         /* mov w1, w11 */
            n = emit_bl(w, n, at + (uint64_t)n * 4, botw_place_travel);
            w[n++] = 0xb9005be0u;                         /* str w0, [sp, #0x58] saved w11 */
            n = emit_frame(w, n, 1);
            n = emit_b(w, n, at + (uint64_t)n * 4, back);
            (void)enter;
            if (n < 0) { failed = 1; break; }
        }
        if (n < 0 || g_cave_used + (size_t)n * 4 > 0x4000) { failed = 1; break; }
        memcpy(g_cave + g_cave_used, w, (size_t)n * 4);
        uint32_t b = 0;
        if (emit_b(&b, 0, from, at) < 0) { failed = 1; break; }
        put_word(m, site[s].off, b, "extra cheat");
        g_cave_used += (size_t)n * 4;
        (void)from;
    }
    sys_icache_invalidate(g_cave, 0x4000);
    pthread_jit_write_protect_np(1);
    if (failed) fprintf(stderr, "[botw] extra cheats: a site did not match; that one stays as shipped\n");
    else { atomic_store(&g_extra_ok, 1); fprintf(stderr, "[botw] extra cheats: silent, day length, horse, map markers, items (%zu bytes)\n", g_cave_used); }
}
