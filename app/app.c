/* SPDX-License-Identifier: MPL-2.0 */
/* AmperBeats (frueher FM1DT): 8 Sample-Spuren, Delay und Hall, ein 16-Schritt-Sequenzer und 16 Musterplaetze im Stil des Digitakt.
 *  - Effekte: Kanal 9 mit den Digitakt-Nummern (Delay 85-92, Hall 24-31); Anteile je Spur CC 82 / 83.
 *  - Menue FX (Taste FX, ganzer Bildschirm mit 4 Regler-Grafiken): Seite DELAY / HALL, je 4 Werte an K1-K4.
 *    Delay-Zeit in 18 Notenwerten (normal, Triole, punktiert); zu lang fuer das Tempo: halbiert.
 *    FX oeffnet das Menue, jeder weitere Druck schaltet DELAY <-> HALL um. HOME schliesst das Menue.
 *  - Menue FILTER (Taste EDIT), fuer die gewaehlte Spur: Seite FILTER (Frequenz, Resonanz, Typ, Huellkurvenstaerke)
 *    und HUELLK. (Attack, Decay, Sustain, Release der Filter-Huellkurve). Ein anderer Menue-Knopf wechselt das Menue.
 *  - Menue AMP (Taste ENV), fuer die gewaehlte Spur: Seite HUELLK. (Attack, Hold, Decay, Uebersteuerung) und
 *    PEGEL (Lautstaerke, Panorama, Delay-Anteil, Hall-Anteil).
 *  - Live-Aufnahme: REC halten + PLAY. Was gespielt wird (weisse Tasten 1-8, MIDI-Noten Kanal 1-8 und 10), landet auf
 *    dem naechsten Schritt; eine gehaltene schwarze Spurtaste loescht, worueber die Wiedergabe laeuft. REC beendet.
 *  - Linke Regler: SELECT waehlt die Spur, PRESETS ihr Sample (kurz nach dem Drehen spielt es einmal an).
 *  - HOME: ohne Menue schaltet um zwischen SEQUENZER (das Raster auf dem ganzen Bildschirm) und REGLER (die 8 Werte
 *    der Pult-Reihen als Regler, 3/3/2); in einem Menue: zurueck zur zuletzt gezeigten Ansicht.
 *  - Eigene Samples: die Sample-Bank im Flash (0x97000 .. 0xD7FFF), vom Rechner ueber die Companion-Dienste als Datei
 *    "samples" geschrieben (die Sample-Werkstatt). CC 19 waehlt je Spur den Platz; ohne Bank spielen die Test-Klaenge.
 *  - Muster: SAVE halten + weisse Taste 1-16 = dorthin speichern; SAVE kurz = auf den aktuellen Platz speichern;
 *    SEQ halten + weisse Taste 1-16 = laden (laeuft der Sequenzer: am Ende des Durchgangs). Ein Muster haelt die
 *    Schritte, die Pult-Werte aller Spuren und das Tempo. Beim Einschalten: das zuletzt verwendete.
 *  - Spielen: die ersten 8 weissen Tasten (F3 .. F4) = Spur 1-8, oder MIDI-Note auf Kanal 1-8 (Note 60 = Original).
 *    Kanal 10 (Auto-Kanal): spielt die gewaehlte Spur chromatisch. Die ersten 8 schwarzen Tasten waehlen eine Spur.
 *  - REC: Schritt-Eingabe. Die 16 weissen Tasten sind die 16 Schritte der gewaehlten Spur (an / aus).
 *  - PLAY: Start / Stopp des Sequenzers, dazu MIDI Start / Stopp. Der MIDI-Takt laeuft immer.
 *  - ALGORITHM-Regler: Tempo 30..300 BPM.
 *  - Controller auf Kanal 1-8 mit den Digitakt-Nummern (dsp/engine.c sagt, welche schon wirken).
 * Zeit: der 10-kHz-Tick ist der Taktgeber; er stempelt jeden Schritt mit plat_ticks24, der Audio-Interrupt loest ihn
 * genau einen Block spaeter an der passenden Stelle im Block aus (samplegenau, ohne Schwanken).
 * Teil des Unity-Builds von fm1-base; dsp/ ist eigene o2-Einheit. */
#include "fastmath.h"
#include "dsp/engine.h"

#define AUTO_CH 10u                       /* 1-basiert */
#define FX_CH 9u
#define STEPS 16u
static const uint8_t WHITE[16] = PLAT_WHITE_KEYS;           /* Taste je Schritt */
static const uint8_t BLACK[11] = PLAT_BLACK_KEYS;           /* die ersten 8: Spurwahl */
#define TRACK_KEY WHITE                                     /* Spielen: die ersten 8 weissen Tasten */

static volatile uint32_t bpm = 120u;
static volatile uint16_t seq[ENG_TRACKS] = {                /* Startmuster, Bit s = Schritt s+1 */
    0x1111u,                                                /* KICK: 1 5 9 13 */
    0x1010u,                                                /* SNARE: 5 13 */
    0x5555u,                                                /* CL HAT: jede zweite */
    0x4000u,                                                /* OP HAT: 15 */
    0x0000u, 0x0000u, 0x0000u, 0x0000u,
};
static volatile uint32_t play_step = 0xFFu;                 /* der Musterschritt, der gerade klingt (0xFF: steht) */
static volatile uint8_t tlen[8] = {16, 16, 16, 16, 16, 16, 16, 16};   /* Laenge jeder Spur (1..16) */
static volatile uint8_t mute;               /* stumme Spuren (Bits): der Sequenzer spielt sie nicht */
static volatile uint8_t mlen = 16;          /* Musterlaenge: dann beginnen alle Spuren neu (und das Muster wechselt) */
static uint32_t trk_step(uint32_t t, uint32_t m) { return m % tlen[t]; }   /* der Schritt der Spur beim Musterschritt m */

/* ---------------------------------------------------------------- Muster --- */
/* die gespeicherten CCs je Spur: die Spurparameter des Digitakt (Kanal 1-8) */
static const uint8_t PCC[] = {3, 4, 5, 7, 10, 13, 14, 16, 17, 18, 19, 20, 21, 22, 23, 61, 63,
                              70, 71, 72, 73, 74, 75, 76, 77, 78, 79, 80, 81, 82, 83, 84, 85, 86, 87, 88, 94, 95,
                              102, 103, 104, 105, 106, 107, 108, 109, 110, 112, 113, 114, 115, 116, 117, 118, 119};
#define NPCC (sizeof PCC)
#define NPAT 16u
#define PAT_PER_OBJ 8u
typedef struct {
    uint16_t steps[ENG_TRACKS];
    uint8_t cc[ENG_TRACKS][NPCC];
    uint16_t bpm;
    uint8_t used, rsv;
    uint8_t fx[16];                       /* die Effektwerte (FXCC) */
    uint8_t swing, mute;                  /* Swing 0..30 (= 50..80 %); stumme Spuren (Bits, ab 0.25; vorher 0) */
} pat_t;
typedef struct {                          /* Muster bis 0.16 (ohne Swing): werden beim Laden uebernommen */
    uint16_t steps[ENG_TRACKS];
    uint8_t cc[ENG_TRACKS][NPCC];
    uint16_t bpm;
    uint8_t used, rsv;
    uint8_t fx[16];
} pat016_t;
static const uint8_t FXCC[16] = {24, 25, 26, 27, 28, 29, 30, 31, 85, 86, 87, 88, 89, 90, 91, 92};
typedef struct {                          /* Muster aus 0.3 (ohne Effekte): werden beim Laden uebernommen */
    uint16_t steps[ENG_TRACKS];
    uint8_t cc[ENG_TRACKS][NPCC];
    uint16_t bpm;
    uint8_t used, rsv;
} pat03_t;
typedef struct {                          /* ein Speicherobjekt: 8 Muster */
    uint32_t magic;
    pat_t p[PAT_PER_OBJ];
} patobj_t;
#define PAT_MAGIC 0x46445033u             /* "FDP3": mit Swing */
#define PAT_MAGIC_016 0x46445032u         /* "FDP2": 0.4 .. 0.16 */
#define PAT_MAGIC_03 0x46445031u          /* "FDP1": 0.3 */
#define SET_MAGIC 0x46445331u             /* "FDS1" */
typedef char pat_fits[sizeof(patobj_t) <= PLAT_STORE_MAX ? 1 : -1];

static patobj_t bank[NPAT / PAT_PER_OBJ];
static volatile int32_t pat_cur;          /* der Platz, von dem das Muster kam / wohin SAVE kurz speichert */
static volatile int32_t pat_pending = -1; /* wird beim naechsten Schritt 1 (oder sofort im Stand) geladen */
static volatile uint8_t edited;           /* seit dem Laden / Speichern veraendert */
/* Einstellungen des Geraets: bleiben, wenn ein anderes Muster geladen wird */
static struct {
    uint32_t magic;
    uint8_t cur, clock, startstop, master;
    uint8_t comp[ENG_CMP_N], rsv;
} settings;
static volatile uint8_t swing;            /* 0..30: jedes zweite 16tel spaeter (50..80 %) */
static uint32_t set_dirty_at;             /* Einstellungen geaendert: spaeter speichern (Flash schonen) */

static pat_t *pat(uint32_t i) { return &bank[i / PAT_PER_OBJ].p[i % PAT_PER_OBJ]; }

/* ------------------------------------------------------------- Locks --- */
/* Parameter-Locks: ein Schritt einer Spur spielt mit eigenem Wert fuer einen Spur-CC (einem aus PCC). Bis 40 je
 * Muster; sie gelten von ihrem Schritt bis zum naechsten Anschlag der Spur, dann zaehlt wieder der Spurwert. */
#define NLOCK 40u
#define LK_FREE 0xFFu
typedef struct { uint8_t pos, cc, val; } lock_t;   /* pos: Spur << 4 | Schritt */
/* Bedingungen je Schritt: bis 20 je Muster. Gespeichert wie ein Lock: pos, Art (cc), Wert. */
#define NCOND 20u
enum { CD_NONE, CD_PROB, CD_AB, CD_1ST, CD_N1ST, CD_PRE, CD_NPRE, CD_N };
#define AB_N 35u                          /* A:B mit B = 2..8: 1:2 2:2 1:3 2:3 3:3 ... 8:8 */
/* gespeichert (OBJ_LOCK): je Muster die Locks, die Laengen (8 Spuren, dann das Muster; 0 = 16), die Bedingungen */
static struct {
    uint32_t magic;
    lock_t l[NPAT][NLOCK];
    uint8_t len[NPAT][ENG_TRACKS + 1u];
    lock_t cd[NPAT][NCOND];
} lkstore;
#define LK_MAGIC 0x46444C33u              /* "FDL3": mit Bedingungen */
#define LK_MAGIC_020 0x46444C32u          /* "FDL2": 0.20, Locks und Laengen */
#define LK_MAGIC_018 0x46444C31u          /* "FDL1": 0.18-0.19, nur Locks */
typedef char lk_fits[sizeof lkstore <= PLAT_STORE_MAX ? 1 : -1];
static lock_t lk[NLOCK];                  /* die des jetzigen Musters (wie seq[]: gespeichert erst mit SAVE) */
/* Retrig: als Locks mit eigenen Nummern (keine Spur-CCs): wie oft je Schritt, Lautstaerkeverlauf */
#define LK_RT 126u                        /* Wert 1..5: 2x 3x 4x 6x 8x */
#define LK_RTF 127u                       /* Wert 0..127, 64 = gleich laut */
static const uint8_t RT_COUNT[6] = {1, 2, 3, 4, 6, 8};
static lock_t cd[NCOND];                  /* die Bedingungen des jetzigen Musters */
static uint8_t tpass[ENG_TRACKS];         /* Durchlaeufe jeder Spur seit Start / Musterwechsel */
static uint8_t tpre;                      /* je Spur: hat die letzte Bedingung gespielt (fuer PRE) */
static uint32_t cd_rng = 0x1234567u;
static void ab_of(uint32_t idx, uint32_t *a, uint32_t *b)   /* Index -> A:B */
{
    uint32_t B = 2;
    while (idx >= B && B < 8u) {
        idx -= B;
        B++;
    }
    *a = idx + 1u;
    *b = B;
}
/* die gerade wirkenden Locks je Spur: welcher CC, und der Spurwert darunter */
#define NOV 16u
static uint8_t ov_n[ENG_TRACKS], ov_cc[ENG_TRACKS][NOV], ov_base[ENG_TRACKS][NOV];

