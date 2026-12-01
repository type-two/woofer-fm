/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Charles Vestal */
/* WOOFER: a bass synth that is a dog (dog_voice.h has the voice, docs/MANUAL.md the controls). Started from
 * fm1-base's template. This header is the app's half of the contract with the platform (device/unity.c,
 * host/plat_host.c). */
#pragma once
#include <stdint.h>
#include "plat.h"

#define APP_NAME "WOOFER"
#define APP_SPLASH_RGB RGB(232, 150, 60)
#define APP_BLOCK 256u                   /* frames per audio block: 5.8 ms at 44.1 kHz */
#define APP_TOUCH                        /* velocity and pressure from the keys (lib/touch.h) */

/* the store: the settings (the sound, the pace), the panel calibration (the platform's), Bluetooth's slot (unused: no
 * Bluetooth in this firmware, the slot kept so the map matches the starter's) and the eight walks; their flash
 * offsets, two sectors each */
enum { OBJ_SETTINGS, OBJ_PANEL, OBJ_BLE, OBJ_WALKS, OBJ_NOBJ };
#define APP_STORE_MAP {0xFC000u, 0xDC000u, 0xDE000u, 0xDA000u}

/* the contract: the platform calls these */
void app_init(void);                     /* boot: the engine, then the saved settings (or defaults) */
void app_render(int32_t *lr, uint32_t n, uint32_t master_q12);   /* audio interrupt: n stereo frames, 24-bit */
void app_panic(void);                    /* silence now (before an update rewrites the flash) */
void app_ui_init(void);                  /* the first screen, after the splash */
void app_frame(void);                    /* the UI: input and a redraw, about 60 times a second */
void app_input_only(void);               /* between frames: input only */
void app_say(const char *a, const char *b);   /* a short message on the screen and to a screen reader */

/* the host simulator's checks (host/plat_host.c "expect"): app.c app_expect lists them */
#define APP_HOST_EXPECT
int app_expect(const char *what, int *got);
#define APP_HOST_REBOOT                  /* a reboot forgets what RAM held: the screen, the hand, TEACH, the walk's place */
void app_host_reboot(void);
