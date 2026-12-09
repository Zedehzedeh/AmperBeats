/* SPDX-License-Identifier: MPL-2.0 */
/* Klangerzeugung.
 * Signalweg je Spur: Sample (linear interpoliert, Tonhoehe) -> Filter (7 Typen wie beim Digitakt)
 * -> Lautstaerke-Huellkurve (Attack, Hold, Decay) -> Uebersteuerung -> Lautstaerke, Panorama.
 * Die Filterfrequenz bewegt eine eigene Huellkurve (ADSR, CC 70-73) mit der Staerke CC 77 (64 = keine).
 * Wirksame CCs (Digitakt-Nummern): 7 Lautstaerke, 10 Panorama, 16 Tonhoehe, 70-73 Filter-Huellkurve,
 * 74 Filterfrequenz, 75 Resonanz, 76 Filtertyp, 77 Huellkurvenstaerke,
 * 78 Attack, 79 Hold, 80 Decay, 81 Uebersteuerung, 82 Delay-Anteil, 83 Hall-Anteil, 95 Spurlautstaerke.
 * Effekte (Kanal 9): Delay 85 Zeit, 86 Ping-Pong, 87 Breite, 88 Rueckkopplung, 89 Tiefen weg, 90 Hoehen weg,
 * 91 Anteil zum Hall, 92 Lautstaerke; Hall 24 Vorverzoegerung, 25 Abklingzeit, 26/27 Klangregler Frequenz/Staerke,
 * 28 Tiefen weg, 29 Hoehen weg, 31 Lautstaerke (30 nur gespeichert).
 * Delay-Puffer: 16 Bit im grossen Pool-Speicher, Hall-Puffer: Gleitkomma. Das Delay speichert mit halber Abtastrate
 * (22050 Hz): derselbe Puffer reicht so fuer 2 s; gelesen wird mit voller Rate, zwischen den Werten verbunden. */
#include "../variant.h"                  /* TXT: Sprache der Anzeige */
#include "engine.h"
#include "samples.h"
#include "fastmath.h"

/* ------------------------------------------------------------ Sample-Bank --- */
/* Die Bank im Flash (eng_bank_set; die App prueft sie vorher): Kopf 16 Bytes, bis 127 Eintraege zu 32 Bytes, die Daten
 * ab Byte 4096. Eintrag: Name (12 Bytes), Anfang (ab dem Bank-Anfang), Werte, Abtastrate, Format, Merker.
 * Format 0: 16 Bit; 1: 4-Bit-IMA-ADPCM in Bloecken zu 256 Werten (132 Bytes: Wert 0 als int16, Index, 0, dann die
 * Werte 1..255 als Halbbytes, das niedrige zuerst). Merker Bit 0: Schleife ueber das ganze Sample (Single Cycle). */
typedef struct {
    char name[12];
    uint32_t off, frames, rate;
    uint8_t fmt, flags;
    uint16_t rsv;
    uint32_t rsv2;
} bank_ent_t;
static const uint8_t *bank;              /* 0: keine Bank (die Test-Klaenge spielen) */
static volatile uint8_t bank_kill;       /* die Bank wechselt: Stimmen, die aus ihr spielen, beenden */
static uint32_t bank_n;

static const bank_ent_t *bank_ent(uint32_t i) { return (const bank_ent_t *)(const void *)(bank + 16u + 32u * i); }

void eng_bank_set(const uint8_t *b)
{
    bank_kill = 1;
    bank = b;
    bank_n = b ? (uint32_t)(b[6] | b[7] << 8) : 0u;
}
uint32_t eng_bank_count(void) { return bank ? bank_n : 0u; }
uint32_t eng_sample_slots(void) { return bank ? bank_n : SMP_N; }   /* waehlbare Plaetze */
void eng_bank_name(uint32_t i, char *dst)   /* 13 Bytes */
{
    uint32_t k;
    for (k = 0; k < 12u && bank && i < bank_n && bank_ent(i)->name[k]; k++)
        dst[k] = bank_ent(i)->name[k];
    dst[k] = 0;
}

static const int16_t IMA_STEP[89] = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45, 50, 55, 60, 66, 73, 80, 88, 97,
    107, 118, 130, 143, 157, 173, 190, 209, 230, 253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796,
    876, 963, 1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327, 3660, 4026, 4428, 4871,
    5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442, 11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623,
    27086, 29794, 32767};
static const int8_t IMA_IDX[8] = {-1, -1, -1, -1, 2, 4, 6, 8};

static void ima_block(const uint8_t *b, int16_t *out)   /* ein Block: 256 Werte */
{
    int32_t pred = (int16_t)(b[0] | b[1] << 8), idx = b[2], i;
    out[0] = (int16_t)pred;
    for (i = 1; i < 256; i++) {
        uint32_t nib = (b[4 + (i - 1) / 2] >> (((i - 1) & 1) * 4)) & 15u;
        int32_t st = IMA_STEP[idx], d = st >> 3;
        if (nib & 4u) d += st;
        if (nib & 2u) d += st >> 1;
        if (nib & 1u) d += st >> 2;
        pred += (nib & 8u) ? -d : d;
        pred = pred > 32767 ? 32767 : pred < -32768 ? -32768 : pred;
        idx += IMA_IDX[nib & 7u];
        idx = idx < 0 ? 0 : idx > 88 ? 88 : idx;
        out[i] = (int16_t)pred;
    }
}

typedef struct {
    uint8_t cc[128];                     /* die zuletzt empfangenen Werte */
    /* Stimme: die Quelle */
    const int16_t *d;                    /* 16 Bit (oder 0) */
    const uint8_t *ima;                  /* 4 Bit (oder 0) */
    uint32_t len;
    uint8_t loop, from_bank, rev;        /* Schleife; aus der Bank; rueckwaerts */
    uint32_t beg, end, lbeg;             /* der gespielte Ausschnitt und der Schleifenanfang (Werte) */
    uint32_t rate;                       /* Abtastrate des Samples (Anzeige) */
    int32_t cblk;                        /* 4 Bit: der Block im Zwischenspeicher (-1 keiner) */
    int16_t cache[256];
    float pos, step_note;                /* step_note: Schritt ohne Tune-CC */
    float vel;
    uint8_t gate, stage;                 /* stage: 0 still, 1 Attack, 2 Hold, 3 Decay */
    float env, hold_left;
    /* Filter und Glaettung */
    float ic1, ic2, g, k;
    float op;                            /* Zustand des 1-Pol-Filters (LP1 / HP1) */
    float fenv;                          /* Filter-Huellkurve 0..1 */
    uint8_t fstage;                      /* 0 still, 1 Attack, 2 Decay/Sustain, 3 Release */
    uint8_t fresh;                       /* neu angeschlagen: Pegel und Filter sofort auf Ziel (nicht einblenden) */
    float gl, gr;                        /* geglaettete Kanalpegel */
    float sd, sr;                        /* geglaettete Anteile zu Delay und Hall */
    /* LFO (CC 102-109) */
    float lph;                           /* Phase 0..1 (ohne Startpunkt) */
    float lt;                            /* Sekunden seit der letzten Note (Fade) */
    float lrnd, lhb, lhu;                /* Zufallswert; gehaltener Wert (HOLD) */
    float lplast;                        /* letzte Phase (fuer neuen Zufallswert) */
    uint8_t lstop;                       /* EINMAL / HALB: am Ende stehen geblieben */
} trk_t;