static int lock_ok(uint32_t cc)           /* lockbar: die Spur-CCs des Musters */
{
    uint32_t k;
    for (k = 0; k < NPCC; k++)
        if (PCC[k] == cc)
            return 1;
    return 0;
}
static int ov_find(uint32_t t, uint32_t cc)
{
    uint32_t k;
    for (k = 0; k < ov_n[t]; k++)
        if (ov_cc[t][k] == cc)
            return (int)k;
    return -1;
}
static uint32_t trk_base(uint32_t t, uint32_t cc)   /* der Spurwert (ohne einen wirkenden Lock) */
{
    int k = ov_find(t, cc);
    return k >= 0 ? ov_base[t][k] : eng_get(t, cc);
}
static void trk_set(uint32_t t, uint32_t cc, uint32_t v)   /* den Spurwert setzen (gilt sofort, auch ueber einen Lock) */
{
    int k = ov_find(t, cc);
    if (k >= 0)
        ov_base[t][k] = (uint8_t)v;
    eng_cc(t, cc, v);
}
static void ov_restore(uint32_t t)        /* die Locks der Spur enden: zurueck zu den Spurwerten */
{
    while (ov_n[t]) {
        ov_n[t]--;
        eng_cc(t, ov_cc[t][ov_n[t]], ov_base[t][ov_n[t]]);
    }
}
static void ov_apply(uint32_t t, uint32_t cc, uint32_t v)   /* einen Lock jetzt wirken lassen */
{
    if (ov_find(t, cc) < 0 && ov_n[t] < NOV) {
        ov_cc[t][ov_n[t]] = (uint8_t)cc;
        ov_base[t][ov_n[t]] = (uint8_t)eng_get(t, cc);
        ov_n[t]++;
    }
    eng_cc(t, cc, v);
}
static void locks_trig(uint32_t t, uint32_t step)   /* Audio-Interrupt: die Spur schlaegt an: ihre Locks dieses Schritts */
{
    uint32_t k, pos = t << 4 | step;
    ov_restore(t);
    for (k = 0; k < NLOCK; k++)
        if (lk[k].pos == pos && lk[k].cc < LK_RT)   /* (Retrig ist kein Klangwert) */
            ov_apply(t, lk[k].cc, lk[k].val);
}
static int lock_find(uint32_t t, uint32_t step, uint32_t cc)
{
    uint32_t k, pos = t << 4 | step;
    for (k = 0; k < NLOCK; k++)
        if (lk[k].pos == pos && lk[k].cc == cc)
            return (int)k;
    return -1;
}
static int lock_set(uint32_t t, uint32_t step, uint32_t cc, uint32_t v)   /* 0 gut, -1 voll */
{
    int k = lock_find(t, step, cc);
    uint32_t i;
    if (k < 0)
        for (i = 0; i < NLOCK && k < 0; i++)
            if (lk[i].pos == LK_FREE)
                k = (int)i;
    if (k < 0)
        return -1;
    lk[k].cc = (uint8_t)cc;
    lk[k].val = (uint8_t)v;
    lk[k].pos = (uint8_t)(t << 4 | step);
    edited = 1;
    return 0;
}
static uint32_t lock_clear(uint32_t t, uint32_t step)   /* alle Locks eines Schritts; die Anzahl */
{
    uint32_t k, n = 0, pos = t << 4 | step;
    for (k = 0; k < NLOCK; k++)
        if (lk[k].pos == pos) {
            lk[k].pos = LK_FREE;
            n++;
        }
    for (k = 0; k < NCOND; k++)           /* (die Bedingung des Schritts auch) */
        if (cd[k].pos == pos) {
            cd[k].pos = LK_FREE;
            n++;
        }
    if (n)
        edited = 1;
    return n;
}
static int cond_find(uint32_t t, uint32_t step)
{
    uint32_t k, pos = t << 4 | step;
    for (k = 0; k < NCOND; k++)
        if (cd[k].pos == pos)
            return (int)k;
    return -1;
}
static int cond_set(uint32_t t, uint32_t step, uint32_t type, uint32_t val)   /* 0 gut, -1 voll; Art 0: weg */
{
    int k = cond_find(t, step);
    uint32_t i;
    edited = 1;
    if (type == CD_NONE) {
        if (k >= 0)
            cd[k].pos = LK_FREE;
        return 0;
    }
    if (k < 0)
        for (i = 0; i < NCOND && k < 0; i++)
            if (cd[i].pos == LK_FREE)
                k = (int)i;
    if (k < 0)
        return -1;
    cd[k].cc = (uint8_t)type;
    cd[k].val = (uint8_t)val;
    cd[k].pos = (uint8_t)(t << 4 | step);
    return 0;
}
static uint32_t cond_count(void)
{
    uint32_t k, n = 0;
    for (k = 0; k < NCOND; k++)
        n += cd[k].pos != LK_FREE;
    return n;
}
static int cond_pass(uint32_t t, uint32_t step)   /* Audio-Interrupt: spielt der Schritt diesmal? */
{
    int k = cond_find(t, step);
    uint32_t a, b, ok;
    if (k < 0)
        return 1;
    switch (cd[k].cc) {
    case CD_PROB:
        cd_rng = cd_rng * 1664525u + 1013904223u;
        ok = (cd_rng >> 8) % 100u < cd[k].val;
        break;
    case CD_AB:
        ab_of(cd[k].val, &a, &b);
        ok = tpass[t] % b == a - 1u;
        break;
    case CD_1ST: ok = tpass[t] == 0u; break;
    case CD_N1ST: ok = tpass[t] != 0u; break;
    case CD_PRE: return tpre >> t & 1u;   /* (PRE selbst zaehlt nicht als vorige Bedingung) */
    case CD_NPRE: return !(tpre >> t & 1u);
    default: return 1;
    }
    if (ok)
        tpre |= (uint8_t)(1u << t);
    else
        tpre &= (uint8_t)~(1u << t);
    return (int)ok;
}
static uint32_t cond_steps(uint32_t t)    /* Schritte der Spur mit Bedingung (Bits) */
{
    uint32_t k, m = 0;
    for (k = 0; k < NCOND; k++)
        if (cd[k].pos != LK_FREE && cd[k].pos >> 4 == t)
            m |= 1u << (cd[k].pos & 15u);
    return m;
}
static uint32_t track_clear(uint32_t t)   /* Schritte, Locks und Bedingungen einer Spur weg */
{
    uint32_t k;
    seq[t] = 0;
    for (k = 0; k < NLOCK; k++)
        if (lk[k].pos != LK_FREE && lk[k].pos >> 4 == t)
            lk[k].pos = LK_FREE;
    for (k = 0; k < NCOND; k++)
        if (cd[k].pos != LK_FREE && cd[k].pos >> 4 == t)
            cd[k].pos = LK_FREE;
    edited = 1;
    return 0;
}
/* eine Spur als Ganzes: Rhythmus, Laenge, Klang, Locks, Bedingungen (Zwischenablage, auch ueber Muster hinweg) */
typedef struct {
    uint8_t valid, len, nl, nc;
    uint16_t steps;
    uint8_t snd[NPCC];
    lock_t l[NLOCK], c[NCOND];            /* (pos: nur der Schritt) */
} trkclip_t;
static trkclip_t clip;
static void clip_take(trkclip_t *c, uint32_t a)
{
    uint32_t k;
    c->steps = seq[a];
    c->len = tlen[a];
    for (k = 0; k < NPCC; k++)
        c->snd[k] = (uint8_t)trk_base(a, PCC[k]);
    c->nl = c->nc = 0;
    for (k = 0; k < NLOCK; k++)
        if (lk[k].pos != LK_FREE && lk[k].pos >> 4 == a)
            c->l[c->nl++] = (lock_t){(uint8_t)(lk[k].pos & 15u), lk[k].cc, lk[k].val};
    for (k = 0; k < NCOND; k++)
        if (cd[k].pos != LK_FREE && cd[k].pos >> 4 == a)
            c->c[c->nc++] = (lock_t){(uint8_t)(cd[k].pos & 15u), cd[k].cc, cd[k].val};
    c->valid = 1;
}
static uint32_t clip_put(const trkclip_t *c, uint32_t b)   /* in Spur b einsetzen; wie viele nicht passten */
{
    uint32_t k, i, miss = 0;
    (void)track_clear(b);
    for (k = 0; k < NPCC; k++)
        trk_set(b, PCC[k], c->snd[k]);
    for (k = 0; k < c->nl; k++) {
        for (i = 0; i < NLOCK && lk[i].pos != LK_FREE; i++)
            ;
        if (i < NLOCK)
            lk[i] = (lock_t){(uint8_t)(b << 4 | c->l[k].pos), c->l[k].cc, c->l[k].val};
        else
            miss++;
    }
    for (k = 0; k < c->nc; k++) {
        for (i = 0; i < NCOND && cd[i].pos != LK_FREE; i++)
            ;
        if (i < NCOND)
            cd[i] = (lock_t){(uint8_t)(b << 4 | c->c[k].pos), c->c[k].cc, c->c[k].val};
        else
            miss++;
    }
    tlen[b] = c->len;
    seq[b] = c->steps;
    edited = 1;
    return miss;
}
static uint32_t track_copy(uint32_t a, uint32_t b)   /* Spur a nach b im Muster, mit Klang */
{
    static trkclip_t tmp;
    if (a == b)
        return 0;
    clip_take(&tmp, a);
    return clip_put(&tmp, b);
}
static uint32_t lock_count(void)
{
    uint32_t k, n = 0;
    for (k = 0; k < NLOCK; k++)
        n += lk[k].pos != LK_FREE;
    return n;
}
static void lock_del(uint32_t t, uint32_t step, uint32_t cc)
{
    int k = lock_find(t, step, cc);
    if (k >= 0) {
        lk[k].pos = LK_FREE;
        edited = 1;
    }
}
static uint32_t rt_steps(uint32_t t)      /* die Schritte der Spur mit Retrig (Bits) */
{
    uint32_t k, m = 0;
    for (k = 0; k < NLOCK; k++)
        if (lk[k].pos != LK_FREE && lk[k].pos >> 4 == t && lk[k].cc == LK_RT)
            m |= 1u << (lk[k].pos & 15u);
    return m;
}
static uint32_t lock_steps(uint32_t t)    /* die Schritte der Spur mit Locks (Bits) */
{
    uint32_t k, m = 0;
    for (k = 0; k < NLOCK; k++)
        if (lk[k].pos != LK_FREE && lk[k].pos >> 4 == t && lk[k].cc < LK_RT)
            m |= 1u << (lk[k].pos & 15u);
    return m;
}

static void pat_apply(uint32_t i)        /* Audio-Interrupt: ein Muster in Sequenzer und Klang */
{
    const pat_t *m = pat(i);
    uint32_t t, k;
    for (t = 0; t < ENG_TRACKS; t++)
        ov_n[t] = 0;
    for (k = 0; k < NLOCK; k++)          /* die Locks des Platzes (ein leerer Platz: keine) */
        lk[k] = m->used ? lkstore.l[i][k] : (lock_t){LK_FREE, 0, 0};
    mute = m->used ? m->mute : 0u;        /* die stummen Spuren des Musters */
    for (k = 0; k < NCOND; k++)          /* die Bedingungen */
        cd[k] = m->used ? lkstore.cd[i][k] : (lock_t){LK_FREE, 0, 0};
    for (t = 0; t < ENG_TRACKS; t++)
        tpass[t] = 0;
    for (t = 0; t <= ENG_TRACKS; t++) {   /* die Laengen (0 oder leerer Platz: 16) */
        uint32_t L = m->used ? lkstore.len[i][t] : 0u;
        L = L >= 1u && L <= STEPS ? L : STEPS;
        if (t < ENG_TRACKS)
            tlen[t] = (uint8_t)L;
        else
            mlen = (uint8_t)L;
    }
    if (m->used) {
        for (t = 0; t < ENG_TRACKS; t++) {
            seq[t] = m->steps[t];
            for (k = 0; k < NPCC; k++)
                eng_cc(t, PCC[k], m->cc[t][k]);
        }
        if (m->rsv < 2u)                  /* aelter als 0.11: Spur 1 spielt Platz 1 usw. */
            for (t = 0; t < ENG_TRACKS; t++)
                eng_cc(t, 19u, t);
        if (m->rsv < 4u)                  /* aelter als 0.16: die LFO gab es nicht (Tiefe 0, Fade aus, 1/4) */
            for (t = 0; t < ENG_TRACKS; t++) {
                static const uint8_t L[8][2] = {{102, 60}, {103, 0}, {104, 64}, {105, 0},
                                                {106, 0}, {107, 0}, {108, 0}, {109, 64}};
                for (k = 0; k < 8u; k++)
                    eng_cc(t, L[k][0], L[k][1]);
            }
        if (m->rsv < 3u)                  /* aelter als 0.15: Abspielart, Ausschnitt, Bits gab es nicht */
            for (t = 0; t < ENG_TRACKS; t++) {
                eng_cc(t, 17u, 0);
                eng_cc(t, 18u, 0);
                eng_cc(t, 20u, 0);
                eng_cc(t, 21u, 127u);
                eng_cc(t, 22u, 0);
            }
        if (m->bpm >= 30u && m->bpm <= 300u)
            bpm = m->bpm;
        swing = m->swing <= 30u ? m->swing : 0u;
        for (k = 0; k < sizeof FXCC; k++)
            if (FXCC[k] == 85u && m->rsv >= 1u)
                eng_dly_set(m->fx[k]);   /* ab 0.7: der Notenwert */
            else
                eng_fx_cc(FXCC[k], m->fx[k]);   /* (davor: 128stel-Noten, wird umgerechnet) */
    } else {                              /* ein leerer Platz: leeres Muster, der Klang bleibt */
        for (t = 0; t < ENG_TRACKS; t++)
            seq[t] = 0;
    }
    pat_cur = (int32_t)i;
    edited = 0;
}

static void pat_capture(uint32_t i)      /* Hauptschleife: der jetzige Stand auf Platz i (im RAM) */
{
    pat_t *m = pat(i);
    uint32_t t, k;
    for (t = 0; t < ENG_TRACKS; t++) {
        m->steps[t] = seq[t];
        for (k = 0; k < NPCC; k++)
            m->cc[t][k] = (uint8_t)trk_base(t, PCC[k]);   /* (die Spurwerte, nicht ein gerade wirkender Lock) */
    }
    m->bpm = (uint16_t)bpm;
    m->swing = swing;
    m->mute = mute;
    for (k = 0; k < sizeof FXCC; k++)
        m->fx[k] = (uint8_t)eng_fx_get(FXCC[k]);
    m->used = 1;
    m->rsv = 4;                           /* Format: fx[] Delay-Notenwert (1), CC 19 Platz (2), Quelle (3), LFO (4) */
}

/* Ereignisse vom Tick an den Audio-Interrupt: Zeitstempel und Schritt (EV_STOP: Stopp) */
#define EVQ 32u
#define EV_STOP 0xFFu
#define EV_RT 0x80u                       /* Retrig: 0x80 | Schlag << 3 | Spur */
static volatile uint32_t ev_t[EVQ];
static volatile uint8_t ev_s[EVQ];
static volatile uint32_t ev_w, ev_r;

/* ------------------------------------------------------ Tasten -> Audio --- */
static volatile uint8_t key_on[ENG_TRACKS], key_vel[ENG_TRACKS], key_off[ENG_TRACKS];
static volatile uint8_t prev_on[ENG_TRACKS];   /* Anspielen nach der Sample-Wahl (wird nicht live aufgenommen) */
static volatile uint32_t sel_track;       /* zuletzt gewaehlte Spur (Anzeige, Auto-Kanal) */
static volatile uint32_t last_pkt, last_port, midi_count, ring_lost;

static volatile uint8_t show_fx;         /* die Anzeige zeigt die Effektwerte (der letzte Wert kam auf Kanal 9) */

static volatile uint8_t live;              /* Live-Aufnahme an */
static volatile uint8_t lk_full;            /* ein Lock passte nicht mehr (Meldung) */
static volatile uint16_t erase_mask;       /* Live: diese Spuren loeschen, worueber die Wiedergabe laeuft */
static uint16_t skip_next;                 /* diese Spuren beim naechsten Schritt nicht ausloesen (schon live gespielt) */
static uint32_t since_step;                /* Samples seit dem letzten Schritt (bis zum Anfang dieses Blocks) */

static void live_rec(uint32_t t)           /* Audio-Interrupt: ein live gespielter Ton auf den naechsten Schritt */
{
    uint32_t step_len, s;
    if (!live || play_step >= STEPS || t >= ENG_TRACKS)
        return;
    step_len = 661500u / bpm;              /* eine Sechzehntel in Samples: 44100 * 60 / bpm / 4 */
    if (2u * since_step < step_len)
        s = trk_step(t, play_step);        /* knapp nach dem Schritt: dieser */
    else {                                 /* knapp davor: der naechste, der dann nicht noch einmal klingt */
        s = trk_step(t, play_step + 1u >= mlen ? 0u : play_step + 1u);
        skip_next |= (uint16_t)(1u << t);
    }
    seq[t] |= (uint16_t)(1u << s);
    edited = 1;
}

