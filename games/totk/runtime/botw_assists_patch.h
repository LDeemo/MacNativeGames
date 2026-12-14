/* Breath of the Wild 1.9.0 assists. Included once from game_patches_botw.c, after g_capture_stub, inside
   GAME_BOTW190. The behaviour is Savage Wind's (runtime/assists.c, runtime/rupees.c, tools/patches.py): the same
   1.9.0 instructions, checked before anything is written. Each site becomes one branch to a veneer in the zero
   padding after the UI-capture stub (still before the frame-step data page). A miss, or no room there, leaves the
   game as shipped and the settings rows say this version has no assists.
   The flag word is one uint32 at data page +0x50 (the frame ratio is +0, the aspect +0x20, the field of view
   +0x48/+0x4c). The veneers read it, so a switch takes effect on the next use. */
#ifdef GAME_BOTW190
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "botw_assists.h"

/* The instructions these veneers replace. scripts/patch_sites.py reserves each one (a mod on it stops the start). */
static const struct { uint32_t off, original; } g_assist_site[] = {
    {0xcc7430u, 0xbd00a668u},   /* str s8, [x19, #0xa4]: the stamina setter's store */
    {0xd93814u, 0xd101c3ffu},   /* sub sp, sp, #0x70: the pouch taking arrows for a bow */
    {0xd93d50u, 0xb9002174u},   /* str w20, [x11, #0x20]: an equipped item's value */
    {0xcc4e70u, 0xb90002b9u},   /* str w25, [x21]: Link's life, at the end of his damage handling */
    {0xcc4da4u, 0xb90002a8u},   /* str w8, [x21]: Link's life, the path that takes one quarter heart */
    {0xb9542cu, 0x4b090108u},   /* sub w8, w8, w9: one hit's cost off a life */
};

enum { ASSIST_WORD = 0x50 };
enum { ASSIST_WEAPON_RET = 0x7b0a08u };   /* the instruction after the weapon update's call of the life method */
enum { ASSIST_LINK_RET = 0xcc4e54u };     /* the instruction after Link's damage handling calls it */
enum { ASSIST_RUPEE_MAX = 9999, ASSIST_RUPEE_HASH = 0x23149bf8u, ASSIST_S32_HASH = 0x2906f327u };

extern uint64_t runtime_heap_base(void);
extern void runtime_guest_committed(uint64_t *heap_bytes, uint64_t *alias_mapped);

static _Atomic uint32_t g_assist_flags;
static _Atomic uint32_t *g_assist_word;
static int g_assist_ok;
static _Atomic uintptr_t g_assist_main, g_assist_main_end;

static uint32_t assist_tbz(unsigned rt, unsigned bit, int imm) {
    return 0x36000000u | (bit & 32 ? 0x80000000u : 0) | ((bit & 31u) << 19) | ((imm & 0x3fff) << 5) | (rt & 31u);
}
static uint32_t assist_bcond(unsigned cond, int imm) {
    return 0x54000000u | ((imm & 0x7ffff) << 5) | (cond & 15u);
}
static uint32_t assist_add(unsigned rd, unsigned rn, unsigned imm12) {
    return 0x91000000u | ((imm12 & 0xfffu) << 10) | ((rn & 31u) << 5) | (rd & 31u);
}
static uint32_t assist_ldr_w(unsigned rt, unsigned rn, unsigned off) {
    return 0xb9400000u | (((off / 4) & 0xfffu) << 10) | ((rn & 31u) << 5) | (rt & 31u);
}
static uint32_t assist_ldr_x(unsigned rt, unsigned rn, unsigned off) {
    return 0xf9400000u | (((off / 8) & 0xfffu) << 10) | ((rn & 31u) << 5) | (rt & 31u);
}
static uint32_t assist_cmp_w(unsigned rn, unsigned rm) {
    return 0x6b00001fu | ((rm & 31u) << 16) | ((rn & 31u) << 5);
}
static uint32_t assist_cmp_x(unsigned rn, unsigned rm) {
    return 0xeb00001fu | ((rm & 31u) << 16) | ((rn & 31u) << 5);
}
static uint32_t assist_mov_w(unsigned rd, unsigned rm) {
    return 0x2a0003e0u | ((rm & 31u) << 16) | (rd & 31u);
}
static uint32_t assist_cmp_imm(unsigned rn, unsigned imm) {
    return 0x7100001fu | ((imm & 0xfffu) << 10) | ((rn & 31u) << 5);
}
static int assist_branch_ok(uint64_t site, uint64_t target) {
    int64_t delta = (int64_t)target - (int64_t)site;
    return (delta & 3) == 0 && delta >= -(1 << 27) && delta < (1 << 27);
}