/* Filtertypen (CC 76, 7 gleich breite Bereiche) */
static const char *const FLT_NAME[7] = {"LP2", "LP1", "HP1", "HP2", "BP", "BS", "PK"};
const char *eng_flt_name(uint32_t v) { return FLT_NAME[(v & 0x7Fu) * 7u / 128u]; }

static trk_t T[ENG_TRACKS];

/* LFO: Tempo als Notenwert (CC 102 in 16 gleich breiten Bereichen), Laenge in Viertelnoten */
static const struct { float beats; const char *name; } LFOV[ENG_LFO_N] = {
    {0.0625f, "1/64"}, {0.125f, "1/32"}, {1.0f / 6.0f, "1/16T"}, {0.25f, "1/16"}, {1.0f / 3.0f, "1/8T"},
    {0.5f, "1/8"}, {2.0f / 3.0f, "1/4T"}, {1.0f, "1/4"}, {4.0f / 3.0f, "1/2T"}, {2.0f, "1/2"},
    {4.0f, TXT("1 TAKT", "1 BAR")}, {8.0f, TXT("2 TAKTE", "2 BARS")}, {16.0f, TXT("4 TAKTE", "4 BARS")}, {32.0f, TXT("8 TAKTE", "8 BARS")}, {64.0f, TXT("16 T.", "16 BARS")}, {128.0f, TXT("32 T.", "32 BARS")},
};
const char *eng_lfo_name(uint32_t v) { return LFOV[(v & 0x7Fu) * ENG_LFO_N / 128u].name; }
uint32_t eng_lfo_ms(uint32_t v, uint32_t bpm)
{
    return (uint32_t)(LFOV[(v & 0x7Fu) * ENG_LFO_N / 128u].beats * 60000.0f / (float)(bpm ? bpm : 120u) + 0.5f);
}
static uint32_t lfo_rng = 0x2545F491u;
static float lfo_random(void)            /* -1 .. 1 */
{
    lfo_rng = lfo_rng * 1664525u + 1013904223u;
    return (float)(int32_t)lfo_rng * (1.0f / 2147483648.0f);
}

/* ------------------------------------------------------------------ Effekte --- */
#include "plat.h"                        /* PLAT_POOL */
#define DLY_N 44112u                     /* 2 s bei halber Rate (und etwas Rand: die Ganze bei 120 BPM passt) */
#define DLY_MAX_S (2.0f * (float)(DLY_N - 4u) / ENG_SR)
#define PRE_N 8820u                      /* Hall-Vorverzoegerung bis 0,2 s */
static const uint16_t COMB_LEN[8] = {1093, 1163, 1249, 1327, 1393, 1459, 1523, 1583};   /* Freeverb-Laengen x 0,98 (Platz) */
static const uint16_t AP_LEN[4] = {556, 441, 341, 225};
#define SPREAD 23u
#define COMB_SUM (1093u + 1163u + 1249u + 1327u + 1393u + 1459u + 1523u + 1583u + 8u * SPREAD)
#define AP_SUM (556u + 441u + 341u + 225u + 4u * SPREAD)
static int16_t dly_buf[2][DLY_N] PLAT_POOL;     /* Delay: 16 Bit (Echos klingen ohnehin ab) */
static float comb_buf[2][COMB_SUM] PLAT_POOL;   /* Hall: Gleitkomma, sonst bleibt ein leiser Ausklang haengen */
static float ap_buf[2][AP_SUM];                 /* (im normalen RAM: der Pool ist voll) */
static int16_t pre_buf[PRE_N];
#define QS 8192.0f                       /* 16-Bit-Speicher: 1.0 = 8192 (4-fach Reserve) */

static uint8_t FX[128];
static float fx_bpm = 120.0f;
static struct {
    uint32_t w;                          /* Schreibstelle (halbe Rate) */
    uint32_t ph;                         /* 0 / 1: erste / zweite Haelfte eines Schreibschritts */
    float accl, accr;                    /* der Mittelwert zweier Eingangswerte */
    float d;                             /* Verzoegerung in Samples (volle Rate), geglaettet */
    float hpl, hpr, hpxl, hpxr, lpl, lpr;
} dly;
static struct {
    uint32_t pw;
    uint32_t cw[2][8], aw[2][4];         /* Schreibstellen */
    uint32_t co[2][8], ao[2][4];         /* Anfang je Puffer */
    float cf[2][8];                      /* Daempfung im Kamm */
    float hp, hpx, lp;
} rev;
static float snd_d[2u * 256u], snd_r[2u * 256u];

/* die 18 Notenwerte: Laenge in Vierteln, Name, Art */
static const struct { float beats; const char *name; uint8_t kind; } DLYV[ENG_DLY_N] = {
    {0.125f * 2.0f / 3.0f, "1/32T", 1}, {0.125f, "1/32", 0}, {0.25f * 2.0f / 3.0f, "1/16T", 1},
    {0.1875f, "1/32.", 2}, {0.25f, "1/16", 0}, {0.5f * 2.0f / 3.0f, "1/8T", 1},
    {0.375f, "1/16.", 2}, {0.5f, "1/8", 0}, {2.0f / 3.0f, "1/4T", 1},
    {0.75f, "1/8.", 2}, {1.0f, "1/4", 0}, {4.0f / 3.0f, "1/2T", 1},
    {1.5f, "1/4.", 2}, {2.0f, "1/2", 0}, {8.0f / 3.0f, "1/1T", 1},
    {3.0f, "1/2.", 2}, {4.0f, "1/1", 0}, {6.0f, "1/1.", 2},
};
const char *eng_dly_name(uint32_t i) { return DLYV[i < ENG_DLY_N ? i : ENG_DLY_DEFAULT].name; }
uint32_t eng_dly_kind(uint32_t i) { return DLYV[i < ENG_DLY_N ? i : ENG_DLY_DEFAULT].kind; }