static void midi_in(void)                 /* Audio-Interrupt */
{
    uint32_t pkt;
    int port;
    while (plat_midi_in(&pkt, &port)) {
        uint32_t st = (pkt >> 8) & 0xFFu, d1 = (pkt >> 16) & 0x7Fu, d2 = (pkt >> 24) & 0x7Fu;
        uint32_t ch = (st & 0x0Fu) + 1u, kind = st & 0xF0u, t;
        if (st >= 0xF0u)                  /* Takt, Active Sensing, SysEx: hier nicht */
            continue;
        last_pkt = pkt;
        last_port = (uint32_t)port;
        midi_count++;
        if (ch == FX_CH) {                /* Effekte */
            if (kind == 0xB0u) {
                eng_fx_cc(d1, d2);
                show_fx = 1;
                edited = 1;
            }
            continue;
        }
        if (ch >= 1u && ch <= ENG_TRACKS)
            t = ch - 1u;
        else if (ch == AUTO_CH)
            t = sel_track;
        else
            continue;
        if (kind == 0x90u && d2) {
            ov_restore(t);
            eng_note_on(t, (int32_t)d1 - 60, d2);
            live_rec(t);
            sel_track = t;
        } else if (kind == 0x80u || kind == 0x90u) {
            eng_note_off(t);
        } else if (kind == 0xB0u && ch != AUTO_CH) {
            if (live && play_step < STEPS && (seq[t] >> trk_step(t, play_step) & 1u) && lock_ok(d1)) {
                /* Live-Aufnahme: auf den laufenden Schritt der Spur (nur einer mit Anschlag) */
                if (lock_set(t, trk_step(t, play_step), d1, d2) == 0)
                    ov_apply(t, d1, d2);
                else
                    lk_full = 1;
                sel_track = t;
                show_fx = 0;
                continue;
            }
            trk_set(t, d1, d2);
            sel_track = t;
            show_fx = 0;
            edited = 1;
        }
    }
}

static uint16_t gated;                    /* Spuren, die der Sequenzer gerade haelt */
static uint8_t rt_play;                   /* Spuren, deren Schritt mit Retrig eben gespielt hat */
static uint8_t rt_n[ENG_TRACKS], rt_f[ENG_TRACKS];   /* (Audio) Schlaege des Retrigs; sein Verlauf */
static uint32_t rt_vel(uint32_t t, uint32_t k)   /* Anschlag des k-ten Schlags (0 = der Schritt selbst) */
{
    float f = ((float)rt_f[t] - 64.0f) / 63.0f, x = rt_n[t] > 1u ? (float)k / (float)(rt_n[t] - 1u) : 0.0f, v;
    f = f < -1.0f ? -1.0f : f > 1.0f ? 1.0f : f;
    v = f < 0.0f ? 1.0f + f * x : 1.0f - f * (1.0f - x);   /* leiser werdend / lauter werdend */
    v = 100.0f * v;
    return v < 1.0f ? 1u : (uint32_t)v;
}

static void seq_event(uint32_t step)      /* Audio-Interrupt: ein Schritt (oder Stopp) */
{
    uint32_t t;
    if (step == EV_STOP || !(step & EV_RT)) {   /* Notenlaenge: ein Schritt */
        for (t = 0; t < ENG_TRACKS; t++)
            if (gated >> t & 1u)
                eng_note_off(t);
        gated = 0;
    }
    if (step != EV_STOP && (step & EV_RT)) {   /* ein Schlag eines Retrigs */
        t = step & 7u;
        if (rt_play >> t & 1u) {
            eng_note_on(t, 0, rt_vel(t, step >> 3 & 7u));
            gated |= (uint16_t)(1u << t);
        }
        return;
    }
    if (step == EV_STOP) {
        play_step = 0xFFu;
        rt_play = 0;
        for (t = 0; t < ENG_TRACKS; t++)
            ov_restore(t);
        return;
    }
    if (step == 0u && pat_pending >= 0) { /* der Wechsel am Ende des Durchgangs */
        pat_apply((uint32_t)pat_pending);
        pat_pending = -1;
    } else if (play_step >= STEPS) {      /* eben gestartet: erster Durchlauf */
        for (t = 0; t < ENG_TRACKS; t++)
            tpass[t] = 0;
        tpre = 0;
    } else {                              /* eine Spur beginnt von vorn: ein Durchlauf mehr */
        for (t = 0; t < ENG_TRACKS; t++)
            if (trk_step(t, step) == 0u && tpass[t] < 255u)
                tpass[t]++;
    }
    play_step = step;
    if (live && erase_mask) {             /* Live: gehaltene Spurtasten loeschen diesen Schritt */
        for (t = 0; t < ENG_TRACKS; t++)
            if (erase_mask >> t & 1u)
                seq[t] &= (uint16_t)~(1u << trk_step(t, step));
        edited = 1;
    }
    for (t = 0; t < ENG_TRACKS; t++) {    /* jede Spur an ihrer Stelle (eigene Laenge) */
        uint32_t ts = trk_step(t, step);
        rt_play &= (uint8_t)~(1u << t);
        if ((seq[t] >> ts & 1u) && !(skip_next >> t & 1u) && !(mute >> t & 1u) && cond_pass(t, ts)) {
            int r = lock_find(t, ts, LK_RT), f = lock_find(t, ts, LK_RTF);
            rt_n[t] = r >= 0 ? RT_COUNT[lk[r].val <= 5u ? lk[r].val : 0u] : 1u;
            rt_f[t] = f >= 0 ? lk[f].val : 64u;
            if (rt_n[t] > 1u)
                rt_play |= (uint8_t)(1u << t);
            locks_trig(t, ts);
            eng_note_on(t, 0, rt_n[t] > 1u ? rt_vel(t, 0) : 100u);
            gated |= (uint16_t)(1u << t);
        }
    }
    skip_next = 0;
}

void app_render(int32_t *lr, uint32_t n, uint32_t master_q12)
{
    static float buf[2u * APP_BLOCK];
    static float gain_now;
    static uint32_t prev24;
    float gain = (float)master_q12 / 4096.0f * 8300000.0f
                 * ((float)settings.master / 100.0f) * ((float)settings.master / 100.0f);   /* MASTER (100 = normal) */
    uint32_t i, t, now24 = plat_ticks24(), span, done = 0;
    if (n > APP_BLOCK)
        n = APP_BLOCK;
    span = now24 - prev24;
    if (!prev24 || span > 4u * 6000u * PLAT_TICKS_PER_US)   /* erster Aufruf oder Luecke: nicht messen */
        span = 0;
    for (t = 0; t < ENG_TRACKS; t++) {    /* die Tasten des FM-1 */
        if (key_on[t]) {
            key_on[t] = 0;
            ov_restore(t);
            eng_note_on(t, 0, key_vel[t]);
            live_rec(t);
        }
        if (key_off[t]) {
            key_off[t] = 0;
            eng_note_off(t);
        }
        if (prev_on[t]) {
            prev_on[t] = 0;
            eng_note_on(t, 0, 100u);
            eng_note_off(t);              /* (ein Anschlag: Hold "NOTE" endet sofort) */
        }
    }
    eng_set_bpm((float)bpm);
    if (play_step == 0xFFu && pat_pending >= 0) {   /* im Stand: sofort */
        pat_apply((uint32_t)pat_pending);
        pat_pending = -1;
    }
    midi_in();
    /* die Schritte des letzten Blocks, je an ihrer Stelle in diesem (ein Block Verzoegerung, gleichbleibend) */
    while (ev_r != ev_w) {
        uint32_t et = ev_t[ev_r % EVQ], at;
        if ((int32_t)(et - prev24) < 0)   /* (aelter als der letzte Block: sofort) */
            et = prev24;
        if (span && et - prev24 >= span)  /* gehoert in den naechsten Block */
            break;
        at = span ? (et - prev24) * n / span : 0u;   /* < 576000 * 256: passt in 32 Bit */
        if (at > done) {
            eng_render(buf + 2u * done, at - done);
            done = at;
        }
        seq_event(ev_s[ev_r % EVQ]);
        ev_r++;
        since_step = 0u - at;             /* (wird unten um n ergaenzt: n - at Samples seit dem Schritt) */
    }
    since_step += n;
    if (done < n)
        eng_render(buf + 2u * done, n - done);
    prev24 = now24;
    for (i = 0; i < n; i++) {
        float l, r;
        gain_now += (gain - gain_now) * 0.004f;
        l = fm_clampf(buf[2u * i], -1.0f, 1.0f) * gain_now;
        r = fm_clampf(buf[2u * i + 1u], -1.0f, 1.0f) * gain_now;
        lr[2u * i] = (int32_t)l;
        lr[2u * i + 1u] = (int32_t)r;
    }
}

/* ------------------------------------------------------------------ Takt --- */
static volatile uint8_t running, want_start, want_stop;
static volatile uint32_t clock_acc, clock_out, rt_lost, ev_lost;
static uint32_t clk_n, step_n;
static uint32_t sw_wait, sw_step;          /* Swing: noch so viele Ticks bis zum verschobenen Schritt */
#define RT(st) (0x0Fu | (uint32_t)(st) << 8)

static void ev_push(uint32_t step)
{
    if (ev_w - ev_r >= EVQ) {
        ev_lost++;
        return;
    }
    ev_t[ev_w % EVQ] = plat_ticks24();
    ev_s[ev_w % EVQ] = (uint8_t)step;
    ev_w++;
}

static uint8_t tk_left[ENG_TRACKS], tk_k[ENG_TRACKS];   /* (Tick) Retrig: noch so viele Schlaege; der naechste */
static uint32_t tk_wait[ENG_TRACKS], tk_iv[ENG_TRACKS];
static void step_push(uint32_t step)      /* (Tick) ein Schritt: melden, und seine Retrigs planen */
{
    uint32_t t;
    ev_push(step);
    for (t = 0; t < ENG_TRACKS; t++) {
        uint32_t ts = trk_step(t, step);
        int r = (seq[t] >> ts & 1u) ? lock_find(t, ts, LK_RT) : -1;
        uint32_t n = r >= 0 ? RT_COUNT[lk[r].val <= 5u ? lk[r].val : 0u] : 1u;
        tk_left[t] = (uint8_t)(n - 1u);
        tk_k[t] = 1;
        tk_iv[t] = 150000u / bpm / n;     /* ein Schritt = 150000/bpm Ticks, gleich geteilt */
        tk_wait[t] = tk_iv[t] ? tk_iv[t] : 1u;
    }
}

void app_tick_fast(void)                 /* 10 kHz: MIDI-Takt (24 je Viertel) und die Schritte (6 Takte je Schritt) */
{
    uint32_t t;
    for (t = 0; t < ENG_TRACKS; t++)      /* Retrig: die weiteren Schlaege */
        if (tk_left[t] && --tk_wait[t] == 0u) {
            ev_push(EV_RT | (uint32_t)tk_k[t] << 3 | t);
            tk_k[t]++;
            tk_left[t]--;
            tk_wait[t] = tk_iv[t] ? tk_iv[t] : 1u;
        }
    if (sw_wait && --sw_wait == 0u)       /* Swing: der verschobene Schritt ist dran */
        step_push(sw_step);
    if (want_stop) {
        want_stop = 0;
        running = 0;
        if (settings.startstop && !plat_midi_rt(RT(0xFCu)))
            rt_lost++;
        sw_wait = 0;                      /* (ein noch wartender Swing-Schritt faellt weg) */
        for (t = 0; t < ENG_TRACKS; t++)
            tk_left[t] = 0;
        ev_push(EV_STOP);
    }
    if (want_start) {
        want_start = 0;
        running = 1;
        if (settings.startstop && !plat_midi_rt(RT(0xFAu)))
            rt_lost++;
        clock_acc = 600000u;             /* der erste Takt sofort: Zaehlzeit 1 */
        clk_n = 0;
        step_n = 0;
    } else {
        clock_acc += bpm * 24u;
    }
    if (clock_acc >= 600000u) {          /* 600000 = 10000 Ticks/s * 60 s */
        clock_acc -= 600000u;
        if (settings.clock) {            /* die Clock bleibt gleichmaessig, auch mit Swing */
            if (plat_midi_rt(RT(0xF8u)))
                clock_out++;
            else
                rt_lost++;
        }
        if (running) {
            if (clk_n % 6u == 0u) {
                /* Swing: ungerade 16tel um swing/50 eines Schritts spaeter (ein Schritt = 150000/bpm Ticks) */
                if ((step_n & 1u) && swing) {
                    if (sw_wait)          /* (der vorige wartet noch: erst ihn) */
                        step_push(sw_step);
                    sw_step = step_n;
                    sw_wait = swing * 3000u / bpm + 1u;
                } else {
                    step_push(step_n);
                }
                step_n = step_n + 1u >= mlen ? 0u : step_n + 1u;   /* nach der Musterlaenge: von vorn */
            }
            clk_n++;
        }
    }
}

void app_panic(void)
{
    uint32_t t;
    for (t = 0; t < ENG_TRACKS; t++)
        key_off[t] = 1;
}

static void bank_load(void);

void app_init(void)
{
    uint32_t o;
    eng_init();
    for (o = 0; o < NPAT / PAT_PER_OBJ; o++) {
        int got = plat_store_load(OBJ_PAT0 + o, &bank[o], sizeof bank[o]);
        if (got == (int)(4u + PAT_PER_OBJ * sizeof(pat016_t)) && bank[o].magic == PAT_MAGIC_016) {
            /* bis 0.16: rueckwaerts umkopieren (das neue Muster ist laenger), ohne Swing */
            uint32_t i = PAT_PER_OBJ;
            const uint8_t *raw = (const uint8_t *)&bank[o] + 4u;
            while (i--) {
                pat016_t old;
                memcpy(&old, raw + i * sizeof(pat016_t), sizeof old);
                memcpy(&bank[o].p[i], &old, sizeof old);
                bank[o].p[i].swing = 0;
                bank[o].p[i].mute = 0;
            }
            bank[o].magic = PAT_MAGIC;
        } else if (got == (int)(4u + PAT_PER_OBJ * sizeof(pat03_t)) && bank[o].magic == PAT_MAGIC_03) {
            /* 0.3: rueckwaerts umkopieren (das neue Muster ist laenger), Effekte auf die Grundwerte */
            uint32_t i = PAT_PER_OBJ, k;
            const uint8_t *raw = (const uint8_t *)&bank[o] + 4u;
            while (i--) {
                pat03_t old;
                memcpy(&old, raw + i * sizeof(pat03_t), sizeof old);
                memcpy(&bank[o].p[i], &old, sizeof old);
                for (k = 0; k < sizeof FXCC; k++)
                    bank[o].p[i].fx[k] = (uint8_t)eng_fx_get(FXCC[k]);
                bank[o].p[i].rsv = 1;
                bank[o].p[i].swing = 0;
                bank[o].p[i].mute = 0;
            }
            bank[o].magic = PAT_MAGIC;
        } else if (got != (int)sizeof bank[o] || bank[o].magic != PAT_MAGIC) {
            uint32_t i;
            for (i = 0; i < PAT_PER_OBJ; i++)
                bank[o].p[i].used = 0;
            bank[o].magic = PAT_MAGIC;
        }
    }
    {
        int got = plat_store_load(OBJ_LOCK, &lkstore, sizeof lkstore);
        uint32_t i, k;
        if (got == (int)(4u + sizeof lkstore.l) && lkstore.magic == LK_MAGIC_018) {   /* 0.18/0.19: Laengen 16 */
            memset(lkstore.len, 0, sizeof lkstore.len);
            memset(lkstore.cd, LK_FREE, sizeof lkstore.cd);
        } else if (got == (int)(4u + sizeof lkstore.l + sizeof lkstore.len) && lkstore.magic == LK_MAGIC_020) {
            memset(lkstore.cd, LK_FREE, sizeof lkstore.cd);   /* 0.20: noch keine Bedingungen */
        } else if (got != (int)sizeof lkstore || lkstore.magic != LK_MAGIC) {   /* (noch nichts: alle frei) */
            for (i = 0; i < NPAT; i++)
                for (k = 0; k < NLOCK; k++)
                    lkstore.l[i][k] = (lock_t){LK_FREE, 0, 0};
            memset(lkstore.len, 0, sizeof lkstore.len);
            memset(lkstore.cd, LK_FREE, sizeof lkstore.cd);
        }
        lkstore.magic = LK_MAGIC;
    }
    for (o = 0; o < NLOCK; o++)
        lk[o] = (lock_t){LK_FREE, 0, 0};
    memset(cd, LK_FREE, sizeof cd);
    {
        int got = plat_store_load(OBJ_SETTINGS, &settings, sizeof settings);
        uint32_t k;
        if (got < 5 || settings.magic != SET_MAGIC || settings.cur >= NPAT)
            settings.cur = 0;
        if (got != (int)sizeof settings || settings.magic != SET_MAGIC) {   /* (bis 0.16: nur der Platz) */
            settings.clock = 1;
            settings.startstop = 1;
            settings.master = 100;
            for (k = 0; k < ENG_CMP_N; k++)
                settings.comp[k] = (uint8_t)eng_comp_get(k);   /* die Grundwerte der Klangerzeugung */
            settings.rsv = 0;
        }
        settings.magic = SET_MAGIC;
        for (k = 0; k < ENG_CMP_N; k++)
            eng_comp_set(k, settings.comp[k]);
    }
    pat_cur = settings.cur;
    if (pat(settings.cur)->used)          /* das zuletzt verwendete; sonst das Startmuster */
        pat_pending = settings.cur;
    bank_load();
}

