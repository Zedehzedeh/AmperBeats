/* SPDX-License-Identifier: MPL-2.0 */
/* AmperBeats: 8-Spur-Sample-Groovebox fuer den M-VAVE FM-1, inspiriert vom Elektron Digitakt. Auf fm1-base. */
#pragma once
#include <stdint.h>
#include "plat.h"
#include "variant.h"                     /* oeffentlich / eigene Fassung: Sprache, Regler-Ansicht */

#define APP_NAME "AmperBeats"

#define APP_SPLASH_RGB RGB(242, 120, 72)
#define APP_BLOCK 256u
#define APP_TOUCH                        /* Anschlagstaerke der Tasten (lib/touch.h) */
#define APP_TICK_FAST                    /* 10 kHz: der MIDI-Takt geht per plat_midi_rt puenktlich raus */
void app_tick_fast(void);

#define FM1B_ERASE_SLICED 1               /* Loeschen in kurzen Stuecken: der Klang laeuft beim Speichern weiter */
enum { OBJ_SETTINGS, OBJ_PANEL, OBJ_BLE, OBJ_PAT0, OBJ_PAT1, OBJ_LOCK, OBJ_NOBJ };   /* OBJ_PAT0/1: je 8 Muster */
#define APP_STORE_MAP {0xFC000u, 0xDC000u, 0xDE000u, 0xD8000u, 0xDA000u, 0xE5000u}   /* OBJ_LOCK: Felucca-Paar 0xE5000 */

void app_init(void);
void app_render(int32_t *lr, uint32_t n, uint32_t master_q12);
void app_panic(void);
void app_ui_init(void);
void app_frame(void);
void app_input_only(void);
void app_say(const char *a, const char *b);

#define APP_VERSION "1.0"

/* die Sample-Bank als Datei fuer den Rechner (Companion: docs/COMPANION.md; die Sample-Werkstatt schreibt sie) */
#define APP_FILES
int app_file(uint32_t i, plat_file_info_t *f);
int app_file_read(uint32_t i, uint32_t off, uint8_t *dst, uint32_t n);
int app_file_begin(uint32_t i, uint32_t size);
int app_file_write(uint32_t i, uint32_t off, const uint8_t *src, uint32_t n);
int app_file_commit(uint32_t i, uint32_t size, uint32_t crc);
int app_file_delete(uint32_t i);
int app_file_busy(void);

#define APP_HOST_EXPECT
int app_expect(const char *what, int *got);