static float dly_seconds(uint32_t i, float bpm, uint32_t *halved)   /* zu lang: halbieren, bis es passt */
{
    float sec = DLYV[i < ENG_DLY_N ? i : ENG_DLY_DEFAULT].beats * 60.0f / fm_maxf(bpm, 30.0f);
    uint32_t h = 0;
    while (sec > DLY_MAX_S) {
        sec *= 0.5f;
        h++;
    }
    if (halved)
        *halved = h;
    return sec;
}
uint32_t eng_dly_ms(uint32_t i, uint32_t bpm, uint32_t *halved)
{
    return (uint32_t)(dly_seconds(i, (float)bpm, halved) * 1000.0f + 0.5f);
}

static const uint8_t FX_DEFAULTS[][2] = {
    {85, ENG_DLY_DEFAULT}, {86, 0}, {87, 127}, {88, 60}, {89, 0}, {90, 127}, {91, 0}, {92, 100},
    {24, 8}, {25, 80}, {26, 64}, {27, 100}, {28, 32}, {29, 96}, {30, 0}, {31, 100},
};

void eng_fx_cc(uint32_t cc, uint32_t val)
{
    if (cc == 85u) {                     /* Digitakt-Zeit (128stel-Noten) -> der naechste Notenwert */
        float b = (float)(val ? val : 1u) / 32.0f, best = 1e9f;
        uint32_t i, bi = ENG_DLY_DEFAULT;
        for (i = 0; i < ENG_DLY_N; i++) {
            float r = b > DLYV[i].beats ? b / DLYV[i].beats : DLYV[i].beats / b;
            if (r < best) {
                best = r;
                bi = i;
            }
        }
        FX[85] = (uint8_t)bi;
        return;
    }
    if (cc < 128u)
        FX[cc] = (uint8_t)(val & 0x7Fu);
}
void eng_dly_set(uint32_t idx) { FX[85] = (uint8_t)(idx < ENG_DLY_N ? idx : ENG_DLY_N - 1u); }
uint32_t eng_fx_get(uint32_t cc) { return cc < 128u ? FX[cc] : 0u; }
void eng_set_bpm(float bpm) { fx_bpm = bpm; }

static void fx_init(void)
{
    uint32_t c, i, o;
    for (i = 0; i < sizeof FX_DEFAULTS / sizeof FX_DEFAULTS[0]; i++)
        FX[FX_DEFAULTS[i][0]] = FX_DEFAULTS[i][1];
    for (c = 0; c < 2u; c++) {
        for (i = 0; i < DLY_N; i++)
            dly_buf[c][i] = 0;
        for (i = 0; i < COMB_SUM; i++)
            comb_buf[c][i] = 0.0f;
        for (i = 0; i < AP_SUM; i++)
            ap_buf[c][i] = 0.0f;
        o = 0;
        for (i = 0; i < 8u; i++) {
            rev.co[c][i] = o;
            rev.cw[c][i] = 0;
            rev.cf[c][i] = 0.0f;
            o += COMB_LEN[i] + (c ? SPREAD : 0u);
        }
        o = 0;
        for (i = 0; i < 4u; i++) {
            rev.ao[c][i] = o;
            rev.aw[c][i] = 0;
            o += AP_LEN[i] + (c ? SPREAD : 0u);
        }
    }
    for (i = 0; i < PRE_N; i++)
        pre_buf[i] = 0;
    dly.d = 22050.0f;
}

static inline int16_t q16(float x)     /* gerundet (nicht abgeschnitten: sonst bricht ein leiser Ausklang ab) */
{
    x = x * QS + (x >= 0.0f ? 0.5f : -0.5f);
    return (int16_t)(x > 32767.0f ? 32767.0f : x < -32767.0f ? -32767.0f : x);
}
static inline float onepole(float fc) { return 1.0f - fm_expf(-6.2831853f * fc / ENG_SR); }