/* ------------------------------------------------------------ Sample-Bank --- */
#define BANK_LO 0x97000u                  /* bis vor die Musterplaetze (OBJ_PAT0 bei 0xD8000) */
#define BANK_ROOM (0xD8000u - BANK_LO)
#define BANK_HEAD 4096u                   /* Kopf und Verzeichnis: der erste Sektor, zuletzt geschrieben */
#define BANK_MAGIC 0x42534446u            /* "FDSB" */
static uint8_t bank_head[BANK_HEAD];      /* waehrend des Schreibens: der Kopf im RAM */
static uint32_t bank_erased;              /* geloescht bis hierhin (Bytes ab BANK_LO) */
static uint8_t bank_writing;

static uint32_t crc32_step(uint32_t c, const uint8_t *p, uint32_t n)   /* zlib (ohne Vor- und Nachinvertieren) */
{
    static uint32_t tab[256];
    uint32_t i, k;
    if (!tab[1])
        for (i = 0; i < 256u; i++) {
            uint32_t r = i;
            for (k = 0; k < 8u; k++)
                r = r & 1u ? 0xEDB88320u ^ (r >> 1) : r >> 1;
            tab[i] = r;
        }
    while (n--)
        c = tab[(c ^ *p++) & 0xFFu] ^ (c >> 8);
    return c;
}
static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

/* eine Bank pruefen: Kopf (head, 4096 Bytes) und die Daten im Flash dahinter; 0 = gut */
static int bank_check(const uint8_t *head, const uint8_t *flash, uint32_t *total_out)
{
    uint32_t total = rd32(head + 8), n = (uint32_t)(head[6] | head[7] << 8), i, c;
    if (rd32(head) != BANK_MAGIC || (head[4] | head[5] << 8) != 1u || n > 127u || total < BANK_HEAD || total > BANK_ROOM)
        return -1;
    for (i = 0; i < n; i++) {
        const uint8_t *e = head + 16u + 32u * i;
        uint32_t off = rd32(e + 12), fr = rd32(e + 16), rate = rd32(e + 20), fmt = e[24];
        uint32_t bytes = fmt == 0u ? 2u * fr : 132u * ((fr + 255u) / 256u);
        if (fmt > 1u || !fr || rate < 1000u || rate > 400000u || off < BANK_HEAD || (off & 3u) || bytes > total - off)
            return -1;
    }
    c = crc32_step(0xFFFFFFFFu, head + 16, BANK_HEAD - 16u);
    c = crc32_step(c, flash + BANK_HEAD, total - BANK_HEAD);
    if ((c ^ 0xFFFFFFFFu) != rd32(head + 12))
        return -1;
    if (total_out)
        *total_out = total;
    return 0;
}

static uint32_t bank_total;               /* die Groesse der gueltigen Bank (0: keine) */
static void bank_load(void)
{
    const uint8_t *b = plat_data(BANK_LO);
    bank_total = 0;
    if (b && bank_check(b, b, &bank_total) == 0)
        eng_bank_set(b);
    else
        eng_bank_set(0);
}

int app_file_busy(void) { return play_step != 0xFFu; }   /* waehrend der Sequenzer laeuft: nicht schreiben */
int app_file(uint32_t i, plat_file_info_t *f)
{
    if (i)
        return -1;
    f->name = "samples";
    f->kind = PLAT_FK_BANK;
    f->flags = PLAT_FF_READ | PLAT_FF_WRITE | PLAT_FF_DELETE;
    f->size = bank_writing ? 0u : bank_total;
    f->room = BANK_ROOM;
    return 0;
}
int app_file_read(uint32_t i, uint32_t off, uint8_t *dst, uint32_t n)
{
    const uint8_t *b = plat_data(BANK_LO);
    if (i || !b || off > bank_total || n > bank_total - off)
        return -1;
    memcpy(dst, b + off, n);
    return 0;
}
int app_file_begin(uint32_t i, uint32_t size)
{
    if (i || size < BANK_HEAD || size > BANK_ROOM)
        return -1;
    eng_bank_set(0);                      /* ab jetzt: die Test-Klaenge; die alte Bank ist ungueltig */
    bank_total = 0;
    if (plat_data_erase(BANK_LO) != 0)
        return -1;
    bank_erased = BANK_HEAD;
    bank_writing = 1;
    return 0;
}
int app_file_write(uint32_t i, uint32_t off, const uint8_t *src, uint32_t n)
{
    if (i || !bank_writing || off > BANK_ROOM || n > BANK_ROOM - off)
        return -1;
    if (off < BANK_HEAD) {                /* der Kopf: im RAM, ins Flash erst am Schluss */
        uint32_t k = n < BANK_HEAD - off ? n : BANK_HEAD - off;
        memcpy(bank_head + off, src, k);
        off += k, src += k, n -= k;
    }
    while (n) {
        while (bank_erased < off + n) {   /* die Sektoren loeschen, die jetzt erreicht werden */
            if (plat_data_erase(BANK_LO + bank_erased) != 0)
                return -1;
            bank_erased += 4096u;
        }
        if (plat_data_write(BANK_LO + off, src, n) != 0)
            return -1;
        n = 0;
    }
    return 0;
}
int app_file_commit(uint32_t i, uint32_t size, uint32_t crc)
{
    const uint8_t *b = plat_data(BANK_LO);
    uint32_t c, total;
    if (i || !bank_writing || !b)
        return -1;
    bank_writing = 0;
    /* das Ganze so, wie es jetzt im Flash steht (der Kopf noch im RAM), gegen die Pruefsumme des Rechners */
    c = crc32_step(0xFFFFFFFFu, bank_head, size < BANK_HEAD ? size : BANK_HEAD);
    if (size > BANK_HEAD)
        c = crc32_step(c, b + BANK_HEAD, size - BANK_HEAD);
    if ((c ^ 0xFFFFFFFFu) != crc || bank_check(bank_head, b, &total) != 0 || total != size)
        return -1;
    if (plat_data_write(BANK_LO, bank_head, BANK_HEAD) != 0)   /* der Kopf zuletzt: erst jetzt gilt die Bank */
        return -1;
    bank_load();
    return bank_total ? 0 : -1;
}
int app_file_delete(uint32_t i)
{
    if (i)
        return -1;
    eng_bank_set(0);
    bank_total = 0;
    bank_writing = 0;
    return plat_data_erase(BANK_LO);
}

static int pat_save(uint32_t i)          /* Hauptschleife: auf Platz i speichern; 0 = gut */
{
    uint32_t o = i / PAT_PER_OBJ;
    pat_capture(i);
    if (plat_store_save(OBJ_PAT0 + o, &bank[o], sizeof bank[o]) != 0)
        return -1;
    {
        uint8_t L[ENG_TRACKS + 1u];
        uint32_t t;
        for (t = 0; t < ENG_TRACKS; t++)  /* (16 als 0: wie ein nie gesetzter Platz) */
            L[t] = tlen[t] >= STEPS ? 0u : tlen[t];
        L[ENG_TRACKS] = mlen >= STEPS ? 0u : mlen;
        if (memcmp(lkstore.len[i], L, sizeof L) || memcmp(lkstore.l[i], lk, sizeof lk)
            || memcmp(lkstore.cd[i], cd, sizeof cd)) {   /* nur wenn anders */
            memcpy(lkstore.len[i], L, sizeof L);
            memcpy(lkstore.l[i], lk, sizeof lk);
            memcpy(lkstore.cd[i], cd, sizeof cd);
            if (plat_store_save(OBJ_LOCK, &lkstore, sizeof lkstore) != 0)
                return -1;
        }
    }
    pat_cur = (int32_t)i;
    edited = 0;
    if (settings.cur != i) {
        settings.cur = (uint8_t)i;
        (void)plat_store_save(OBJ_SETTINGS, &settings, sizeof settings);
    }
    return 0;
}

/* -------------------------------------------------------------------- UI --- */
static struct {
    char msg[2][24];
    uint32_t msg_until;
    uint32_t keys, btn;
    uint8_t rec;                          /* Schritt-Eingabe an */
    uint8_t rec_combo, rec_used;          /* REC gehalten: mit PLAY kombiniert / schon verbraucht (Live beendet) */
    uint32_t preview_at;                  /* PRESETS gedreht: dann anspielen (0: nichts) */
    uint8_t save_used, seq_used;          /* SAVE / SEQ gehalten und dabei ein Platz gewaehlt */
    int8_t hold;                          /* Schritt-Eingabe: der gehaltene Schritt (-1 keiner) */
    uint8_t hold_new, hold_used;          /* ... eben gesetzt / fuer Locks benutzt (dann beim Loslassen nicht loeschen) */
    uint8_t trk_used;                     /* eine Spurtaste wurde zum Kopieren / Leeren benutzt */
    uint8_t menu;                         /* MENU_NONE oder eins der Menues */
    uint8_t view;                         /* ohne Menue: VIEW_SEQ oder VIEW_CTRL */
    uint8_t page[8];                      /* je Menue die zuletzt gewaehlte Seite */
    uint8_t redraw;                       /* Bits: R_HEAD, R_GRID, R_PARAM, R_FOOT */
} ui;
enum { R_HEAD = 1, R_GRID = 2, R_PARAM = 4, R_FOOT = 8, R_ALL = 15 };
enum { MENU_NONE, MENU_FX, MENU_FLT, MENU_AMP, MENU_SRC, MENU_LFO, MENU_GLO, MENU_TRIG, MENU_N };
enum { VIEW_SEQ, VIEW_CTRL };

/* die Menues: Kuerzel, Taste, Art (0 Effekte Kanal 9, 1 Spur, 2 Global, 3 Schritt), Seiten zu je 4 Werten
 * (CCs; Global: G_*; Schritt: T_*) */
enum { T_COND = 1, T_VAL, T_RT, T_FADE };
typedef struct { const char *title; uint8_t cc[4]; const char *name[4]; } mpage_t;
enum { G_CLOCK = 1, G_SS, G_MASTER, G_SWING, G_THR, G_RATIO, G_ATK, G_REL, G_MAKEUP, G_MIX, G_SC };
static const struct { const char *tag; uint8_t button, track, npg; mpage_t pg[3]; } MENUS[MENU_N] = {
    [MENU_FX] = {"FX", B_FX, 0, 2, {{"DELAY", {85, 88, 86, 92}, {"TIME", "FDBK", "PING", "VOL"}},
                                 {TXT("HALL", "REVERB"), {24, 25, 27, 31}, {"PRE", "DEC", "TONE", "VOL"}}}},
    [MENU_FLT] = {"FLT", B_EDIT, 1, 2, {{"FILTER", {74, 75, 76, 77}, {"FREQ", "RESO", "TYPE", "ENV"}},
                                     {TXT("HUELLK.", "ENVELOPE"), {70, 71, 72, 73}, {"ATK", "DEC", "SUS", "REL"}}}},
    [MENU_AMP] = {"AMP", B_ENV, 1, 2, {{TXT("HUELLK.", "ENVELOPE"), {78, 79, 80, 81}, {"ATK", "HOLD", "DEC", "DRV"}},
                                    {TXT("PEGEL", "LEVEL"), {95, 10, 82, 83}, {"LEV", "PAN", "DEL", "REV"}}}},
    [MENU_LFO] = {"LFO", B_LFO, 1, 2, {{"LFO", {102, 106, 105, 109}, {"SPD", "WAVE", "DEST", "DEP"}},
                                    {TXT("LFO-ART", "LFO MODE"), {108, 107, 104, 0}, {"MODE", "PHAS", "FADE", ""}}}},
    [MENU_SRC] = {"SRC", B_SEL, 1, 2, {{"SAMPLE", {16, 17, 18, 23}, {"TUNE", "PLAY", "BITS", "LEV"}},
                                    {TXT("AUSSCHN.", "SLICE"), {20, 21, 22, 19}, {"STRT", "LEN", "LOOP", "SMPL"}}}},
    [MENU_GLO] = {"GLO", B_GLO, 2, 3, {{"GLOBAL", {G_CLOCK, G_SS, G_MASTER, G_SWING}, {"CLK", "S/S", "MST", "SWNG"}},
                                       {TXT("KOMPR.", "COMPR."), {G_THR, G_RATIO, G_ATK, G_REL}, {"THR", "RAT", "ATK", "REL"}},
                                       {TXT("KOMPR. 2", "COMPR. 2"), {G_MAKEUP, G_MIX, G_SC, 0}, {"GAIN", "MIX", "SC", ""}}}},
    [MENU_TRIG] = {"TRIG", B_ARP, 3, 1, {{TXT("SCHRITT", "STEP"), {T_COND, T_VAL, T_RT, T_FADE}, {"COND", "VAL", "RTRG", "FADE"}}}},
};
static const char *const COND_NAME[CD_N] = {TXT("AUS", "OFF"), "%", "A:B", "1ST", "!1ST", "PRE", "!PRE"};
static const char *const PLAYMODE[4] = {TXT("VOR", "FWD"), TXT("RUECK", "REV"), "LOOP", "R-LOOP"};
static const char *const LFO_WAVE[7][2] = {{"TRI", TXT("DREIECK", "TRIANGLE")}, {"SIN", TXT("SINUS", "SINE")}, {"SQR", TXT("RECHTECK", "SQUARE")}, {"SAW", TXT("SAEGE", "SAW")},
                                           {"EXP", "EXPONENT."}, {"RMP", TXT("RAMPE", "RAMP")}, {"RND", TXT("ZUFALL", "RANDOM")}};