/* ---- infinite rupees: the wallet flag on the game's heap, not a code site (Savage Wind runtime/rupees.c) ---- */
static int assist_in_main(uint64_t p) {
    uintptr_t lo = atomic_load(&g_assist_main), hi = atomic_load(&g_assist_main_end);
    return hi && p >= lo && p + 8 <= hi && (p & 7) == 0;
}
static uint32_t assist_rd32(uintptr_t p) { return *(volatile uint32_t *)p; }
static uint64_t assist_rd64(uintptr_t p) { return *(volatile uint64_t *)p; }

static uint64_t assist_s32_class(uintptr_t lo, uintptr_t hi) {
    for (uintptr_t p = ((lo + 0x1c + 7) & ~(uintptr_t)7) - 4; p + 4 <= hi; p += 8) {
        if (p < lo + 0x1c) continue;
        if (assist_rd32(p) != ASSIST_S32_HASH) continue;
        uint64_t vt = assist_rd64(p - 0x1c);
        if (assist_in_main(vt)) return vt;
    }
    return 0;
}
static uintptr_t assist_find_rupees(uint64_t vt, uintptr_t lo, uintptr_t hi) {
    for (uintptr_t p = (lo + 7) & ~(uintptr_t)7; p + 0x28 <= hi; p += 8)
        if (assist_rd64(p) == vt && assist_rd32(p + 0x1c) == ASSIST_RUPEE_HASH) return p;
    return 0;
}
static int assist_still_rupees(uintptr_t obj, uint64_t vt, uintptr_t lo, uintptr_t hi) {
    return obj >= lo && obj + 0x28 <= hi && assist_rd64(obj) == vt && assist_rd32(obj + 0x1c) == ASSIST_RUPEE_HASH;
}

static uintptr_t g_rupee_obj;
static uint64_t g_rupee_vt;
static void *assist_rupee_thread(void *arg) {
    (void)arg;
    for (;;) {
        if (atomic_load(&g_assist_flags) & BOTW_ASSIST_RUPEES) {
            uint64_t bytes = 0, alias = 0;
            runtime_guest_committed(&bytes, &alias);
            uintptr_t base = (uintptr_t)runtime_heap_base();
            if (base && bytes >= 0x28) {
                uintptr_t hi = base + (uintptr_t)bytes;
                if (!assist_still_rupees(g_rupee_obj, g_rupee_vt, base, hi)) {
                    if (!g_rupee_vt) g_rupee_vt = assist_s32_class(base, hi);
                    g_rupee_obj = g_rupee_vt ? assist_find_rupees(g_rupee_vt, base, hi) : 0;
                    if (g_rupee_obj) fprintf(stderr, "[botw] assists: the rupee count is at %#lx\n", (unsigned long)g_rupee_obj);
                }
                if (g_rupee_obj && (int32_t)assist_rd32(g_rupee_obj + 0x18) < ASSIST_RUPEE_MAX)
                    *(volatile uint32_t *)(g_rupee_obj + 0x18) = ASSIST_RUPEE_MAX;
            }
        }
        struct timespec step = {.tv_sec = 5};
        nanosleep(&step, NULL);
    }
}
static void assist_rupee_start(void) {
    static int started;
    if (started) return;
    started = 1;
    pthread_t thread;
    if (pthread_create(&thread, NULL, assist_rupee_thread, NULL) == 0) pthread_detach(thread);
    else started = 0;
}