/* die Sends in snd_d / snd_r verarbeiten und zu lr addieren */
static void fx_render(float *lr, uint32_t n)
{
    const uint8_t *f = FX;
    uint32_t i, c, k;
    /* Delay: ein Notenwert im Tempo; laenger als 2 s: halbiert */
    float d_t = dly_seconds(f[85], fx_bpm, 0) * ENG_SR;
    float fb = (float)f[88] / 127.0f * 0.98f;
    float width = ((float)f[87] - 64.0f) / 63.0f;
    int pingpong = f[86] >= 64u;
    float d_hp = onepole(20.0f * fm_exp2f((float)f[89] * (8.0f / 127.0f)));
    float d_lp = onepole(fm_minf(200.0f * fm_exp2f((float)f[90] * (6.7f / 127.0f)), 0.45f * ENG_SR));
    float d_vol = ((float)f[92] / 100.0f) * ((float)f[92] / 100.0f);
    float d2r = ((float)f[91] / 127.0f) * ((float)f[91] / 127.0f);
    /* Hall */
    uint32_t pre = (uint32_t)((float)f[24] / 127.0f * (float)(PRE_N - 1u));
    /* Abklingzeit (auf -60 dB): 0 -> 0,3 s, 64 -> 1,8 s, 80 -> 2,7 s, 127 -> 10 s; je Kammfilter die passende Rueckkopplung */
    float rt60 = 0.3f * fm_exp2f((float)f[25] * (5.06f / 127.0f));
    float cg[2][8];
    float damp_c = onepole(500.0f * fm_exp2f((float)f[26] * (5.0f / 127.0f)));
    float shelf = (float)f[27] / 127.0f;
    float r_hp = onepole(20.0f * fm_exp2f((float)f[28] * (8.0f / 127.0f)));
    float r_lp = onepole(fm_minf(200.0f * fm_exp2f((float)f[29] * (6.7f / 127.0f)), 0.45f * ENG_SR));
    float r_vol = ((float)f[31] / 100.0f) * ((float)f[31] / 100.0f);
    for (c = 0; c < 2u; c++)
        for (k = 0; k < 8u; k++)
            cg[c][k] = fm_exp2f(-9.966f * (float)(COMB_LEN[k] + (c ? SPREAD : 0u)) / (ENG_SR * rt60));
    if (d_t > 2.0f * (float)(DLY_N - 4u))
        d_t = 2.0f * (float)(DLY_N - 4u);
    if (d_t < 6.0f)
        d_t = 6.0f;

    for (i = 0; i < n; i++) {
        float il = snd_d[2u * i], ir = snd_d[2u * i + 1u], yl, yr, rp, fr, m, sd, wl, wr, rin, ol = 0.0f, or_ = 0.0f;
        uint32_t ip, a, b;
        /* --- Delay --- */
        dly.d += (d_t - dly.d) * 0.0005f;                       /* Zeitwechsel gleitet (wie ein Band) */
        /* Lesestelle in Puffer-Schritten (halbe Rate); der zuletzt geschriebene ist w - 1 */
        rp = (float)dly.w - 1.0f + 0.5f * (float)dly.ph - 0.5f * dly.d;
        while (rp < 0.0f)
            rp += (float)DLY_N;
        ip = (uint32_t)rp;
        fr = rp - (float)ip;
        a = ip % DLY_N;
        b = (ip + 1u) % DLY_N;
        yl = ((float)dly_buf[0][a] + ((float)dly_buf[0][b] - (float)dly_buf[0][a]) * fr) * (1.0f / QS);
        yr = ((float)dly_buf[1][a] + ((float)dly_buf[1][b] - (float)dly_buf[1][a]) * fr) * (1.0f / QS);
        /* Filter im Rueckweg */
        dly.lpl += (yl - dly.lpl) * d_lp;
        dly.lpr += (yr - dly.lpr) * d_lp;
        dly.hpxl += (dly.lpl - dly.hpxl) * d_hp;
        dly.hpxr += (dly.lpr - dly.hpxr) * d_hp;
        wl = dly.lpl - dly.hpxl;
        wr = dly.lpr - dly.hpxr;
        if (pingpong) {                  /* links rein, dann hin und her */
            dly.accl += ((il + ir) * 0.7071f + fb * wr) * 0.5f;
            dly.accr += (fb * wl) * 0.5f;
        } else {
            dly.accl += (il + fb * wl) * 0.5f;
            dly.accr += (ir + fb * wr) * 0.5f;
        }
        if (dly.ph) {                    /* jeder zweite Wert: der Mittelwert in den Puffer */
            dly_buf[0][dly.w] = q16(dly.accl);
            dly_buf[1][dly.w] = q16(dly.accr);
            dly.accl = dly.accr = 0.0f;
            dly.w = (dly.w + 1u) % DLY_N;
        }
        dly.ph ^= 1u;
        m = (wl + wr) * 0.5f;            /* Breite */
        sd = (wl - wr) * 0.5f * width;
        yl = (m + sd) * d_vol;
        yr = (m - sd) * d_vol;
        lr[2u * i] += yl;
        lr[2u * i + 1u] += yr;
        /* --- Hall: Eingang mono, Vorverzoegerung, Filter --- */
        rin = (snd_r[2u * i] + snd_r[2u * i + 1u] + (yl + yr) * d2r) * 0.5f;
        pre_buf[rev.pw] = q16(rin);
        rin = (float)pre_buf[(rev.pw + PRE_N - pre) % PRE_N] * (1.0f / QS);
        rev.pw = (rev.pw + 1u) % PRE_N;
        rev.lp += (rin - rev.lp) * r_lp;
        rev.hpx += (rev.lp - rev.hpx) * r_hp;
        rin = (rev.lp - rev.hpx) * 0.03f;
        for (c = 0; c < 2u; c++) {
            float acc = 0.0f;
            for (k = 0; k < 8u; k++) {   /* 8 Kammfilter parallel */
                uint32_t len = COMB_LEN[k] + (c ? SPREAD : 0u), w = rev.cw[c][k];
                float *buf = &comb_buf[c][rev.co[c][k]];
                float y = buf[w], filt;
                rev.cf[c][k] += (y - rev.cf[c][k]) * damp_c;    /* Hoehen daempfen (Klangregler) */
                filt = rev.cf[c][k] + shelf * (y - rev.cf[c][k]);
                buf[w] = fm_flush(rin + filt * cg[c][k]);
                rev.cw[c][k] = w + 1u >= len ? 0u : w + 1u;
                acc += y;
            }
            for (k = 0; k < 4u; k++) {   /* 4 Allpaesse hintereinander */
                uint32_t len = AP_LEN[k] + (c ? SPREAD : 0u), w = rev.aw[c][k];
                float *buf = &ap_buf[c][rev.ao[c][k]];
                float bo = buf[w];
                buf[w] = fm_flush(acc + bo * 0.5f);
                acc = bo - acc;
                rev.aw[c][k] = w + 1u >= len ? 0u : w + 1u;
            }
            if (c)
                or_ = acc;
            else
                ol = acc;
        }
        lr[2u * i] += ol * r_vol;
        lr[2u * i + 1u] += or_ * r_vol;
    }
    for (c = 0; c < 2u; c++)
        for (k = 0; k < 8u; k++)
            rev.cf[c][k] = fm_flush(rev.cf[c][k]);
    dly.lpl = fm_flush(dly.lpl);
    dly.lpr = fm_flush(dly.lpr);
    dly.hpxl = fm_flush(dly.hpxl);
    dly.hpxr = fm_flush(dly.hpxr);
    rev.lp = fm_flush(rev.lp);
    rev.hpx = fm_flush(rev.hpx);
}

enum { ST_IDLE, ST_ATK, ST_HOLD, ST_DEC };

static const uint8_t DEFAULTS[][2] = {   /* CC, Grundwert */
    {17, 0}, {18, 0}, {20, 0}, {21, 127}, {22, 0},
    {102, 60}, {103, 0}, {104, 64}, {105, 0}, {106, 0}, {107, 0}, {108, 0}, {109, 64},
    {7, 100}, {10, 64}, {16, 64}, {74, 127}, {75, 0}, {78, 0}, {79, 127}, {80, 127}, {81, 0}, {95, 100},
    {76, 0}, {77, 64}, {82, 0}, {83, 0}, {23, 100},
    {70, 0}, {71, 64}, {72, 0}, {73, 64},
};

void eng_init(void)
{
    uint32_t t, i;
    for (t = 0; t < ENG_TRACKS; t++) {
        trk_t *s = &T[t];
        for (i = 0; i < 128u; i++)
            s->cc[i] = 0;
        for (i = 0; i < sizeof DEFAULTS / sizeof DEFAULTS[0]; i++)
            s->cc[DEFAULTS[i][0]] = DEFAULTS[i][1];
        s->cc[19] = (uint8_t)t;          /* Sample-Platz: Spur 1 spielt Platz 1 usw. */
        s->d = SMP[t].data;
        s->len = SMP[t].len;
        s->cblk = -1;
        s->stage = ST_IDLE;
        s->env = 0.0f;
        s->g = 1.0f;
        s->k = 1.4f;
        s->gl = s->gr = 0.0f;
        s->ic1 = s->ic2 = 0.0f;
    }
    fx_init();
}