static const char *const LFO_DEST[ENG_LFO_DEST] = {TXT("TON", "PITCH"), "FILTER", "RESO", TXT("LAUT", "VOL"), "PAN", "DELAY", TXT("HALL", "REVERB"), "START", "BITS"};
static const char *const LFO_MODE[5] = {TXT("FREI", "FREE"), "TRIG", "HOLD", TXT("EINMAL", "ONCE"), TXT("HALB", "HALF")};
static uint32_t menu_page(void) { return ui.page[ui.menu] % MENUS[ui.menu].npg; }
static const mpage_t *menu_pg(void) { return &MENUS[ui.menu].pg[menu_page()]; }
static uint32_t glob_get(uint32_t g)
{
    switch (g) {
    case G_CLOCK: return settings.clock;
    case G_SS: return settings.startstop;
    case G_MASTER: return settings.master;
    case G_SWING: return swing;
    default: return g >= G_THR && g <= G_SC ? eng_comp_get(g - G_THR) : 0u;
    }
}
static void glob_turn(uint32_t g, int32_t e)
{
    int32_t v = (int32_t)glob_get(g), d = e > 0 ? 1 : -1;
    switch (g) {
    case G_CLOCK: settings.clock = e > 0; break;
    case G_SS: settings.startstop = e > 0; break;
    case G_MASTER: v += e; settings.master = (uint8_t)(v < 0 ? 0 : v > 127 ? 127 : v); break;
    case G_SWING:                         /* gehoert zum Muster */
        v += d;
        swing = (uint8_t)(v < 0 ? 0 : v > 30 ? 30 : v);
        edited = 1;
        return;
    case G_RATIO: case G_SC:              /* Stufen */
        v += d;
        eng_comp_set(g - G_THR, (uint32_t)(v < 0 ? 0 : v));
        break;
    default:
        v += e;
        eng_comp_set(g - G_THR, (uint32_t)(v < 0 ? 0 : v));
        break;
    }
    if (g >= G_THR)
        settings.comp[g - G_THR] = (uint8_t)eng_comp_get(g - G_THR);
    set_dirty_at = plat_ms() + 2000u;     /* in 2 s speichern (nicht bei jeder Rastung) */
    if (!set_dirty_at)
        set_dirty_at = 1u;
}
static int lock_mode(void) { return ui.rec && ui.hold >= 0; }
static int held_track(uint32_t keys)      /* die gehaltene Spurtaste (-1 keine) */
{
    uint32_t k;
    for (k = 0; k < ENG_TRACKS; k++)
        if (keys >> BLACK[k] & 1u)
            return (int)k;
    return -1;
}   /* ein Schritt gehalten: Drehen setzt Locks */
static uint32_t trig_get(uint32_t id)    /* TRIG-Menue: Bedingung und Retrig des gehaltenen Schritts */
{
    int k;
    if (id == T_RT || id == T_FADE) {
        k = lock_mode() ? lock_find(sel_track, (uint32_t)ui.hold, id == T_RT ? LK_RT : LK_RTF) : -1;
        return k >= 0 ? lk[k].val : (id == T_RT ? 0u : 64u);
    }
    k = lock_mode() ? cond_find(sel_track, (uint32_t)ui.hold) : -1;
    if (k < 0)
        return 0;
    return id == T_COND ? cd[k].cc : cd[k].val;
}
static void trig_turn(uint32_t id, int32_t e)
{
    int32_t type = (int32_t)trig_get(T_COND), val = (int32_t)trig_get(T_VAL), d = e > 0 ? 1 : -1;
    if (!lock_mode()) {
        app_say(TXT("REC AN UND", "TURN ON REC"), TXT("SCHRITT HALTEN", "HOLD A STEP"));
        return;
    }
    ui.hold_used = 1;
    if (id == T_RT || id == T_FADE) {     /* Retrig: als Lock; AUS / gleich laut: der Lock faellt weg */
        uint32_t h = (uint32_t)ui.hold;
        int32_t v = (int32_t)trig_get(id) + (id == T_RT ? d : e);
        if (id == T_RT) {
            v = v < 0 ? 0 : v > 5 ? 5 : v;
            if (!v) {
                lock_del(sel_track, h, LK_RT);
                lock_del(sel_track, h, LK_RTF);
                return;
            }
        } else {
            v = v < 0 ? 0 : v > 127 ? 127 : v;
            if (trig_get(T_RT) == 0u) {
                app_say(TXT("ERST RTRG", "SET RTRG"), TXT("EINSTELLEN", "FIRST"));
                return;
            }
            if (v == 64) {
                lock_del(sel_track, h, LK_RTF);
                return;
            }
        }
        if (lock_set(sel_track, h, id == T_RT ? LK_RT : LK_RTF, (uint32_t)v) != 0)
            app_say(TXT("LOCKS VOLL", "LOCKS FULL"), "40");
        return;
    }
    if (id == T_COND) {
        type += d;
        type = type < 0 ? 0 : type >= (int32_t)CD_N ? (int32_t)CD_N - 1 : type;
        val = type == CD_PROB ? 50 : 0;   /* (neue Art: ihr Grundwert) */
    } else if (type == CD_PROB) {
        val += e;
        val = val < 1 ? 1 : val > 100 ? 100 : val;
    } else if (type == CD_AB) {
        val += d;
        val = val < 0 ? 0 : val >= (int32_t)AB_N ? (int32_t)AB_N - 1 : val;
    } else {
        return;
    }
    if (cond_set(sel_track, (uint32_t)ui.hold, (uint32_t)type, (uint32_t)val) != 0)
        app_say(TXT("BEDINGUNGEN VOLL", "CONDITIONS FULL"), "20");
}
static uint32_t menu_get(uint32_t cc)
{
    if (MENUS[ui.menu].track == 3u)
        return trig_get(cc);
    if (MENUS[ui.menu].track == 1u && lock_mode()) {   /* der Lock des gehaltenen Schritts, sonst der Spurwert */
        int k = lock_find(sel_track, (uint32_t)ui.hold, cc);
        if (k >= 0)
            return lk[k].val;
    }
    return MENUS[ui.menu].track == 2u ? glob_get(cc) : MENUS[ui.menu].track ? trk_base(sel_track, cc) : eng_fx_get(cc);
}
static void trk_write(uint32_t cc, uint32_t v)   /* ein Spurwert aus dem Menue: als Lock, wenn ein Schritt gehalten ist */
{
    if (lock_mode()) {
        ui.hold_used = 1;
        if (lock_set(sel_track, (uint32_t)ui.hold, cc, v) != 0)
            lk_full = 1;
        return;
    }
    trk_set(sel_track, cc, v);
}
static int32_t semis_of(uint32_t v)       /* CC 16 -> Halbtoene, wie die Klangerzeugung rundet */
{
    float sv = ((float)v - 64.0f) * (24.0f / 63.0f);
    return (int32_t)(sv + (sv >= 0.0f ? 0.5f : -0.5f));
}
static int32_t discrete(uint32_t cur, uint32_t n, int32_t e)   /* n Stufen: eine weiter, Wert in der Mitte der Stufe */
{
    int32_t t = (int32_t)(cur * n / 128u) + (e > 0 ? 1 : -1);
    t = t < 0 ? 0 : t > (int32_t)n - 1 ? (int32_t)n - 1 : t;
    return (t * 128 + 64) / (int32_t)n;
}
static void menu_turn(uint32_t cc, int32_t e)   /* ein Regler im Menue */
{
    int32_t v;
    if (!cc)                              /* (leerer Platz) */
        return;
    if (MENUS[ui.menu].track == 2u) {
        glob_turn(cc, e);
        return;
    }
    if (MENUS[ui.menu].track == 3u) {
        trig_turn(cc, e);
        return;
    }
    v = (int32_t)menu_get(cc) + e;
    if (!MENUS[ui.menu].track) {
        if (cc == 86u)                    /* Ping-Pong: aus / an */
            v = e > 0 ? 127 : 0;
        if (cc == 85u)                    /* Delay-Zeit: die 18 Notenwerte */
            eng_dly_set((uint32_t)(v < 0 ? 0 : v));
        else
            eng_fx_cc(cc, (uint32_t)(v < 0 ? 0 : v > 127 ? 127 : v));
        return;
    }
    if (cc == 76u) {                      /* Filtertyp: 7 Stufen, je in der Mitte ihres Bereichs */
        int32_t t = (int32_t)(menu_get(cc) * 7u / 128u) + (e > 0 ? 1 : -1);
        v = (t < 0 ? 0 : t > 6 ? 6 : t) * 18 + 9;
    }
    if (cc == 102u)                       /* LFO: Notenwert, Welle, Ziel, Modus in Stufen */
        v = discrete(menu_get(cc), ENG_LFO_N, e);
    if (cc == 106u)
        v = discrete(menu_get(cc), 7u, e);
    if (cc == 105u)
        v = discrete(menu_get(cc), ENG_LFO_DEST, e);
    if (cc == 108u)
        v = discrete(menu_get(cc), 5u, e);
    if (cc == 17u) {                      /* Abspielart: 4 Stufen, je in der Mitte ihres Bereichs */
        int32_t t = (int32_t)(menu_get(cc) * 4u / 128u) + (e > 0 ? 1 : -1);
        v = (t < 0 ? 0 : t > 3 ? 3 : t) * 32 + 16;
    }
    if (cc == 16u) {                      /* Tonhoehe: ganze Halbtoene je Rastung */
        int32_t st = semis_of(menu_get(cc)) + (e > 0 ? 1 : -1);
        st = st < -24 ? -24 : st > 24 ? 24 : st;
        v = 64 + (st * 63 + (st >= 0 ? 12 : -12)) / 24;
    }
    if (cc == 19u) {                      /* Sample-Platz, dann kurz anspielen */
        int32_t slots = (int32_t)eng_sample_slots();
        v = (int32_t)menu_get(cc) + (e > 0 ? 1 : -1);
        v = v < 0 ? 0 : v > slots - 1 ? slots - 1 : v;
        ui.preview_at = plat_ms() + 150u;
        if (!ui.preview_at)
            ui.preview_at = 1u;
    }
    trk_write(cc, (uint32_t)(v < 0 ? 0 : v > 127 ? 127 : v));
}

static void text_cat(char *d, const char *s);
static void uint_text(uint32_t u, char *b);

/* Zeiten wie in der Klangerzeugung: (v/127)^3 * 6 s */
static void time_text(uint32_t v, char *b)
{
    float x = (float)v / 127.0f, sec = x * x * x * 6.0f;
    char n[12];
    b[0] = 0;
    if (sec < 1.0f) {
        uint_text((uint32_t)(sec * 1000.0f + 0.5f), b);
        text_cat(b, " MS");
    } else {
        uint32_t ds = (uint32_t)(sec * 10.0f + 0.5f);
        uint_text(ds / 10u, b);
        text_cat(b, TXT(",", "."));
        uint_text(ds % 10u, n);
        text_cat(b, n);
        text_cat(b, " S");
    }
}

static void text_cat(char *d, const char *s)
{
    while (*d)
        d++;
    while (*s)
        *d++ = *s++;
    *d = 0;
}

static void uint_text(uint32_t u, char *b)
{
    char t[12];
    int n = 0;
    do
        t[n++] = (char)('0' + u % 10u);
    while ((u /= 10u) && n < 11);
    while (n)
        *b++ = t[--n];
    *b = 0;
}

void app_say(const char *a, const char *b)
{
    uint32_t i;
    for (i = 0; i < 23u && a && a[i]; i++)
        ui.msg[0][i] = a[i];
    ui.msg[0][i] = 0;
    for (i = 0; i < 23u && b && b[i]; i++)
        ui.msg[1][i] = b[i];
    ui.msg[1][i] = 0;
    ui.msg_until = plat_ms() + 1300u;
    ui.redraw |= R_ALL;
    if (ann_on()) {
        char t[48] = "";
        text_cat(t, ui.msg[0]);
        text_cat(t, " ");
        text_cat(t, ui.msg[1]);
        ann_say(t, 0, ANN_NOW);
    }
}

