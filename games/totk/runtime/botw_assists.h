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
    BOTW_ASSIST_SILENT  = 1u << 6,   /* Link's noise channel 1 stays at zero */
    BOTW_ASSIST_HORSE   = 1u << 7,   /* a ridden horse does not stop on obstacles, and steers harder */
    BOTW_ASSIST_PLACES  = 1u << 8,   /* the map shows every shrine, tower, stable and lab */
};

int botw_assist_available(void);                 /* 1 after the 1.9.0 sites were patched */
int botw_assist_on(unsigned bit);                /* BOTW_ASSIST_* */
void botw_assist_set(unsigned bit, int on);      /* at once, while the game runs */
void botw_assist_load(void);                     /* assists.txt, next to controls.txt */
void botw_assist_save(void);
void botw_assist_reset(void);                    /* every switch off; the caller removes the file */

/* Time, weather and blood moon. The day length is 1..4 times the game's 24 real minutes. */
void botw_world_load(void);
int botw_day_mul(void);
void botw_day_mul_set(int mul);
int botw_time_freeze(void);
void botw_time_freeze_set(int on);
int botw_time_hour(void);                        /* 0..23, or 12 before the world is up */
void botw_time_set_hour(int hour);
int botw_weather(void);
void botw_weather_set(int which);
int botw_blood_pending(void);
void botw_blood_request(void);
void botw_panel_set(int open);
int botw_extra_ready(void);                      /* the code cave and the new sites were patched */
void botw_item_ask(const char *actor, int count, int stack, int gear_value);