/* die LFO-Welle an Phase p: b zweiseitig (-1..1), u einseitig (0..1) */
static void lfo_wave(trk_t *s, float b_p, float *b, float *u)
{
    float p = b_p - (float)(int32_t)b_p, v;
    switch (s->cc[106] * 7u / 128u) {
    case 0: v = p < 0.25f ? 4.0f * p : p < 0.75f ? 2.0f - 4.0f * p : 4.0f * p - 4.0f; break;   /* Dreieck */
    case 1: v = fm_sinf(6.2831853f * p); break;                                               /* Sinus */
    case 2: v = p < 0.5f ? 1.0f : -1.0f; break;                                               /* Rechteck */
    case 3: v = 1.0f - 2.0f * p; break;                                                       /* Saege (fallend) */
    case 4:                                                                                   /* Exponential (0..1) */
        *u = (fm_expf(-4.0f * p) - 0.0183156f) * (1.0f / 0.9816844f);
        *b = *u;
        return;
    case 5: *b = *u = p; return;                                                              /* Rampe (0..1) */
    default:                                                                                  /* Zufall je Schwingung */
        if (p < s->lplast)
            s->lrnd = lfo_random();
        s->lplast = p;
        v = s->lrnd;
        break;
    }
    *b = v;
    *u = (v + 1.0f) * 0.5f;
}
static float lfo_period(const trk_t *s)  /* Sekunden je Schwingung */
{
    return LFOV[s->cc[102] * ENG_LFO_N / 128u].beats * 60.0f / (fx_bpm > 1.0f ? fx_bpm : 120.0f);
}
static float lfo_amount(const trk_t *s)  /* Tiefe mal Fade */
{
    float d = fm_clampf(((float)s->cc[109] - 64.0f) / 63.0f, -1.0f, 1.0f), f = 1.0f;
    int32_t fv = (int32_t)s->cc[104] - 64;
    if (fv != 0) {                       /* Fade: Laenge bis 8 Schwingungen; negativ einblenden, positiv ausblenden */
        float len = (float)(fv < 0 ? -fv : fv) / 64.0f * 8.0f * lfo_period(s);
        f = fm_clampf(s->lt / len, 0.0f, 1.0f);
        if (fv > 0)
            f = 1.0f - f;
    }
    return d * f;
}
static void lfo_now(trk_t *s, float *b, float *u)   /* der jetzige Wert (HOLD: der gehaltene) */
{
    if (s->cc[108] * 5u / 128u == 2u) {
        *b = s->lhb;
        *u = s->lhu;
    } else {
        lfo_wave(s, s->lph + (float)s->cc[107] / 128.0f, b, u);
    }
}
static void lfo_advance(trk_t *s, uint32_t n)
{
    uint32_t mode = s->cc[108] * 5u / 128u;
    s->lt += (float)n / ENG_SR;
    if (s->lt > 1000.0f)
        s->lt = 1000.0f;
    if (s->lstop)
        return;
    s->lph += (float)n / (lfo_period(s) * ENG_SR);
    if (mode == 3u && s->lph >= 1.0f) {        /* EINMAL */
        s->lph = 1.0f;
        s->lstop = 1;
    } else if (mode == 4u && s->lph >= 0.5f) { /* HALB */
        s->lph = 0.5f;
        s->lstop = 1;
    } else {
        s->lph -= (float)(int32_t)s->lph;
    }
}

uint32_t eng_get(uint32_t t, uint32_t cc) { return t < ENG_TRACKS && cc < 128u ? T[t].cc[cc] : 0u; }
int eng_sounding(uint32_t t) { return t < ENG_TRACKS && T[t].stage != ST_IDLE; }
const char *eng_sample_name(uint32_t t)
{
    static char nm[ENG_TRACKS][13];
    uint32_t i;
    if (t >= ENG_TRACKS)
        return "";
    i = T[t].cc[19];
    if (!bank)
        return SMP[i % SMP_N].name;
    if (i >= bank_n)
        return TXT("LEER", "EMPTY");
    eng_bank_name(i, nm[t]);
    return nm[t];
}

void eng_cc(uint32_t t, uint32_t cc, uint32_t val)
{
    if (t < ENG_TRACKS && cc < 128u)
        T[t].cc[cc] = (uint8_t)(val & 0x7Fu);
}

uint32_t eng_sample_ms(uint32_t t)        /* die Laenge des Samples der Spur in ms (0: keins) */
{
    uint32_t i;
    if (t >= ENG_TRACKS)
        return 0;
    i = T[t].cc[19];
    if (!bank)
        return SMP[i % SMP_N].len * 1000u / SMP_RATE;
    if (i >= bank_n || !bank_ent(i)->rate)
        return 0;
    return bank_ent(i)->frames * 1000u / bank_ent(i)->rate;     /* (passt in 32 Bit: hoechstens ~530000 Werte) */
}

void eng_note_on(uint32_t t, int32_t semis, uint32_t vel)
{
    trk_t *s;
    if (t >= ENG_TRACKS || !vel)
        return;
    s = &T[t];
    {                                    /* die Quelle: ein Platz der Bank, sonst ein Test-Klang */
        uint32_t i = s->cc[19];
        float rate = (float)SMP_RATE;
        const uint8_t *b = bank;
        if (b) {
            const bank_ent_t *e;
            if (i >= bank_n)
                return;                   /* leerer Platz: still */
            e = bank_ent(i);
            if (!e->frames)
                return;
            s->d = e->fmt == 0u ? (const int16_t *)(const void *)(b + e->off) : 0;
            s->ima = e->fmt == 1u ? b + e->off : 0;
            s->len = e->frames;
            s->loop = e->flags & 1u;
            s->from_bank = 1;
            rate = (float)e->rate;
        } else {
            s->d = SMP[i % SMP_N].data;
            s->ima = 0;
            s->len = SMP[i % SMP_N].len;
            s->loop = 0;
            s->from_bank = 0;
        }
        s->cblk = -1;
        s->rate = (uint32_t)rate;
        s->step_note = rate / ENG_SR * fm_exp2f((float)semis / 12.0f);
    }
    {                                    /* LFO: je nach Modus neu starten oder einen Wert festhalten */
        uint32_t mode = s->cc[108] * 5u / 128u;
        float b, u;
        s->lt = 0.0f;
        if (mode == 1u || mode == 3u || mode == 4u) {
            s->lph = 0.0f;
            s->lstop = 0;
            s->lplast = 2.0f;            /* (Zufall: gleich ein neuer Wert) */
        } else if (mode == 2u) {
            lfo_wave(s, s->lph + (float)s->cc[107] / 128.0f, &b, &u);   /* der laufende Wert */
            s->lhb = b;
            s->lhu = u;
        }
    }
    if (s->loop) {                       /* Single Cycle: immer die ganze Schwingung, vorwaerts */
        s->beg = s->lbeg = 0;
        s->end = s->len;
        s->rev = 0;
    } else {                             /* Abspielart (CC 17), Start (20), Laenge (21), Schleifenpunkt (22) */
        uint32_t mode = s->cc[17] * 4u / 128u;
        {                                /* Start, auch vom LFO verschoben (Ziel START) */
            int32_t st = (int32_t)s->cc[20];
            if (s->cc[105] * ENG_LFO_DEST / 128u == 7u) {
                float b, u;
                lfo_now(s, &b, &u);
                st += (int32_t)(lfo_amount(s) * b * 127.0f);
                st = st < 0 ? 0 : st > 127 ? 127 : st;
            }
            s->beg = s->len * (uint32_t)st / 128u;
        }
        s->end = s->beg + (s->len - s->beg) * s->cc[21] / 127u;
        if (s->end > s->len)
            s->end = s->len;
        if (s->end < s->beg + 2u) {
            if (s->beg + 2u > s->len)
                return;                   /* nichts zu spielen */
            s->end = s->beg + 2u;
        }
        s->lbeg = s->beg + (s->end - s->beg) * s->cc[22] / 128u;
        s->loop = mode >= 2u;
        s->rev = (uint8_t)(mode & 1u);
    }
    s->pos = s->rev ? (float)s->end - 1.001f : (float)s->beg;
    s->vel = (float)vel / 127.0f;
    s->gate = 1;
    s->stage = ST_ATK;
    s->env = 0.0f;
    s->ic1 = s->ic2 = s->op = 0.0f;      /* (das Filter neu: kein Rest vom letzten Schlag) */
    s->fstage = 1;
    s->fenv = 0.0f;
    s->fresh = 1;
}