static void input(void)
{
    uint32_t btn = plat_buttons(), keys, k;
    touch_poll();
    keys = touch_keys();
    if ((btn >> B_OCTDN & 1u) || (btn >> B_OCTUP & 1u)) {   /* Laenge: OCT- die Spur, OCT+ das Muster */
        int mst = (int)(btn >> B_OCTUP & 1u);
        char a[16] = "", n[8];
        if (!(ui.btn >> B_OCTDN & 1u) && !(ui.btn >> B_OCTUP & 1u))
            ui.redraw |= R_ALL;           /* (eben gedrueckt: Laenge zeigen) */
        for (k = 0; k < STEPS; k++) {
            uint32_t bit = 1u << WHITE[k];
            if ((keys & bit) && !(ui.keys & bit)) {
                if (mst)
                    mlen = (uint8_t)(k + 1u);
                else
                    tlen[sel_track] = (uint8_t)(k + 1u);
                edited = 1;
                ui.redraw |= R_ALL;
            }
        }
        if (ui.redraw & R_ALL) {
            if (mst)
                text_cat(a, TXT("MUSTER", "PATTERN"));
            else {
                text_cat(a, TXT("SPUR ", "TRACK "));
                uint_text(sel_track + 1u, n);
                text_cat(a, n);
            }
            text_cat(a, TXT(" LAENGE", " LENGTH"));
            uint_text(mst ? mlen : tlen[sel_track], n);
            app_say(a, n);
        }
    } else if ((btn >> B_SAVE & 1u) || (btn >> B_SEQ & 1u)) {   /* ein Musterplatz: weisse Taste 1-16 */
        for (k = 0; k < NPAT; k++) {
            uint32_t bit = 1u << WHITE[k];
            char n[8];
            if (!(keys & bit) || (ui.keys & bit))
                continue;
            uint_text(k + 1u, n);
            if (btn >> B_SAVE & 1u) {
                ui.save_used = 1;
                app_say(pat_save(k) == 0 ? TXT("GESPEICHERT", "SAVED") : TXT("FEHLER", "ERROR"), n);
            } else {
                ui.seq_used = 1;
                pat_pending = (int32_t)k;
                app_say(play_step == 0xFFu ? TXT("MUSTER", "PATTERN") : TXT("ALS NAECHSTES", "QUEUED"), n);
            }
        }
    } else if (ui.rec) {                         /* Schritt-Eingabe: weisse Taste = Schritt an / aus, halten = Locks */
        for (k = 0; k < STEPS; k++) {
            uint32_t bit = 1u << WHITE[k];
            if ((keys & bit) && !(ui.keys & bit) && ui.hold < 0) {   /* gedrueckt: leer -> gleich setzen */
                ui.hold = (int8_t)k;
                ui.hold_used = 0;
                ui.hold_new = !(seq[sel_track] >> k & 1u);
                if (ui.hold_new) {
                    seq[sel_track] |= (uint16_t)(1u << k);
                    edited = 1;
                }
                ui.redraw |= R_ALL;
            } else if (!(keys & bit) && (ui.keys & bit) && ui.hold == (int8_t)k) {   /* losgelassen */
                if (!ui.hold_new && !ui.hold_used) {   /* ein gesetzter Schritt, nur getippt: weg, mit seinen Locks */
                    seq[sel_track] &= (uint16_t)~(1u << k);
                    (void)lock_clear(sel_track, k);
                    edited = 1;
                }
                ui.hold = -1;
                ui.redraw |= R_ALL;
            }
        }
    } else {                              /* Spielen: weisse Taste 1-8 = Spur 1-8; 9-16 = stumm an / aus */
        for (k = 0; k < ENG_TRACKS; k++) {
            uint32_t mb = 1u << WHITE[ENG_TRACKS + k];
            if ((keys & mb) && !(ui.keys & mb)) {
                char n[8];
                mute ^= (uint8_t)(1u << k);
                edited = 1;
                uint_text(k + 1u, n);
                app_say(mute >> k & 1u ? TXT("STUMM SPUR", "MUTED TRACK") : TXT("AN SPUR", "ON TRACK"), n);
                ui.redraw |= R_ALL;
            }
        }
        for (k = 0; k < ENG_TRACKS; k++) {
            uint32_t bit = 1u << TRACK_KEY[k];
            if ((keys & bit) && !(ui.keys & bit)) {
                key_vel[k] = touch_vel(TRACK_KEY[k]);
                key_on[k] = 1;
                sel_track = k;
                ui.redraw |= R_ALL;
            } else if (!(keys & bit) && (ui.keys & bit)) {
                key_off[k] = 1;
            }
        }
    }
    for (k = 0; k < ENG_TRACKS && !(btn >> B_SAVE & 1u) && !(btn >> B_SEQ & 1u); k++) {   /* schwarze Taste 1-8: Spur waehlen */
        uint32_t bit = 1u << BLACK[k];
        if ((keys & bit) && !(ui.keys & bit)) {
            uint32_t a;
            for (a = 0; ui.rec && a < ENG_TRACKS; a++)   /* REC: eine andere Spurtaste gehalten -> von dort kopieren */
                if (a != k && (keys >> BLACK[a] & 1u) && (ui.keys >> BLACK[a] & 1u)) {
                    char m[24] = "", n[8];
                    uint32_t miss = track_copy(a, k);
                    text_cat(m, TXT("SPUR ", "TRACK "));
                    uint_text(a + 1u, n);
                    text_cat(m, n);
                    text_cat(m, " > ");
                    uint_text(k + 1u, n);
                    text_cat(m, n);
                    app_say(m, miss ? TXT("NICHT ALLES PASSTE", "NOT ALL FITTED") : TXT("KOPIERT", "COPIED"));
                    ui.trk_used = 1;
                    break;
                }
            sel_track = k;
            show_fx = 0;
            ui.redraw |= R_ALL;
        }
    }
    for (k = 0; k < NB; k++) {
        uint32_t bit = 1u << k;
        if (!(btn & bit) || (ui.btn & bit))
            continue;
        if (k == B_PLAY && (btn >> B_REC & 1u) && !ui.rec_used) {   /* REC + PLAY: Live-Aufnahme */
            ui.rec_combo = 1;
            ui.rec = 0;
            live = 1;
            if (!running)
                want_start = 1;
            app_say("LIVE", TXT("AUFNAHME", "RECORDING"));
        } else if (k == B_PLAY) {
            if (running) {
                want_stop = 1;
                live = 0;
            } else
                want_start = 1;
            app_say(running ? "STOP" : "START", "");
        } else if (k == B_SAVE && ui.rec && held_track(keys) >= 0) {   /* REC + Spurtaste + SAVE: Spur merken */
            char n[8];
            uint32_t t = (uint32_t)held_track(keys);
            ui.save_used = 1;             /* (nicht speichern beim Loslassen) */
            clip_take(&clip, t);
            uint_text(t + 1u, n);
            app_say(TXT("SPUR GEMERKT", "TRACK COPIED"), n);
        } else if (k == B_SEQ && ui.rec && held_track(keys) >= 0) {   /* REC + Spurtaste + SEQ: Spur einfuegen */
            char n[8];
            uint32_t t = (uint32_t)held_track(keys);
            ui.seq_used = 1;
            if (!clip.valid)
                app_say(TXT("NICHTS", "NOTHING"), TXT("GEMERKT", "COPIED"));
            else {
                uint32_t miss = clip_put(&clip, t);
                uint_text(t + 1u, n);
                app_say(miss ? TXT("NICHT ALLES PASSTE", "NOT ALL FITTED") : TXT("EINGEFUEGT IN SPUR", "PASTED TO TRACK"), n);
            }
            ui.redraw |= R_ALL;
        } else if (k == B_SAVE) {
            ui.save_used = 0;
        } else if (k == B_SEQ) {
            ui.seq_used = 0;
        } else if (k == B_REC) {          /* gedrueckt: Live beenden; sonst entscheidet das Loslassen */
            ui.rec_combo = 0;
            ui.rec_used = 0;
            if (live) {
                live = 0;
                ui.rec_used = 1;
                app_say("LIVE", TXT("AUS", "OFF"));
            }
        } else if (k == B_HOME && ui.rec && held_track(keys) >= 0) {   /* REC + Spurtaste gehalten: Spur leeren */
            char n[8];
            uint32_t t = (uint32_t)held_track(keys);
            (void)track_clear(t);
            uint_text(t + 1u, n);
            app_say(TXT("SPUR GELEERT", "TRACK CLEARED"), n);
            ui.trk_used = 1;
            ui.redraw |= R_ALL;
        } else if (k == B_HOME && lock_mode()) {   /* Schritt gehalten: seine Locks loeschen */
            char n[8];
            ui.hold_used = 1;
            uint_text(lock_clear(sel_track, (uint32_t)ui.hold), n);
            app_say(TXT("LOCKS WEG", "LOCKS CLEARED"), n);
            ui.redraw |= R_ALL;
        } else if (k == B_HOME) {         /* Menue zu; sonst: Sequenzer <-> Regler */
            if (ui.menu)
                ui.menu = MENU_NONE;
            else
                ui.view = AB_CTRL_VIEW ? (uint8_t)(ui.view ^ 1u) : (uint8_t)VIEW_SEQ;   /* (oeffentlich: nur der Sequenzer) */
            ui.redraw |= R_ALL;
        } else {
            uint32_t m;
            for (m = 1; m < MENU_N; m++)
                if (MENUS[m].button == k) {
                    if (ui.menu == m)     /* offen: zur naechsten Seite (bei zwei: hin und her) */
                        ui.page[m] = (uint8_t)((ui.page[m] + 1u) % MENUS[m].npg);
                    else                  /* oeffnen, auf der zuletzt gewaehlten Seite */
                        ui.menu = (uint8_t)m;
                    ui.redraw |= R_ALL;
                }
        }
    }
    if ((ui.btn >> B_REC & 1u) && !(btn >> B_REC & 1u) && !ui.rec_combo && !ui.rec_used) {   /* REC allein */
        ui.rec = (uint8_t)!ui.rec;
        ui.hold = -1;
        app_say(TXT("SCHRITTE", "STEP ENTRY"), ui.rec ? TXT("EINGEBEN", "ON") : TXT("AUS", "OFF"));
    }
    {                                     /* Live: die gehaltenen schwarzen Spurtasten loeschen */
        uint16_t m = 0;
        if (live)
            for (k = 0; k < ENG_TRACKS; k++)
                if (keys >> BLACK[k] & 1u)
                    m |= (uint16_t)(1u << k);
        erase_mask = m;
    }
    if ((ui.btn >> B_SAVE & 1u) && !(btn >> B_SAVE & 1u) && !ui.save_used) {
        char n[8];
        uint_text((uint32_t)pat_cur + 1u, n);
        app_say(pat_save((uint32_t)pat_cur) == 0 ? TXT("GESPEICHERT", "SAVED") : TXT("FEHLER", "ERROR"), n);
    }
    for (k = 0; k < NE; k++) {
        int32_t e = plat_enc((int)k);
        if (e && k >= EN_K1 && k <= EN_K4 && ui.menu != MENU_NONE) {   /* ein Wert im Menue */
            if (MENUS[ui.menu].track < 2u)    /* (Global: nur Swing gehoert zum Muster; TRIG: selbst) */
                edited = 1;
            menu_turn(menu_pg()->cc[k - EN_K1], e);
            ui.redraw |= R_PARAM;
        }
        if (e && k == EN_SELECT) {        /* Spur waehlen */
            int32_t v = (int32_t)sel_track + (e > 0 ? 1 : -1);
            char n[24];
            sel_track = (uint32_t)(v < 0 ? 0 : v > (int32_t)ENG_TRACKS - 1 ? (int32_t)ENG_TRACKS - 1 : v);
            show_fx = 0;
            n[0] = 0;
            text_cat(n, eng_sample_name(sel_track));
            {
                char tn[12] = TXT("SPUR ", "TRACK ");
                uint_text(sel_track + 1u, tn + 5);
                app_say(tn, n);
            }
            ui.redraw |= R_ALL;
        }
        if (e && k == EN_PRESET) {        /* Sample der gewaehlten Spur */
            int32_t slots = (int32_t)eng_sample_slots();
            int32_t v = (int32_t)eng_get(sel_track, 19u) + e;
            char n[24], tn[8];
            if (lock_mode()) {           /* Schritt gehalten: Sample-Lock */
                int lkk = lock_find(sel_track, (uint32_t)ui.hold, 19u);
                v = (lkk >= 0 ? (int32_t)lk[lkk].val : (int32_t)trk_base(sel_track, 19u)) + e;
            }
            v = v < 0 ? 0 : v > slots - 1 ? slots - 1 : v;
            trk_write(19u, (uint32_t)v);
            edited = 1;
            uint_text((uint32_t)v + 1u, tn);
            n[0] = 0;
            text_cat(n, eng_sample_name(sel_track));
            app_say(tn, n);
            ui.preview_at = plat_ms() + 150u;   /* erst wenn das Drehen pausiert */
            if (!ui.preview_at)
                ui.preview_at = 1u;
            ui.redraw |= R_ALL;
        }
        if (e && k == EN_ALGO) {          /* Tempo */
            int32_t b = (int32_t)bpm + e;
            char n[8];
            bpm = (uint32_t)(b < 30 ? 30 : b > 300 ? 300 : b);
            edited = 1;
            uint_text(bpm, n);
            app_say("TEMPO", n);
        }
    }
    ui.keys = keys;
    ui.btn = btn;
    {
        uint32_t lit = keys, dim = 0, ps = play_step < STEPS ? trk_step(sel_track, play_step) : 0xFFu, s = seq[sel_track];
        uint32_t bl = btn | (running ? 1u << B_PLAY : 0u) | (ui.rec ? 1u << B_REC : 0u) | (edited ? 1u << B_SAVE : 0u)
                      | (live && (plat_ms() / 250u & 1u) ? 1u << B_REC : 0u)
                      | (ui.menu != MENU_NONE ? 1u << MENUS[ui.menu].button : 0u);
        if ((btn >> B_SAVE & 1u) || (btn >> B_SEQ & 1u)) {   /* die Plaetze: belegt schwach, aktuell hell */
            lit = keys | 1u << WHITE[pat_cur];
            for (k = 0; k < NPAT; k++)
                if (pat(k)->used)
                    dim |= 1u << WHITE[k];
        } else if ((btn >> B_OCTDN & 1u) || (btn >> B_OCTUP & 1u)) {   /* Laenge: die Schritte bis zum Ende hell */
            uint32_t L = btn >> B_OCTUP & 1u ? mlen : tlen[sel_track];
            for (k = 0; k < L; k++)
                lit |= 1u << WHITE[k];
        } else if (ui.rec) {                     /* gesetzte Schritte schwach, der laufende hell */
            for (k = 0; k < tlen[sel_track] && k < mlen; k++)
                if (s >> k & 1u)
                    dim |= 1u << WHITE[k];
            if (ps < STEPS)
                lit |= 1u << WHITE[ps];
        } else {
            for (k = 0; k < ENG_TRACKS; k++) {
                if (eng_sounding(k))
                    lit |= 1u << TRACK_KEY[k];
                if (!(mute >> k & 1u))   /* Mute-Tasten: schwach = spielt, dunkel = stumm */
                    dim |= 1u << WHITE[ENG_TRACKS + k];
            }
        }
        if (!((btn >> B_SAVE & 1u) || (btn >> B_SEQ & 1u)))
            lit |= 1u << BLACK[sel_track];
        plat_lights(bl, lit, 0, dim, 1);
    }
}

void app_input_only(void) { input(); }

static void preview_tick(uint32_t now)   /* Hauptschleife: nach dem Drehen an PRESETS einmal anspielen */
{
    if (ui.preview_at && (int32_t)(now - ui.preview_at) >= 0) {
        ui.preview_at = 0;
        prev_on[sel_track] = 1;
    }
}

/* die 8 Reihen des Pults: Kurzname und CC */
static const struct { const char *name; uint8_t cc; } ROWS[8] = {
    {"LEV", 95}, {"FREQ", 74}, {"RESO", 75}, {"DEL", 82},
    {"REV", 83}, {"ATK", 78}, {"DEC", 80}, {"DRV", 81},
};
static const struct { const char *name; uint8_t cc; } FXROWS[8] = {   /* Kanal 9 */
    {"TIME", 85}, {"FDBK", 88}, {"PING", 86}, {"DVOL", 92},
    {"PRE", 24}, {"DEC", 25}, {"TONE", 27}, {"RVOL", 31},
};

/* ein Regler als Grafik: Bogen von links unten ueber oben nach rechts unten, der Wert hell, dazu ein Zeiger */
static void knob(int32_t cx, int32_t cy, int32_t rad, float frac)
{
    uint32_t s, ns = 64u, lit = (uint32_t)(frac * 64.0f + 0.5f);
    for (s = 0; s <= ns; s++) {
        float a = 2.3562f + 4.7124f * (float)s / (float)ns;
        int32_t x = cx + (int32_t)(fm_cosf(a) * (float)rad), y = cy + (int32_t)(fm_sinf(a) * (float)rad);
        cv_rect(x - 2, y - 2, 5, 5, s <= lit && frac > 0.0f ? C_HI : C_LINE);
    }
    {
        float a = 2.3562f + 4.7124f * frac;
        int32_t x = cx + (int32_t)(fm_cosf(a) * (float)(rad - 9)), y = cy + (int32_t)(fm_sinf(a) * (float)(rad - 9));
        cv_line(cx, cy, x, y, C_WHITE);
        cv_line(cx + 1, cy, x + 1, y, C_WHITE);
        cv_line(cx, cy + 1, x, y + 1, C_WHITE);
        cv_rect(cx - 2, cy - 2, 5, 5, C_WHITE);
    }
}

static void text_mid(int32_t cx, int32_t y, const felucca_font_t *f, const char *s, uint16_t c)
{
    cv_text(cx - text_w(f, s) / 2, y, f, s, c);
}