int botw_assist_available(void) { return g_assist_ok; }
int botw_assist_on(unsigned bit) { return (atomic_load(&g_assist_flags) & bit) != 0; }
void botw_assist_set(unsigned bit, int on) {
    uint32_t next = atomic_load(&g_assist_flags);
    next = on ? next | bit : next & ~bit;
    atomic_store(&g_assist_flags, next);
    if (g_assist_word) atomic_store(g_assist_word, next);
    if (on && bit == BOTW_ASSIST_RUPEES) assist_rupee_start();
}
void botw_assist_reset(void) {
    atomic_store(&g_assist_flags, 0);
    if (g_assist_word) atomic_store(g_assist_word, 0);
}
void botw_assist_save(void) {
    static const struct { const char *name; unsigned bit; } names[] = {
        {"stamina", BOTW_ASSIST_STAMINA}, {"arrows", BOTW_ASSIST_ARROWS}, {"wear", BOTW_ASSIST_WEAR},
        {"god", BOTW_ASSIST_GOD}, {"onehit", BOTW_ASSIST_ONEHIT}, {"rupees", BOTW_ASSIST_RUPEES},
        {"silent", BOTW_ASSIST_SILENT}, {"horse", BOTW_ASSIST_HORSE}, {"places", BOTW_ASSIST_PLACES},
    };
    char line[192] = "";
    size_t n = 0;
    uint32_t flags = atomic_load(&g_assist_flags);
    for (size_t i = 0; i < sizeof names / sizeof names[0]; i++)
        if (flags & names[i].bit) n += (size_t)snprintf(line + n, sizeof line - n, "%s%s", n ? " " : "", names[i].name);
    runtime_setting_save("assists.txt", n ? line : "none", "assists");
}
void botw_assist_load(void) {
    static const struct { const char *name; unsigned bit; } names[] = {
        {"stamina", BOTW_ASSIST_STAMINA}, {"arrows", BOTW_ASSIST_ARROWS}, {"wear", BOTW_ASSIST_WEAR},
        {"god", BOTW_ASSIST_GOD}, {"onehit", BOTW_ASSIST_ONEHIT}, {"rupees", BOTW_ASSIST_RUPEES},
        {"silent", BOTW_ASSIST_SILENT}, {"horse", BOTW_ASSIST_HORSE}, {"places", BOTW_ASSIST_PLACES},
    };
    char line[192];
    if (!runtime_setting_word("assists.txt", line, sizeof line)) return;
    uint32_t flags = 0;
    for (char *w = strtok(line, " \t\r\n"); w; w = strtok(NULL, " \t\r\n"))
        for (size_t i = 0; i < sizeof names / sizeof names[0]; i++)
            if (!strcmp(w, names[i].name)) flags |= names[i].bit;
    atomic_store(&g_assist_flags, flags);
    if (g_assist_word) atomic_store(g_assist_word, flags);
    if (flags & BOTW_ASSIST_RUPEES) assist_rupee_start();
}

/* One veneer. `at` is its first word's offset in main; words are appended to out. Returns the entry offset. */
static void assist_emit_adrp_ldr(uint32_t *out, int *n, uint64_t at, uintptr_t base, uint64_t data) {
    uint32_t start = (uint32_t)*n;
    out[(*n)++] = adrp_reg(16, base + at + 4u * (uint64_t)start, base + data);
    out[(*n)++] = assist_ldr_w(16, 16, ASSIST_WORD);
}
/* Where a tbz or b.cond in the veneer lands, or -1 when the word is not one of those. */
static int assist_dest(uint32_t insn, int at) {
    int imm;
    if ((insn & 0x7e000000u) == 0x36000000u) {
        imm = (int)((insn >> 5) & 0x3fffu);
        if (imm & 0x2000) imm -= 0x4000;
    } else if ((insn & 0xff000010u) == 0x54000000u) {
        imm = (int)((insn >> 5) & 0x7ffffu);
        if (imm & 0x40000) imm -= 0x80000;
    } else return -1;
    return at + imm;
}