void eng_note_off(uint32_t t)
{
    if (t < ENG_TRACKS)
        T[t].gate = 0;
}

/* Zeit aus CC: 0 -> 0 s, 127 -> 6 s, dazwischen kubisch (feiner bei kurzen Zeiten) */
static float cc_time(uint32_t v)
{
    float x = (float)v / 127.0f;
    return x * x * x * 6.0f;
}

/* Master-Kompressor (auf der Summe, nach Delay und Hall; gehoert zum Geraet, nicht zum Muster).
 * Werte 0..127 ausser RATIO (0..3) und SIDECHAIN (0 aus, 1..8 Spur). */
static uint8_t CMP[ENG_CMP_N] = {127, 1, 85, 72, 0, 127, 0};
static float cmp_env, cmp_g = 1.0f, cmp_gt = 1.0f;
static volatile float cmp_gr_db;         /* (Anzeige) */
static float scb[256];                   /* Sidechain: der Ausgang der gewaehlten Spur */
void eng_comp_set(uint32_t i, uint32_t v)
{
    static const uint8_t MAXV[ENG_CMP_N] = {127, 3, 127, 127, 127, 127, 8};
    if (i < ENG_CMP_N)
        CMP[i] = (uint8_t)(v > MAXV[i] ? MAXV[i] : v);
}
uint32_t eng_comp_get(uint32_t i) { return i < ENG_CMP_N ? CMP[i] : 0u; }
uint32_t eng_comp_gr10(void) { return (uint32_t)(cmp_gr_db * 10.0f + 0.5f); }
float eng_comp_thr_db(uint32_t v) { return -40.0f + (float)v * (40.0f / 127.0f); }
float eng_comp_atk_ms(uint32_t v) { return 0.1f * fm_exp2f((float)v * (9.9658f / 127.0f)); }   /* 0,1 .. 100 ms */
float eng_comp_rel_ms(uint32_t v) { return 10.0f * fm_exp2f((float)v * (7.6439f / 127.0f)); }  /* 10 ms .. 2 s */
float eng_comp_makeup_db(uint32_t v) { return (float)v * (20.0f / 127.0f); }

static void comp_render(float *lr, uint32_t n)
{
    static const float SLOPE[4] = {0.5f, 0.75f, 0.875f, 1.0f};   /* 1 - 1/Ratio: 2:1 4:1 8:1 MAX */
    float thr = eng_comp_thr_db(CMP[0]), slope = SLOPE[CMP[1] & 3u];
    float aa = 1.0f - fm_expf(-1.0f / (eng_comp_atk_ms(CMP[2]) * 0.001f * ENG_SR));
    float ar = 1.0f - fm_expf(-1.0f / (eng_comp_rel_ms(CMP[3]) * 0.001f * ENG_SR));
    float mk = fm_exp2f(eng_comp_makeup_db(CMP[4]) * (3.3219281f / 20.0f));
    float wet = (float)CMP[5] / 127.0f, dry = 1.0f - wet;
    uint32_t i, sc = CMP[6];
    for (i = 0; i < n; i++) {
        float l = lr[2u * i], r = lr[2u * i + 1u], d, g;
        if (sc)
            d = scb[i];
        else {
            d = l < 0.0f ? -l : l;
            g = r < 0.0f ? -r : r;
            if (g > d)
                d = g;
        }
        cmp_env += (d - cmp_env) * (d > cmp_env ? aa : ar);
        if ((i & 15u) == 0u) {           /* die Verstaerkung alle 16 Werte neu */
            float over = 6.0206f * fm_log2f(cmp_env + 1e-9f) - thr, gr = over > 0.0f ? over * slope : 0.0f;
            cmp_gt = fm_exp2f(-gr * (3.3219281f / 20.0f));
            cmp_gr_db = gr;
        }
        cmp_g += (cmp_gt - cmp_g) * 0.05f;
        g = dry + wet * cmp_g * mk;
        lr[2u * i] = l * g;
        lr[2u * i + 1u] = r * g;
    }
    cmp_env = fm_flush(cmp_env);
}