static void draw_menu(uint8_t r)          /* das Menue auf dem ganzen Bildschirm, in drei Streifen */
{
    char t[40], n[12];
    uint32_t i, pg = menu_page(), now = plat_ms(), halved = 0, ms;
    const mpage_t *P = menu_pg();
    int trk = MENUS[ui.menu].track;
    ms = eng_dly_ms(eng_fx_get(85), bpm, &halved);
    if (r & (R_HEAD | R_PARAM)) {         /* oben: Menue, Seite */
        cv_begin(240, 44, C_BLACK);
        if (now < ui.msg_until) {
            int32_t x = cv_text(8, 10, &FONT_B, ui.msg[0], C_WHITE);
            cv_text(x + 8, 10, &FONT_B, ui.msg[1], C_HI);
        } else {
            int32_t x = cv_text(8, 6, &FONT_M, MENUS[ui.menu].tag, C_HI);
            cv_text(x + 12, 6, &FONT_M, P->title, C_WHITE);
        }
        {
            char pn[6] = {(char)('1' + pg), '/', (char)('0' + MENUS[ui.menu].npg), 0};
            cv_text(232 - text_w(&FONT_M, pn), 6, &FONT_M, pn, C_GRAY);
        }
        cv_rect(0, 42, 240, 2, C_LINE);
        cv_blit(0, 0);
    }
    if (r & R_PARAM) {                    /* Mitte: die 4 Regler, wie K1-K4 am Geraet */
        cv_begin(240, 168, C_BLACK);
        for (i = 0; i < 4u; i++) {
            int32_t cx = 30 + (int32_t)i * 60;
            uint32_t cc = P->cc[i], v;
            if (!cc)                      /* leerer Platz */
                continue;
            v = menu_get(cc);
            uint32_t ctype = trig_get(T_COND);
            float frac = trk == 3 ? (cc == T_RT ? (float)v / 5.0f : cc == T_FADE ? (float)v / 127.0f
                                     : cc == T_COND ? (float)v / (float)(CD_N - 1u)
                                     : ctype == CD_PROB ? (float)v / 100.0f
                                     : ctype == CD_AB ? (float)v / (float)(AB_N - 1u) : 0.0f)
                         : trk == 2 ? (cc == G_CLOCK || cc == G_SS ? (float)v : cc == G_SWING ? (float)v / 30.0f
                                     : cc == G_RATIO ? (float)v / 3.0f : cc == G_SC ? (float)v / 8.0f : (float)v / 127.0f)
                         : !trk && cc == 85u ? (float)v / (float)(ENG_DLY_N - 1u)
                         : !trk && cc == 86u ? (v >= 64u ? 1.0f : 0.0f)
                         : trk && cc == 76u ? (float)(v * 7u / 128u) / 6.0f
                         : trk && cc == 17u ? (float)(v * 4u / 128u) / 3.0f
                         : trk && cc == 102u ? (float)(v * ENG_LFO_N / 128u) / (float)(ENG_LFO_N - 1u)
                         : trk && cc == 106u ? (float)(v * 7u / 128u) / 6.0f
                         : trk && cc == 105u ? (float)(v * ENG_LFO_DEST / 128u) / (float)(ENG_LFO_DEST - 1u)
                         : trk && cc == 108u ? (float)(v * 5u / 128u) / 4.0f
                         : trk && cc == 19u ? (float)v / (float)(eng_sample_slots() > 1u ? eng_sample_slots() - 1u : 1u)
                         : (float)v / 127.0f;
            const char *big = n, *sub1 = "", *sub2 = "";
            char s2[16];
            s2[0] = 0;
            knob(cx, 32, 24, frac);
            text_mid(cx, 62, text_w(&FONT_M, P->name[i]) <= 58 ? &FONT_M : &FONT_B, P->name[i],
                     trk == 1 && lock_mode() && lock_find(sel_track, (uint32_t)ui.hold, cc) >= 0 ? C_WHITE : C_GRAY);
            uint_text(v, n);
            if (trk == 3) {               /* Bedingung und Retrig des gehaltenen Schritts */
                if (cc == T_RT) {
                    if (!v)
                        big = TXT("AUS", "OFF");
                    else {
                        uint_text(RT_COUNT[v <= 5u ? v : 0u], n);
                        text_cat(n, "X");
                        sub1 = TXT("PRO SCHRITT", "PER STEP");
                    }
                } else if (cc == T_FADE) {
                    n[0] = v > 64u ? '+' : v < 64u ? '-' : ' ';
                    uint_text(v > 64u ? v - 64u : 64u - v, n + (v == 64u ? 0 : 1));
                    sub1 = v < 64u ? TXT("LEISER", "SOFTER") : v > 64u ? TXT("LAUTER", "LOUDER") : TXT("GLEICH", "EVEN");
                } else if (cc == T_COND)
                    big = COND_NAME[v < CD_N ? v : 0];
                else if (ctype == CD_PROB) {
                    uint_text(v, n);
                    text_cat(n, "%");
                } else if (ctype == CD_AB) {
                    uint32_t a, b;
                    ab_of(v, &a, &b);
                    uint_text(a, n);
                    text_cat(n, ":");
                    uint_text(b, s2);
                    text_cat(n, s2);
                    s2[0] = 0;
                    sub1 = TXT("DURCHLAUF", "CYCLE");
                } else {
                    big = "-";
                }
                if (cc == T_COND && !lock_mode())
                    sub1 = TXT("SCHRITT HALTEN", "HOLD A STEP");
            } else if (trk == 2) {        /* Global */
                switch (cc) {
                case G_CLOCK: case G_SS:
                    big = v ? TXT("AN", "ON") : TXT("AUS", "OFF");
                    break;
                case G_MASTER:
                    sub1 = v == 100u ? "NORMAL" : "";
                    break;
                case G_SWING:
                    uint_text(50u + v, n);
                    text_cat(n, "%");
                    sub1 = v ? "" : TXT("KEIN SWING", "NO SWING");
                    break;
                case G_THR: case G_MAKEUP: {
                    float db = cc == G_THR ? eng_comp_thr_db(v) : eng_comp_makeup_db(v);
                    int32_t d10 = (int32_t)(db * 10.0f + (db >= 0.0f ? 0.5f : -0.5f));
                    uint32_t a = (uint32_t)(d10 < 0 ? -d10 : d10);
                    n[0] = d10 < 0 ? '-' : d10 > 0 ? '+' : 0;
                    n[1] = 0;
                    uint_text(a / 10u, s2);
                    text_cat(n, s2);
                    if (a % 10u) {
                        text_cat(n, TXT(",", "."));
                        uint_text(a % 10u, s2);
                        text_cat(n, s2);
                    }
                    s2[0] = 0;
                    sub1 = "DB";
                    break;
                }
                case G_RATIO: {
                    static const char *const R[4] = {"2:1", "4:1", "8:1", "MAX"};
                    big = R[v & 3u];
                    break;
                }
                case G_ATK: case G_REL: {
                    float msv = cc == G_ATK ? eng_comp_atk_ms(v) : eng_comp_rel_ms(v);
                    if (msv < 10.0f) {
                        uint32_t d = (uint32_t)(msv * 10.0f + 0.5f);
                        uint_text(d / 10u, s2);
                        text_cat(s2, TXT(",", "."));
                        uint_text(d % 10u, t);
                        text_cat(s2, t);
                        text_cat(s2, " MS");
                    } else if (msv < 1000.0f) {
                        uint_text((uint32_t)(msv + 0.5f), s2);
                        text_cat(s2, " MS");
                    } else {
                        uint32_t d = (uint32_t)(msv / 100.0f + 0.5f);
                        uint_text(d / 10u, s2);
                        text_cat(s2, TXT(",", "."));
                        uint_text(d % 10u, t);
                        text_cat(s2, t);
                        text_cat(s2, " S");
                    }
                    sub1 = s2;
                    break;
                }
                case G_MIX:
                    uint_text(v * 100u / 127u, n);
                    text_cat(n, "%");
                    break;
                case G_SC:
                    if (!v)
                        big = TXT("AUS", "OFF");
                    else {
                        n[0] = 'S';
                        n[1] = 'P';
                        uint_text(v, n + 2);
                        sub1 = eng_sample_name(v - 1u);
                    }
                    break;
                default:
                    break;
                }
            } else if (trk) {             /* Spurwerte */
                if (cc == 74u) {          /* Frequenz in Hz */
                    uint32_t hz = (uint32_t)(20.0f * fm_exp2f((float)v * (10.2f / 127.0f)) + 0.5f);
                    if (hz >= 1000u) {
                        uint_text(hz / 1000u, s2);
                        text_cat(s2, TXT(",", "."));
                        uint_text(hz % 1000u / 100u, t);
                        text_cat(s2, t);
                        text_cat(s2, " KHZ");
                    } else {
                        uint_text(hz, s2);
                        text_cat(s2, " HZ");
                    }
                    sub1 = s2;
                } else if (cc == 76u) {
                    big = eng_flt_name(v);
                } else if (cc == 77u) {   /* Staerke: 64 = keine */
                    n[0] = v > 64u ? '+' : v < 64u ? '-' : ' ';
                    uint_text(v > 64u ? v - 64u : 64u - v, n + (v == 64u ? 0 : 1));
                } else if (cc == 70u || cc == 71u || cc == 73u || cc == 78u) {
                    time_text(v, s2);
                    sub1 = s2;
                } else if (cc == 79u || cc == 80u) {   /* 127: Hold = solange die Note klingt, Decay = bis zum Ende */
                    if (v >= 127u)
                        sub1 = cc == 79u ? "NOTE" : TXT("BIS ENDE", "TO END");
                    else {
                        time_text(v, s2);
                        sub1 = s2;
                    }
                } else if (cc == 102u) {  /* LFO-Tempo: Notenwert und Dauer einer Schwingung */
                    uint32_t ms = eng_lfo_ms(v, bpm);
                    big = eng_lfo_name(v);
                    if (ms < 1000u) {
                        uint_text(ms, s2);
                        text_cat(s2, " MS");
                    } else {
                        uint_text(ms / 1000u, s2);
                        text_cat(s2, TXT(",", "."));
                        uint_text(ms % 1000u / 100u, t);
                        text_cat(s2, t);
                        text_cat(s2, " S");
                    }
                    sub1 = s2;
                } else if (cc == 106u) {
                    big = LFO_WAVE[v * 7u / 128u][0];
                    sub1 = LFO_WAVE[v * 7u / 128u][1];
                } else if (cc == 105u) {
                    big = LFO_DEST[v * ENG_LFO_DEST / 128u];
                } else if (cc == 108u) {
                    big = LFO_MODE[v * 5u / 128u];
                } else if (cc == 109u || cc == 104u) {   /* Tiefe / Fade: 64 = keine */
                    n[0] = v > 64u ? '+' : v < 64u ? '-' : ' ';
                    uint_text(v > 64u ? v - 64u : 64u - v, n + (v == 64u ? 0 : 1));
                    if (cc == 104u)
                        sub1 = v < 64u ? TXT("EINBLENDEN", "FADE IN") : v > 64u ? TXT("AUSBLENDEN", "FADE OUT") : TXT("AUS", "OFF");
                } else if (cc == 107u) {  /* Startpunkt in Grad */
                    uint_text(v * 360u / 128u, s2);
                    text_cat(s2, TXT(" GRAD", " DEG"));
                    sub1 = s2;
                } else if (cc == 16u) {   /* Halbtoene */
                    int32_t st = semis_of(v);
                    n[0] = st > 0 ? '+' : st < 0 ? '-' : ' ';
                    uint_text((uint32_t)(st < 0 ? -st : st), n + (st ? 1 : 0));
                    sub1 = TXT("HALBTON", "SEMITONE");
                } else if (cc == 17u) {
                    big = PLAYMODE[v * 4u / 128u];
                } else if (cc == 18u) {   /* Bit-Reduktion */
                    if (!v)
                        big = TXT("AUS", "OFF");
                    else {
                        uint_text(16u - v * 14u / 127u, n);
                        sub1 = "BIT";
                    }
                } else if (cc == 20u || cc == 21u || cc == 22u) {   /* Ausschnitt in ms des Samples */
                    uint32_t len = eng_sample_ms((uint32_t)sel_track);
                    uint32_t st = len * eng_get(sel_track, 20u) / 128u;
                    uint32_t en = st + (len - st) * eng_get(sel_track, 21u) / 127u;
                    uint32_t x = cc == 20u ? st : cc == 21u ? en - st : st + (en - st) * v / 128u;
                    uint_text(x, s2);
                    text_cat(s2, " MS");
                    sub1 = s2;
                    if (cc == 22u && eng_get(sel_track, 17u) < 64u)
                        sub2 = TXT("(NUR LOOP)", "(LOOP ONLY)");
                } else if (cc == 19u) {   /* Platz und Name */
                    uint_text(v + 1u, n);
                    sub1 = eng_sample_name((uint32_t)sel_track);
                } else if (cc == 10u) {   /* Panorama */
                    if (v == 64u)
                        big = TXT("MITTE", "CENTER");
                    else {
                        n[0] = v < 64u ? 'L' : 'R';
                        uint_text(v < 64u ? 64u - v : v - 64u, n + 1);
                    }
                }
            } else if (cc == 85u) {       /* Notenwert, Art, Millisekunden */
                uint32_t k = eng_dly_kind(v);
                big = eng_dly_name(v);
                sub1 = k == 1u ? TXT("TRIOLE", "TRIPLET") : k == 2u ? TXT("PUNKT.", "DOTTED") : "";
                uint_text(ms, s2);
                text_cat(s2, " MS");
                sub2 = s2;
            } else if (cc == 86u) {
                big = v >= 64u ? TXT("AN", "ON") : TXT("AUS", "OFF");
            } else if (cc == 24u) {       /* Vorverzoegerung in ms */
                uint_text(v * 200u / 127u, s2);
                text_cat(s2, " MS");
                sub1 = s2;
            } else if (cc == 25u) {       /* Hall-Laenge in Sekunden */
                uint32_t ds = (uint32_t)(3.0f * fm_exp2f((float)v * (5.06f / 127.0f)) + 0.5f);
                uint_text(ds / 10u, s2);
                text_cat(s2, TXT(",", "."));
                uint_text(ds % 10u, t);
                text_cat(s2, t);
                text_cat(s2, " S");
                sub1 = s2;
            }
            if (text_w(&FONT_L, big) <= 58)       /* der Wert so gross wie moeglich */
                text_mid(cx, 88, &FONT_L, big, C_HI);
            else
                text_mid(cx, 93, text_w(&FONT_M, big) <= 58 ? &FONT_M : &FONT_B, big, C_HI);
            text_mid(cx, 126, text_w(&FONT_B, sub1) <= 58 ? &FONT_B : &FONT_XS, sub1, C_GRAY);
            text_mid(cx, 146, text_w(&FONT_B, sub2) <= 58 ? &FONT_B : &FONT_XS, sub2, C_GRAY);
        }
        cv_blit(0, 44);
    }
    if (r & (R_PARAM | R_FOOT)) {         /* unten: eine Zeile */
        cv_begin(240, 28, C_BLACK);
        cv_rect(0, 0, 240, 2, C_LINE);
        if (trk == 3) {                   /* Bedingungen: welcher Schritt, wie viele belegt */
            t[0] = 0;
            if (lock_mode()) {
                text_cat(t, TXT("SCHRITT ", "STEP "));
                uint_text((uint32_t)ui.hold + 1u, n);
                text_cat(t, n);
                text_cat(t, "  ");
            } else {
                text_cat(t, TXT("REC + SCHRITT HALTEN  ", "REC + HOLD A STEP  "));
            }
            text_cat(t, "(");
            uint_text(cond_count(), n);
            text_cat(t, n);
            text_cat(t, "/20)");
            text_mid(120, 7, &FONT_S, t, lock_mode() ? C_HI : C_GRAY);
        } else if (trk == 1 && lock_mode()) {   /* Lock-Eingabe: welcher Schritt */
            t[0] = 0;
            text_cat(t, TXT("LOCK SCHRITT ", "LOCK STEP "));
            uint_text((uint32_t)ui.hold + 1u, n);
            text_cat(t, n);
            text_cat(t, "  (");
            uint_text(lock_count(), n);
            text_cat(t, n);
            text_cat(t, "/40)");
            text_mid(120, 7, &FONT_S, t, C_HI);
        } else if (trk == 2 && pg > 0u) {   /* Kompressor: wie viel er gerade wegnimmt */
            uint32_t gr = eng_comp_gr10(), w = gr > 200u ? 200u : gr;
            t[0] = 0;
            text_cat(t, TXT("ABSENK. ", "GAIN RED. "));
            uint_text(gr / 10u, n);
            text_cat(t, n);
            text_cat(t, TXT(",", "."));
            uint_text(gr % 10u, n);
            text_cat(t, n);
            text_cat(t, " DB");
            cv_text(8, 7, &FONT_S, t, C_WHITE);
            cv_rect(150, 13, 82, 6, C_LINE);
            cv_rect(150, 13, (int32_t)(w * 82u / 200u), 6, C_HI);
        } else if (trk == 2) {
            text_mid(120, 7, &FONT_S, TXT("SWING GEHOERT ZUM MUSTER", "SWING IS SAVED PER PATTERN"), C_GRAY);
        } else if (trk) {                 /* die Spur, fuer die das Menue gilt */
            t[0] = 0;
            text_cat(t, TXT("SPUR ", "TRACK "));
            uint_text(sel_track + 1u, n);
            text_cat(t, n);
            text_cat(t, "  ");
            text_cat(t, eng_sample_name(sel_track));
            text_mid(120, 7, &FONT_S, t, C_WHITE);
        } else if (halved && pg == 0u) {
            t[0] = 0;
            text_cat(t, TXT("ZU LANG: HALBIERT", "TOO LONG: HALVED"));
            text_mid(120, 7, &FONT_S, t, C_HI);
        }
        cv_blit(0, 212);
    }
}