static void botw_assist_install(Module *m) {
    /* The wallet scan compares a class pointer with this image. Set it before any return so infinite rupees still
       runs when a code site does not match. */
    atomic_store(&g_assist_main, (uintptr_t)m->base);
    atomic_store(&g_assist_main_end, (uintptr_t)m->base + m->size);
    if (atomic_load(&g_assist_flags) & BOTW_ASSIST_RUPEES) assist_rupee_start();
    if (ios_code()) return;
    uint64_t data = (m->file_size + 0x3fff) & ~0x3fffULL;
    if (data + 0x4000 != m->size) {
        fprintf(stderr, "[botw] assists: no frame-step data page; the game is as shipped\n");
        return;
    }
    for (size_t i = 0; i < sizeof g_assist_site / sizeof g_assist_site[0]; i++) {
        uint32_t w = 0;
        memcpy(&w, m->base + g_assist_site[i].off, 4);
        if (w != g_assist_site[i].original) {
            fprintf(stderr, "[botw] assists main+%#x: found %08x expected %08x; the game is as shipped\n",
                    g_assist_site[i].off, w, g_assist_site[i].original);
            return;
        }
    }
    /* Past the font stub (at the aligned file end) and the capture stub (96 bytes later, 33 words). */
    uint64_t tail = ((m->file_size + 15) & ~15ULL) + 96 + sizeof g_capture_stub;
    uint64_t stub = (tail + 15) & ~15ULL;
    enum { MAX_WORDS = 80 };
    uint32_t words[MAX_WORDS];
    int n = 0;
    uintptr_t base = (uintptr_t)m->base;
    enum {
        ASSIST_BACK_STAMINA = 0xcc7434u, ASSIST_BACK_ARROWS = 0xd93818u, ASSIST_BACK_WEAR = 0xd93d54u,
        ASSIST_BACK_GOD = 0xcc4e74u, ASSIST_BACK_TICK = 0xcc4da8u, ASSIST_BACK_LIFE = 0xb95430u,
    };
    const uint64_t back[6] = {ASSIST_BACK_STAMINA, ASSIST_BACK_ARROWS, ASSIST_BACK_WEAR, ASSIST_BACK_GOD, ASSIST_BACK_TICK, ASSIST_BACK_LIFE};

    /* Stamina: x16 and s0 are dead (the function returns). A lower value is not stored. */
    int st = n;
    assist_emit_adrp_ldr(words, &n, stub, base, data);
    words[n++] = assist_tbz(16, 0, 5);                         /* bit 0 clear -> store */
    words[n++] = 0xbd40a660u;                                  /* ldr s0, [x19, #0xa4] */
    words[n++] = 0x1e202100u;                                  /* fcmp s8, s0 */
    words[n++] = assist_bcond(5, 2);                           /* b.pl store */
    words[n++] = 0;                                            /* b back, filled once stub is final */
    words[n++] = g_assist_site[0].original;                    /* str s8, [x19, #0xa4] */
    words[n++] = 0;
    int st_skip = st + 6, st_store = st + 8;

    /* Arrows: at the function's entry, so ret leaves the caller's arrows in place. */
    int ar = n;
    assist_emit_adrp_ldr(words, &n, stub, base, data);
    words[n++] = assist_tbz(16, 1, 2);
    words[n++] = 0xd65f03c0u;                                  /* ret */
    words[n++] = g_assist_site[1].original;                    /* sub sp, sp, #0x70 */
    words[n++] = 0;

    /* Durability: spill x16. Type 2 is an arrow count, which this leaves alone. A lower value is not stored. */
    int wr = n;
    words[n++] = 0xf81f0ff0u;                                  /* str x16, [sp, #-16]! */
    assist_emit_adrp_ldr(words, &n, stub, base, data);
    words[n++] = assist_tbz(16, 2, 8);                         /* wear off -> store */
    words[n++] = assist_cmp_imm(22, 2);
    words[n++] = assist_bcond(0, 6);                           /* b.eq store */
    words[n++] = assist_ldr_w(16, 11, 0x20);
    words[n++] = assist_cmp_w(20, 16);
    words[n++] = assist_bcond(10, 3);                          /* b.ge store */
    words[n++] = 0xf84107f0u;                                  /* ldr x16, [sp], #16 */
    words[n++] = 0;                                            /* b back, the store skipped */
    words[n++] = 0xf84107f0u;
    words[n++] = g_assist_site[2].original;
    words[n++] = 0;

    /* God mode, the store of w25. The local copy the function keeps is at sp+0xc; the spill moves it to sp+0x1c. */
    int gd = n;
    words[n++] = 0xf81f0ff0u;
    assist_emit_adrp_ldr(words, &n, stub, base, data);
    words[n++] = assist_tbz(16, 3, 6);
    words[n++] = assist_ldr_w(16, 21, 0);
    words[n++] = assist_cmp_w(25, 16);
    words[n++] = assist_bcond(10, 3);                          /* b.ge store */
    words[n++] = assist_mov_w(25, 16);
    words[n++] = 0xb9001ff9u;                                  /* str w25, [sp, #0x1c] */
    words[n++] = 0xf84107f0u;
    words[n++] = g_assist_site[3].original;
    words[n++] = 0;

    /* God mode, the one-quarter path. */
    int tk = n;
    words[n++] = 0xf81f0ff0u;
    assist_emit_adrp_ldr(words, &n, stub, base, data);
    words[n++] = assist_tbz(16, 3, 5);
    words[n++] = assist_ldr_w(16, 21, 0);
    words[n++] = assist_cmp_w(8, 16);
    words[n++] = assist_bcond(10, 2);
    words[n++] = assist_mov_w(8, 16);
    words[n++] = 0xf84107f0u;
    words[n++] = g_assist_site[4].original;
    words[n++] = 0;

    /* A life's hit. The function's prologue is the only stack change on a path that reaches here (the add sp that
       restores the frame is an early return), so the caller's return address is still at sp+0x28, and at sp+0x38
       after the spill below. It is the instruction after the call: a weapon's update returns to main+0x7b0a08,
       Link's damage handling to main+0xcc4e54. Link's hearts are left to the two stores above. A cost of zero or
       less is left alone. One-hit kill makes any other life pay its whole remaining value. */
    int lf = n;
    words[n++] = 0xa9bf47f0u;                                  /* stp x16, x17, [sp, #-16]! */
    words[n++] = assist_ldr_x(16, 31, 0x38);                   /* the saved return address */
    words[n++] = adrp_reg(17, base + stub + 4u * (uint64_t)(lf + 2), base + ASSIST_WEAPON_RET);
    words[n++] = assist_add(17, 17, (base + ASSIST_WEAPON_RET) & 0xfff);
    words[n++] = assist_cmp_x(16, 17);
    words[n++] = assist_bcond(0, 12);                          /* b.eq weapon */
    words[n++] = adrp_reg(17, base + stub + 4u * (uint64_t)(lf + 6), base + ASSIST_LINK_RET);
    words[n++] = assist_add(17, 17, (base + ASSIST_LINK_RET) & 0xfff);
    words[n++] = assist_cmp_x(16, 17);
    words[n++] = assist_bcond(0, 12);                          /* b.eq finish */
    words[n++] = adrp_reg(17, base + stub + 4u * (uint64_t)(lf + 10), base + data);
    words[n++] = assist_ldr_w(17, 17, ASSIST_WORD);
    words[n++] = assist_tbz(17, 5, 9);                         /* one-hit off -> finish */
    words[n++] = assist_cmp_imm(9, 0);
    words[n++] = assist_bcond(13, 7);                          /* b.le finish: no cost, or a heal */
    words[n++] = assist_mov_w(9, 8);                           /* the whole life */
    words[n++] = 0;                                            /* b finish */
    words[n++] = adrp_reg(17, base + stub + 4u * (uint64_t)(lf + 17), base + data);
    words[n++] = assist_ldr_w(17, 17, ASSIST_WORD);
    words[n++] = assist_tbz(17, 2, 2);                         /* wear off -> finish */
    words[n++] = assist_mov_w(9, 31);                          /* mov w9, wzr */
    words[n++] = 0xa8c147f0u;                                  /* ldp x16, x17, [sp], #16 */
    words[n++] = g_assist_site[5].original;                    /* sub w8, w8, w9 */
    words[n++] = 0;                                            /* b back */
    int lf_finish = lf + 21, lf_b1 = lf + 16;

    int layout = assist_dest(words[st + 2], st + 2) == st + 7 && words[st + 7] == g_assist_site[0].original
        && assist_dest(words[st + 5], st + 5) == st + 7
        && assist_dest(words[ar + 2], ar + 2) == ar + 4 && words[ar + 4] == g_assist_site[1].original
        && assist_dest(words[wr + 3], wr + 3) == wr + 11 && assist_dest(words[wr + 5], wr + 5) == wr + 11
        && assist_dest(words[wr + 8], wr + 8) == wr + 11 && words[wr + 12] == g_assist_site[2].original
        && assist_dest(words[gd + 3], gd + 3) == gd + 9 && assist_dest(words[gd + 6], gd + 6) == gd + 9
        && words[gd + 10] == g_assist_site[3].original
        && assist_dest(words[tk + 3], tk + 3) == tk + 8 && assist_dest(words[tk + 6], tk + 6) == tk + 8
        && words[tk + 9] == g_assist_site[4].original
        && assist_dest(words[lf + 5], lf + 5) == lf + 17 && assist_dest(words[lf + 9], lf + 9) == lf_finish
        && assist_dest(words[lf + 12], lf + 12) == lf_finish && assist_dest(words[lf + 14], lf + 14) == lf_finish
        && assist_dest(words[lf + 19], lf + 19) == lf_finish && words[lf + 22] == g_assist_site[5].original
        && n == lf + 24;
    if (!layout) {
        fprintf(stderr, "[botw] assists: the veneer layout does not line up; the game is as shipped\n");
        return;
    }
    if (n > MAX_WORDS || stub + (uint64_t)n * 4 > data) {
        fprintf(stderr, "[botw] assists: no room after the capture stub (%d words, main+%#llx); the game is as shipped\n",
                n, (unsigned long long)stub);
        return;
    }
    for (uint64_t i = 0; i < (uint64_t)n * 4; i++) if (m->base[stub + i]) {
        fprintf(stderr, "[botw] assists: main+%#llx is not empty padding; the game is as shipped\n",
                (unsigned long long)(stub + i));
        return;
    }
    /* Fill the branches back into the game, and the one inside the life veneer, now that every index is known. */
    uint64_t entries[6] = {stub + (uint64_t)st * 4u, stub + (uint64_t)ar * 4u, stub + (uint64_t)wr * 4u,
                           stub + (uint64_t)gd * 4u, stub + (uint64_t)tk * 4u, stub + (uint64_t)lf * 4u};
    uint64_t backs[8] = {
        stub + (uint64_t)st_skip * 4u, back[0], stub + (uint64_t)st_store * 4u, back[0],
        stub + (uint64_t)(ar + 5) * 4u, back[1], stub + (uint64_t)(wr + 10) * 4u, back[2],
    };
    if (!assist_branch_ok(backs[0], backs[1]) || !assist_branch_ok(backs[2], backs[3])
        || !assist_branch_ok(backs[4], backs[5]) || !assist_branch_ok(backs[6], backs[7])
        || !assist_branch_ok(stub + (uint64_t)(wr + 13) * 4u, back[2])
        || !assist_branch_ok(stub + (uint64_t)(gd + 11) * 4u, back[3])
        || !assist_branch_ok(stub + (uint64_t)(tk + 10) * 4u, back[4])
        || !assist_branch_ok(stub + (uint64_t)lf_b1 * 4u, stub + (uint64_t)lf_finish * 4u)
        || !assist_branch_ok(stub + (uint64_t)(lf + 23) * 4u, back[5])) {
        fprintf(stderr, "[botw] assists: a veneer branch does not reach; the game is as shipped\n");
        return;
    }
    words[st_skip] = branch_to(stub + (uint64_t)st_skip * 4u, back[0]);
    words[st_store] = branch_to(stub + (uint64_t)st_store * 4u, back[0]);
    words[ar + 5] = branch_to(stub + (uint64_t)(ar + 5) * 4u, back[1]);
    words[wr + 10] = branch_to(stub + (uint64_t)(wr + 10) * 4u, back[2]);
    words[wr + 13] = branch_to(stub + (uint64_t)(wr + 13) * 4u, back[2]);
    words[gd + 11] = branch_to(stub + (uint64_t)(gd + 11) * 4u, back[3]);
    words[tk + 10] = branch_to(stub + (uint64_t)(tk + 10) * 4u, back[4]);
    words[lf_b1] = branch_to(stub + (uint64_t)lf_b1 * 4u, stub + (uint64_t)lf_finish * 4u);
    words[lf + 23] = branch_to(stub + (uint64_t)(lf + 23) * 4u, back[5]);
    for (int i = 0; i < 6; i++) if (!assist_branch_ok(g_assist_site[i].off, entries[i])) {
        fprintf(stderr, "[botw] assists: a branch from main+%#x does not reach the veneer; the game is as shipped\n",
                g_assist_site[i].off);
        return;
    }
    put_words(m, stub, words, (size_t)n, "assist veneers");
    for (int i = 0; i < 6; i++) put_word(m, g_assist_site[i].off, branch_to(g_assist_site[i].off, entries[i]), "assist");
    g_assist_word = (_Atomic uint32_t *)(void *)(m->base + data + ASSIST_WORD);
    atomic_store(g_assist_word, atomic_load(&g_assist_flags));
    g_assist_ok = 1;
    if (atomic_load(&g_assist_flags) & BOTW_ASSIST_RUPEES) assist_rupee_start();
    fprintf(stderr, "[botw] assists: stamina, arrows, durability, god mode, one-hit kill, rupees "
            "(veneers at main+%#llx, %d words; switches on the effects page, assists.txt)\n",
            (unsigned long long)stub, n);
}
#endif