void eng_render(float *lr, uint32_t n)
{
    uint32_t t, i;
    if (n > 256u)
        n = 256u;
    if (bank_kill) {                     /* die Bank wechselt: ihre Stimmen enden */
        bank_kill = 0;
        for (t = 0; t < ENG_TRACKS; t++)
            if (T[t].from_bank)
                T[t].stage = ST_IDLE;
    }
    for (i = 0; i < 2u * n; i++)
        lr[i] = snd_d[i] = snd_r[i] = 0.0f;
    for (i = 0; i < n; i++)
        scb[i] = 0.0f;
    for (t = 0; t < ENG_TRACKS; t++) {
        trk_t *s = &T[t];
        const uint8_t *c = s->cc;
        float step, atk_inc, dec_mul, hold, g_t, k_t, drive, drive_norm, lvl, pan, gl_t, gr_t, sd_t, sr_t;
        float fc, depth, f_atk, f_dec, f_sus, f_rel, bq, slvl;
        float lb0, lu0, lb1, lu1, lam, step1, lofs0, lofs1;
        int dec_inf;
        uint32_t ftype, ldest = s->cc[105] * ENG_LFO_DEST / 128u;
        lfo_now(s, &lb0, &lu0);          /* LFO: Wert am Anfang und am Ende des Blocks */
        lam = lfo_amount(s);
        lfo_advance(s, n);
        lfo_now(s, &lb1, &lu1);
        if (s->stage == ST_IDLE) {
            s->gl = s->gr = 0.0f;
            continue;
        }
        /* die Parameter einmal je Block */
        {                                /* Tonhoehe in ganzen Halbtoenen (-24 .. +24) */
            float sv = ((float)c[16] - 64.0f) * (24.0f / 63.0f);
            int32_t si = (int32_t)(sv + (sv >= 0.0f ? 0.5f : -0.5f));
            step = s->step_note * fm_exp2f((float)si / 12.0f);
            step1 = step;
            if (ldest == 0u && lam != 0.0f) {   /* Ziel TON: bis eine Oktave, ueber den Block gleitend */
                step1 = step * fm_exp2f(lam * lb1);
                step *= fm_exp2f(lam * lb0);
            }
        }
        {                                /* Bit-Reduktion (CC 18: 0 aus, sonst 16 .. 2 Bit) und Sample-Pegel (CC 23) */
            int32_t cb = (int32_t)c[18];
            uint32_t bits;
            if (ldest == 8u)             /* Ziel BITS */
                cb = (int32_t)fm_clampf((float)cb + lam * lb0 * 127.0f, 0.0f, 127.0f);
            bits = cb ? 16u - (uint32_t)cb * 14u / 127u : 0u;
            bq = bits ? (float)(1u << (bits - 1u)) : 0.0f;
            slvl = ((float)c[23] / 100.0f) * ((float)c[23] / 100.0f);
        }
        {
            float a = cc_time(c[78]);
            atk_inc = a > 0.0005f ? 1.0f / (a * ENG_SR) : 1.0f;
        }
        dec_inf = c[80] >= 127u && !s->loop;   /* "bis zum Ende"; ein Loop hat keins: */
        {
            float d = c[80] >= 127u && s->loop ? 0.3f : cc_time(c[80]);   /* dort nach dem Loslassen 0,3 s */
            if (d < 0.003f)
                d = 0.003f;
            dec_mul = fm_expf(-6.9f / (d * ENG_SR));         /* auf -60 dB in der Decay-Zeit */
        }
        hold = c[79] >= 127u ? -1.0f : cc_time(c[79]) * ENG_SR;   /* -1: halten, solange die Note gedrueckt ist */
        fc = 20.0f * fm_exp2f((float)c[74] * (10.2f / 127.0f));
        fc = fm_minf(fc, 0.45f * ENG_SR);
        g_t = fm_tanf(3.14159265f * fc / ENG_SR);
        k_t = 1.414f * (1.0f - 0.97f * (ldest == 2u ? fm_clampf((float)c[75] + lam * lb0 * 127.0f, 0.0f, 127.0f)
                                                    : (float)c[75]) / 127.0f);   /* Ziel RESO */
        lofs0 = ldest == 1u ? lam * lb0 * 127.0f : 0.0f;   /* Ziel FILTER: Verschiebung der Frequenz (CC-Stufen) */
        lofs1 = ldest == 1u ? lam * lb1 * 127.0f : 0.0f;
        if (ldest == 1u && lam != 0.0f) {
            float cut = fm_clampf((float)c[74] + lofs0, 0.0f, 127.0f);
            fc = fm_minf(20.0f * fm_exp2f(cut * (10.2f / 127.0f)), 0.45f * ENG_SR);
            g_t = fm_tanf(3.14159265f * fc / ENG_SR);
        }
        ftype = c[76] * 7u / 128u;
        depth = ((float)c[77] - 64.0f) / 64.0f;                 /* -1 .. +1 */
        {
            float a = cc_time(c[70]), d = fm_maxf(cc_time(c[71]), 0.003f), r = fm_maxf(cc_time(c[73]), 0.003f);
            f_atk = a > 0.0005f ? 1.0f / (a * ENG_SR) : 1.0f;
            f_dec = fm_expf(-6.9f / (d * ENG_SR));
            f_rel = fm_expf(-6.9f / (r * ENG_SR));
            f_sus = (float)c[72] / 127.0f;
        }
        drive = c[81] ? 1.0f + ((float)c[81] / 127.0f) * ((float)c[81] / 127.0f) * 15.0f : 0.0f;
        drive_norm = drive > 0.0f ? 1.0f / fm_tanhf(drive) : 1.0f;
        lvl = ((float)c[95] / 100.0f) * ((float)c[95] / 100.0f) * ((float)c[7] / 100.0f) * ((float)c[7] / 100.0f)
              * s->vel * 0.5f;
        if (ldest == 3u && lam != 0.0f) {   /* Ziel LAUT: bei voller Tiefe bis ganz leise */
            float w = lam > 0.0f ? lu0 : 1.0f - lu0;
            lvl *= 1.0f - (lam > 0.0f ? lam : -lam) * (1.0f - w);
        }
        pan = (ldest == 4u ? fm_clampf((float)c[10] + lam * lb0 * 64.0f, 0.0f, 127.0f) : (float)c[10]) / 127.0f * 1.5707963f;
        gl_t = lvl * fm_cosf(pan) * 1.4142f;
        gr_t = lvl * fm_sinf(pan) * 1.4142f;
        {                                /* Anteile zu Delay und Hall (Ziele DELAY / HALL) */
            float d = ldest == 5u ? fm_clampf((float)c[82] + lam * lb0 * 127.0f, 0.0f, 127.0f) : (float)c[82];
            float r = ldest == 6u ? fm_clampf((float)c[83] + lam * lb0 * 127.0f, 0.0f, 127.0f) : (float)c[83];
            sd_t = (d / 127.0f) * (d / 127.0f);
            sr_t = (r / 127.0f) * (r / 127.0f);
        }
        if (s->fresh) {                  /* Anschlag: die Glaettung gilt nur fuers Drehen, nicht fuer den Beginn */
            float cut = fm_clampf((float)c[74] + lofs0, 0.0f, 127.0f);   /* (die Filter-Huellkurve beginnt bei 0) */
            s->gl = gl_t;
            s->gr = gr_t;
            s->sd = sd_t;
            s->sr = sr_t;
            s->g = fm_tanf(3.14159265f * fm_minf(20.0f * fm_exp2f(cut * (10.2f / 127.0f)), 0.45f * ENG_SR) / ENG_SR);
            s->k = k_t;
            s->fresh = 0;
        }

        for (i = 0; i < n; i++) {
            uint32_t ip;
            float fr, x, a1, a2, a3, v1, v2, v3;
            if (s->stage == ST_IDLE)
                break;
            /* Sample lesen: im Ausschnitt beg..end, vorwaerts oder rueckwaerts, mit Schleife ab lbeg */
            if (!s->rev) {
                if (s->pos + 1.0f >= (float)s->end) {
                    if (!s->loop) {
                        s->stage = ST_IDLE;
                        s->env = 0.0f;
                        break;
                    }
                    while (s->pos >= (float)s->end)   /* nahtlos zurueck zum Schleifenanfang */
                        s->pos -= (float)(s->end - s->lbeg);
                }
            } else if (s->pos < (float)(s->loop ? s->lbeg : s->beg)) {
                if (!s->loop) {
                    s->stage = ST_IDLE;
                    s->env = 0.0f;
                    break;
                }
                while (s->pos < (float)s->lbeg)       /* rueckwaerts: vom Schleifenanfang wieder ans Ende */
                    s->pos += (float)(s->end - s->lbeg);
            }
            ip = (uint32_t)s->pos;
            if (ip >= s->len)
                ip = s->len - 1u;
            fr = s->pos - (float)ip;
            {
                uint32_t in = ip + 1u < s->end ? ip + 1u : (s->loop && !s->rev ? s->lbeg : ip);
                float a, b;
                if (s->d) {
                    a = (float)s->d[ip];
                    b = (float)s->d[in];
                } else {                  /* 4 Bit: blockweise entpacken */
                    int32_t blk = (int32_t)(ip >> 8);
                    if (blk != s->cblk) {
                        ima_block(s->ima + 132u * (uint32_t)blk, s->cache);
                        s->cblk = blk;
                    }
                    a = (float)s->cache[ip & 255u];
                    if ((in >> 8) == (uint32_t)blk)
                        b = (float)s->cache[in & 255u];
                    else {                /* der erste Wert des naechsten Blocks steht in seinem Kopf */
                        const uint8_t *h = s->ima + 132u * (in >> 8);
                        b = (float)(int16_t)(h[0] | h[1] << 8);
                    }
                }
                x = (a + (b - a) * fr) * (1.0f / 32768.0f) * slvl;
                if (bq > 0.0f)            /* Bit-Reduktion: grobe Stufen */
                    x = (float)(int32_t)(x * bq) / bq;
            }
            {
                float st = step + (step1 - step) * ((float)i / (float)n);
                s->pos += s->rev ? -st : st;
            }
            /* Filter-Huellkurve */
            switch (s->fstage) {
            case 1:
                s->fenv += f_atk;
                if (s->fenv >= 1.0f) {
                    s->fenv = 1.0f;
                    s->fstage = 2;
                }
                break;
            case 2:
                s->fenv = f_sus + (s->fenv - f_sus) * f_dec;
                if (!s->gate)
                    s->fstage = 3;
                break;
            case 3:
                s->fenv *= f_rel;
                break;
            default:
                break;
            }
            /* die Frequenz mit Huellkurve: alle 16 Samples neu (sonst zu teuer) */
            if ((depth != 0.0f || (lofs0 != 0.0f || lofs1 != 0.0f)) && (i & 15u) == 0u) {
                float cut = fm_clampf((float)c[74] + depth * s->fenv * 127.0f
                                      + lofs0 + (lofs1 - lofs0) * ((float)i / (float)n), 0.0f, 127.0f);
                g_t = fm_tanf(3.14159265f * fm_minf(20.0f * fm_exp2f(cut * (10.2f / 127.0f)), 0.45f * ENG_SR) / ENG_SR);
            }
            /* Filter, Werte geglaettet */
            s->g += (g_t - s->g) * (depth != 0.0f || lofs0 != 0.0f || lofs1 != 0.0f ? 0.05f : 0.01f);
            s->k += (k_t - s->k) * 0.01f;
            if (ftype == 1u || ftype == 2u) {   /* 1-Pol (6 dB): LP1 / HP1 */
                float G = s->g / (1.0f + s->g), v = (x - s->op) * G, lp = v + s->op;
                s->op = lp + v;
                x = ftype == 1u ? lp : x - lp;
            } else {                            /* Zustandsvariablenfilter (12 dB) */
                a1 = 1.0f / (1.0f + s->g * (s->g + s->k));
                a2 = s->g * a1;
                a3 = s->g * a2;
                v3 = x - s->ic2;
                v1 = a1 * s->ic1 + a2 * v3;
                v2 = s->ic2 + a2 * s->ic1 + a3 * v3;
                s->ic1 = 2.0f * v1 - s->ic1;
                s->ic2 = 2.0f * v2 - s->ic2;
                switch (ftype) {
                case 3u: x = x - s->k * v1 - v2; break;                     /* HP2 */
                case 4u: x = s->k * v1; break;                              /* BP */
                case 5u: x = x - s->k * v1; break;                          /* BS (Kerbe) */
                case 6u: x = x + s->k * v1 * (float)c[75] * (3.0f / 127.0f); break;   /* PK: Anhebung mit der Resonanz */
                default: x = v2; break;                                     /* LP2 */
                }
            }
            /* Huellkurve */
            switch (s->stage) {
            case ST_ATK:
                s->env += atk_inc;
                if (s->env >= 1.0f) {
                    s->env = 1.0f;
                    s->stage = ST_HOLD;
                    s->hold_left = hold;
                }
                break;
            case ST_HOLD:
                if (s->hold_left < 0.0f) {
                    if (!s->gate)
                        s->stage = ST_DEC;
                } else if ((s->hold_left -= 1.0f) <= 0.0f) {
                    s->stage = ST_DEC;
                }
                break;
            case ST_DEC:
                if (!dec_inf) {
                    s->env *= dec_mul;
                    if (s->env < 0.0001f) {
                        s->stage = ST_IDLE;
                        s->env = 0.0f;
                    }
                }
                break;
            default:
                break;
            }
            x *= s->env;
            /* Uebersteuerung */
            if (drive > 0.0f)
                x = fm_tanhf(x * drive) * drive_norm;
            /* Pegel und Panorama, geglaettet */
            s->gl += (gl_t - s->gl) * 0.005f;
            s->gr += (gr_t - s->gr) * 0.005f;
            {
                float l = x * s->gl, r = x * s->gr;
                if (t + 1u == CMP[6])    /* Sidechain-Spur: ihr Pegel steuert den Kompressor */
                    scb[i] = fm_maxf(l < 0.0f ? -l : l, r < 0.0f ? -r : r);
                lr[2u * i] += l;
                lr[2u * i + 1u] += r;
                s->sd += (sd_t - s->sd) * 0.005f;
                s->sr += (sr_t - s->sr) * 0.005f;
                snd_d[2u * i] += l * s->sd;
                snd_d[2u * i + 1u] += r * s->sd;
                snd_r[2u * i] += l * s->sr;
                snd_r[2u * i + 1u] += r * s->sr;
            }
        }
        s->ic1 = fm_flush(s->ic1);
        s->ic2 = fm_flush(s->ic2);
        s->op = fm_flush(s->op);
        s->fenv = fm_flush(s->fenv);
    }
    fx_render(lr, n);
    comp_render(lr, n);
}