static void draw(void)
{
    char t[48], n[12];
    uint32_t i, now = plat_ms(), sel = sel_track;

    uint8_t r = ui.redraw;
    static uint8_t last_layout = 0xFFu;
    uint8_t layout = ui.menu ? (uint8_t)(10u + ui.menu) : ui.view;
    ui.redraw = 0;
    if (layout != last_layout) {          /* andere Ansicht: einmal ganz leeren, dann alles neu */
        last_layout = layout;
        lcd_fill(0, 0, 240, 240, C_BLACK);
        r = R_ALL;
    }
    if (ui.menu != MENU_NONE) {
        draw_menu(r);
        return;
    }
    /* Kopf */
    if (r & R_HEAD) {
    cv_begin(240, 30, C_BLACK);
    if (now < ui.msg_until) {
        int32_t x = cv_text(8, 6, &FONT_B, ui.msg[0], C_WHITE);
        cv_text(x + 8, 6, &FONT_B, ui.msg[1], C_HI);
    } else {
        int32_t x;
        t[0] = 0;
        text_cat(t, TXT("MUSTER ", "PATTERN "));
        uint_text((uint32_t)pat_cur + 1u, n);
        text_cat(t, n);
        x = cv_text(8, 6, &FONT_B, t, C_WHITE);
        if (edited)
            cv_text(x + 2, 6, &FONT_B, "*", C_HI);
        if (pat_pending >= 0) {
            t[0] = 0;
            text_cat(t, "> ");
            uint_text((uint32_t)pat_pending + 1u, n);
            text_cat(t, n);
            cv_text(x + 14, 6, &FONT_B, t, C_HI);
        }
    }
    t[0] = 0;
    text_cat(t, "CPU ");
    uint_text(plat_cpu_pct(), n);
    text_cat(t, n);
    text_cat(t, "%  ");
    uint_text(bpm, n);
    text_cat(t, n);
    text_cat(t, " BPM");
    if (live)
        text_cat(t, "  LIVE");
    else if (ui.rec)
        text_cat(t, "  REC");
    if (now >= ui.msg_until)              /* (eine Meldung hat Vorrang) */
        cv_text(232 - text_w(&FONT_XS, t), 10, &FONT_XS, t, running ? C_HI : C_GRAY);
    cv_blit(0, 0);
    }

    if (ui.view == VIEW_SEQ) {
        /* das Raster auf dem ganzen Bildschirm: 8 Spuren x 16 Schritte, in zwei Streifen zu je 4 Spuren */
        uint32_t half, ps = play_step, st;
        if (!(r & R_GRID))
            return;
        for (half = 0; half < 2u; half++) {
            cv_begin(240, 100, C_BLACK);
            for (i = 4u * half; i < 4u * half + 4u; i++) {
                int32_t y = (int32_t)(i - 4u * half) * 25;
                int on = eng_sounding(i);
                uint32_t bits = seq[i], lmask = lock_steps(i), tl = tlen[i] < mlen ? tlen[i] : mlen;   /* (was nie erreicht wird: Strich) */
                uint32_t tps = ps < STEPS ? trk_step(i, ps) : 0xFFu;   /* der laufende Schritt dieser Spur */
                uint32_t cmask = cond_steps(i), rmask = rt_steps(i);
                if (i == sel)
                    cv_rect(0, y + 1, 240, 23, C_LINE);
                uint_text(i + 1u, n);
                if (mute >> i & 1u)               /* stumm: M statt der Nummer */
                    cv_text(2, y + 5, &FONT_S, "M", C_HI);
                else
                    cv_text(3, y + 5, &FONT_S, n, i == sel ? C_WHITE : C_GRAY);
                cv_text(16, y + 5, text_w(&FONT_S, eng_sample_name(i)) <= 66 ? &FONT_S : &FONT_XS, eng_sample_name(i),
                        on ? C_HI : (i == sel ? C_WHITE : C_GRAY));
                for (st = 0; st < STEPS; st++) {
                    int32_t x = 84 + (int32_t)st * 9 + (int32_t)(st / 4u) * 3;
                    uint16_t col = (bits >> st & 1u) ? (st == tps ? C_WHITE : (mute >> i & 1u) ? C_GRAY : C_HI)
                                                     : (st == tps ? C_GRAY : C_DIM);
                    if (st >= tl) {               /* hinter dem Ende der Spur: nur ein Strich */
                        cv_rect(x, y + 19, 7, 2, C_DIM);
                        continue;
                    }
                    cv_rect(x, y + 4, 7, 17, col);
                    if ((lmask >> st & 1u) && (bits >> st & 1u))   /* mit Locks: ein Strich unten */
                        cv_rect(x + 1, y + 16, 5, 3, st == tps ? C_HI : C_BLACK);
                    if ((cmask >> st & 1u) && (bits >> st & 1u))   /* mit Bedingung: ein Punkt oben */
                        cv_rect(x + 2, y + 6, 3, 3, st == tps ? C_HI : C_BLACK);
                    if ((rmask >> st & 1u) && (bits >> st & 1u)) {   /* mit Retrig: zwei Striche in der Mitte */
                        cv_rect(x + 1, y + 10, 5, 1, st == tps ? C_HI : C_BLACK);
                        cv_rect(x + 1, y + 13, 5, 1, st == tps ? C_HI : C_BLACK);
                    }
                }
            }
            cv_blit(0, 36 + (int32_t)half * 100);
        }
        return;
    }

    /* REGLER: die 8 Pult-Reihen der gewaehlten Spur (oder die Effekte, wenn zuletzt Kanal 9 kam): zwei Spalten zu je
     * 4 Reihen (links Reihe 1-4, rechts 5-8), grosse Raeder, der Name daneben, ohne Zahlen */
    if (!(r & R_PARAM))
        return;
    cv_begin(240, 28, C_BLACK);
    t[0] = 0;
    if (show_fx) {
        text_cat(t, TXT("EFFEKTE KANAL 9", "EFFECTS CHANNEL 9"));
    } else {
        text_cat(t, TXT("SPUR ", "TRACK "));
        uint_text(sel + 1u, n);
        text_cat(t, n);
        text_cat(t, " ");
        text_cat(t, eng_sample_name(sel));
    }
    cv_rect(0, 0, 240, 1, C_LINE);
    text_mid(120, 3, text_w(&FONT_M, t) <= 236 ? &FONT_M : &FONT_S, t, C_WHITE);
    cv_blit(0, 32);
    {
        uint32_t row, c;
        for (row = 0; row < 4u; row++) {
            cv_begin(240, 45, C_BLACK);
            for (c = 0; c < 2u; c++) {
                uint32_t k = row + 4u * c;
                int32_t x0 = (int32_t)c * 120;
                uint32_t v = show_fx ? eng_fx_get(FXROWS[k].cc) : trk_base(sel, ROWS[k].cc);
                float frac = show_fx && FXROWS[k].cc == 85u ? (float)v / (float)(ENG_DLY_N - 1u)
                             : show_fx && FXROWS[k].cc == 86u ? (v >= 64u ? 1.0f : 0.0f) : (float)v / 127.0f;
                knob(x0 + 28, 24, 19, frac);
                cv_text(x0 + 56, 11, &FONT_M, show_fx ? FXROWS[k].name : ROWS[k].name, C_GRAY);
            }
            cv_blit(0, 60 + (int32_t)row * 45);
        }
    }
}

void app_ui_init(void)
{
    ui.hold = -1;
    touch_on(1);
    lcd_fill(0, 0, 240, 240, C_BLACK);
    ui.redraw |= R_ALL;
}

void app_frame(void)
{
    static uint32_t next, last_midi, last_sound, last_step;
    uint32_t now = plat_ms(), snd = 0, i;
    input();
    preview_tick(now);
    ann_tick(now);
    for (i = 0; i < ENG_TRACKS; i++)
        snd |= (uint32_t)eng_sounding(i) << i;
    if (play_step != last_step || snd != last_sound) {   /* Lauflicht: nur das Raster */
        last_step = play_step;
        last_sound = snd;
        ui.redraw |= R_GRID;
    }
    {                                     /* Muster gewechselt, vorgemerkt oder veraendert */
        static int32_t last_pat = -2, last_pend = -2;
        static uint8_t last_edit = 2;
        if (pat_cur != last_pat || pat_pending != last_pend || edited != last_edit) {
            last_pat = pat_cur;
            last_pend = pat_pending;
            last_edit = edited;
            ui.redraw |= R_ALL;
        }
    }
    if (midi_count != last_midi) {        /* ein Pult-Wert: Werte, Fuss, Raster (Sample-Namen) */
        last_midi = midi_count;
        ui.redraw |= R_PARAM | R_FOOT | R_HEAD | R_GRID;
    }
    {                                     /* die Sample-Bank gewechselt: alles neu */
        static uint32_t last_bank = 0xFFFFFFFFu;
        if (eng_bank_count() != last_bank) {
            last_bank = eng_bank_count();
            ui.redraw |= R_ALL;
        }
    }
    if (lk_full) {
        lk_full = 0;
        app_say(TXT("LOCKS VOLL", "LOCKS FULL"), "40");
    }
    if (set_dirty_at && (int32_t)(now - set_dirty_at) >= 0) {   /* Einstellungen des Geraets speichern */
        set_dirty_at = 0;
        (void)plat_store_save(OBJ_SETTINGS, &settings, sizeof settings);
    }
    if (ui.menu == MENU_GLO && menu_page() > 0u) {   /* Kompressor-Anzeige: 10-mal je Sekunde */
        static uint32_t next_gr;
        if ((int32_t)(now - next_gr) >= 0) {
            next_gr = now + 100u;
            ui.redraw |= R_FOOT;
        }
    }
    if (ui.msg_until && now >= ui.msg_until) {
        ui.msg_until = 0;
        ui.redraw |= R_ALL;
    }
    if (now >= next) {                    /* CPU-Anzeige */
        next = now + 500u;
        ui.redraw |= R_HEAD;
    }
    if (ui.redraw)
        draw();
}

#ifdef PLAT_HOST
int app_expect(const char *what, int *got)
{
    if (!strcmp(what, "running"))
        *got = running;
    else if (!strcmp(what, "step"))
        *got = (int)play_step;
    else if (!strncmp(what, "fx", 2))    /* fxN: Effektwert CC N */
        *got = (int)eng_fx_get((uint32_t)atoi(what + 2));
    else if (!strcmp(what, "since"))
        *got = (int)since_step;
    else if (!strcmp(what, "live"))
        *got = live;
    else if (!strcmp(what, "rec"))
        *got = ui.rec;
    else if (!strcmp(what, "view"))
        *got = ui.view;
    else if (!strcmp(what, "bank"))
        *got = (int)eng_bank_count();
    else if (!strcmp(what, "menu"))
        *got = ui.menu;
    else if (!strcmp(what, "mute"))
        *got = mute;
    else if (!strcmp(what, "ncond"))
        *got = (int)cond_count();
    else if (!strncmp(what, "tpass", 5))
        *got = tpass[atoi(what + 5) & 7];
    else if (!strcmp(what, "mlen"))
        *got = mlen;
    else if (!strncmp(what, "tlen", 4))
        *got = tlen[atoi(what + 4) & 7];
    else if (!strcmp(what, "nlock"))
        *got = (int)lock_count();
    else if (!strcmp(what, "hold"))
        *got = ui.hold;
    else if (!strcmp(what, "swing"))
        *got = swing;
    else if (!strcmp(what, "master"))
        *got = settings.master;
    else if (!strcmp(what, "clock"))
        *got = settings.clock;
    else if (!strcmp(what, "ss"))
        *got = settings.startstop;
    else if (!strcmp(what, "clkout"))
        *got = (int)clock_out;
    else if (!strncmp(what, "cmp", 3))   /* cmpN: Kompressor-Wert N */
        *got = (int)eng_comp_get((uint32_t)atoi(what + 3));
    else if (!strcmp(what, "gr"))
        *got = (int)eng_comp_gr10();
    else if (!strcmp(what, "page"))
        *got = (int)menu_page();
    else if (!strcmp(what, "pat"))
        *got = (int)pat_cur;
    else if (!strcmp(what, "edited"))
        *got = edited;
    else if (!strcmp(what, "pending"))
        *got = (int)pat_pending;
    else if (!strcmp(what, "bpm"))
        *got = (int)bpm;
    else if (!strncmp(what, "seq", 3))   /* seqT: das Muster der Spur T */
        *got = (int)seq[atoi(what + 3) % ENG_TRACKS];
    else if (!strcmp(what, "lost"))
        *got = (int)(rt_lost + ev_lost);
    else if (!strcmp(what, "sel"))
        *got = (int)sel_track;
    else if (!strncmp(what, "sounding", 8))
        *got = eng_sounding((uint32_t)atoi(what + 8));
    else if (!strncmp(what, "cc", 2))    /* ccT_N: Spur T (0..7), CC N */
        *got = (int)eng_get((uint32_t)atoi(what + 2), (uint32_t)atoi(strchr(what, '_') + 1));
    else
        return 0;
    return 1;
}
#endif
