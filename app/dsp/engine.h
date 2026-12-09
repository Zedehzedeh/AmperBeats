/* SPDX-License-Identifier: MPL-2.0 */
/* Klangerzeugung: 8 Sample-Spuren (je eine Stimme), Filter, Lautstaerke-Huellkurve, Uebersteuerung.
 * Alle eng_*-Aufrufe ausser eng_get/eng_sounding nur aus dem Audio-Interrupt (app_render). */
#pragma once
#include <stdint.h>

#define ENG_TRACKS 8u
#define ENG_SR 44100.0f

void eng_init(void);
void eng_note_on(uint32_t track, int32_t semis, uint32_t vel);   /* semis: Abstand zu C4 (Note 60) */
void eng_note_off(uint32_t track);
void eng_cc(uint32_t track, uint32_t cc, uint32_t val);           /* Digitakt-CC, Wert 0..127 */
void eng_render(float *lr, uint32_t n);                           /* n Stereo-Frames, -1..1 */

uint32_t eng_get(uint32_t track, uint32_t cc);                    /* gespeicherter CC-Wert (Anzeige) */

/* Effekte (Digitakt-Kanal 9): Delay CC 85-92, Hall CC 24-31 */
void eng_fx_cc(uint32_t cc, uint32_t val);
uint32_t eng_fx_get(uint32_t cc);
void eng_set_bpm(float bpm);                                      /* fuer die Delay-Zeit */
/* Delay-Zeit als Notenwert: 18 Werte, nach Laenge sortiert (1/32-Triole .. punktierte Ganze). Im Speicher
 * (eng_fx_get(85)) steht der Index; ein CC 85 von aussen (Digitakt: 128stel-Noten) springt zum naechsten Wert. */
#define ENG_DLY_N 18u
#define ENG_DLY_DEFAULT 10u                                       /* 1/4 */
void eng_dly_set(uint32_t idx);
const char *eng_dly_name(uint32_t idx);                           /* "1/8T", "1/8.", "1/8" */
uint32_t eng_dly_kind(uint32_t idx);                              /* 0 normal, 1 Triole, 2 punktiert */
uint32_t eng_dly_ms(uint32_t idx, uint32_t bpm, uint32_t *halved);/* gespielte Zeit; halved: wie oft halbiert */
int eng_sounding(uint32_t track);
/* die Sample-Bank im Flash (0: keine; die Test-Klaenge spielen). CC 19 waehlt je Spur den Platz (0..126). */
void eng_bank_set(const uint8_t *bank);                           /* nur eine gepruefte Bank */
uint32_t eng_bank_count(void);
uint32_t eng_sample_slots(void);                                  /* Bank: ihre Plaetze; sonst die 8 Test-Klaenge */
uint32_t eng_sample_ms(uint32_t track);                           /* Laenge des Samples der Spur (ms) */
void eng_bank_name(uint32_t idx, char *dst13);
const char *eng_flt_name(uint32_t cc76);                          /* Filtertyp: LP2 LP1 HP1 HP2 BP BS PK */
const char *eng_sample_name(uint32_t track);
/* LFO je Spur (Digitakt-CCs): 102 Tempo (Notenwert), 104 Fade (64 aus), 105 Ziel, 106 Welle, 107 Startpunkt,
 * 108 Modus, 109 Tiefe (64 = 0). Ziele: TON FILTER RESO LAUT PAN DELAY HALL START BITS. */
#define ENG_LFO_N 16u
#define ENG_LFO_DEST 9u
const char *eng_lfo_name(uint32_t cc102);
uint32_t eng_lfo_ms(uint32_t cc102, uint32_t bpm);

/* Master-Kompressor: 0 Schwelle, 1 Ratio (0..3: 2:1 4:1 8:1 MAX), 2 Attack, 3 Release, 4 Makeup, 5 Mix,
 * 6 Sidechain (0 aus, 1..8 Spur). Werte sonst 0..127. */
#define ENG_CMP_N 7u
void eng_comp_set(uint32_t i, uint32_t v);
uint32_t eng_comp_get(uint32_t i);
uint32_t eng_comp_gr10(void);                                     /* jetzige Absenkung in 0,1 dB */
float eng_comp_thr_db(uint32_t v);
float eng_comp_atk_ms(uint32_t v);
float eng_comp_rel_ms(uint32_t v);
float eng_comp_makeup_db(uint32_t v);
