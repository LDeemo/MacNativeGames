/* Breath of the Wild 1.9.0 assists (the effects page's 辅助功能 rows). Declared here; defined in
   botw_assists_patch.h, which game_patches_botw.c includes once. */
#pragma once
#include <stdint.h>

enum {
    BOTW_ASSIST_STAMINA = 1u << 0,   /* the stamina wheel never falls */
    BOTW_ASSIST_ARROWS  = 1u << 1,   /* a shot does not take arrows; one arrow is still required to shoot */
    BOTW_ASSIST_WEAR    = 1u << 2,   /* weapons, bows and shields lose no durability */
    BOTW_ASSIST_GOD     = 1u << 3,   /* Link's hearts do not fall */
    BOTW_ASSIST_RUPEES  = 1u << 4,   /* the wallet is kept at 9999 */
    BOTW_ASSIST_ONEHIT  = 1u << 5,   /* an enemy's life is cleared by one hit */
};

int botw_assist_available(void);                 /* 1 after the 1.9.0 sites were patched */
int botw_assist_on(unsigned bit);                /* BOTW_ASSIST_* */
void botw_assist_set(unsigned bit, int on);      /* at once, while the game runs */
void botw_assist_load(void);                     /* assists.txt, next to controls.txt */
void botw_assist_save(void);
void botw_assist_reset(void);                    /* every switch off; the caller removes the file */
