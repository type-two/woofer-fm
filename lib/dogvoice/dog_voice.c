/* SPDX-License-Identifier: MPL-2.0 */
/* The dog's voice (dog_voice.h). Its own -O2 unit; everything here but dv_set runs in the audio interrupt.
 *
 * The model, and where its numbers come from (README.md lists the papers):
 *   larynx   a band-limited pulse at the note's pitch. Dogs growl at 60-130 Hz, which is a bass register already.
 *   tract    three band-pass formants at the resonances of a tube closed at one end, F = (2n-1) c / 4L:
 *            11.7 cm for a small dog, 15 cm, 20.6 cm, and 26 cm for a very large one. Opening the mouth raises
 *            the first two (oo -> ah).
 *   jaw      a four-pole resonant low-pass over the lot: each note snaps it open and it closes again.
 *   chest    a sine at the pitch, added after the jaw so a closed jaw still has weight.
 *   bark     a louder, brighter, noisier start whose pitch falls on to the note.
 *   howl     the pitch glides to the new note and the mouth closes from ah to oo as it arrives.
 *   growl    a second pulse a little flat, and the whole voice chopped 24-42 times a second, unevenly.
 *   whine    a thin sine two to four octaves up (0.45-0.9 kHz) that droops on to its pitch.
 *   pant     noise through the tract, a breath out and a breath in by turns. */
#include "dog_voice.h"
#include "fastmath.h"

#define FS 44100.0f
#define CR 16u                           /* samples between control updates (0.36 ms) */
#define DTC ((float)CR / FS)

typedef struct {
    float a1, a2, a3, k, ic1, ic2;
} svf_t;

static inline void svf_set(svf_t *s, float f, float q)
{
    float g = fm_tanf(FM_PI * f / FS);
    s->k = 1.0f / q;
    s->a1 = 1.0f / (1.0f + g * (g + s->k));
    s->a2 = g * s->a1;
    s->a3 = g * s->a2;
}

static inline float svf_bp(svf_t *s, float x)   /* band-pass, gain 1 at its centre */
{
    float v3 = x - s->ic2, v1 = s->a1 * s->ic1 + s->a2 * v3, v2 = s->ic2 + s->a2 * s->ic1 + s->a3 * v3;
    s->ic1 = 2.0f * v1 - s->ic1;
    s->ic2 = 2.0f * v2 - s->ic2;
    return v1 * s->k;
}

/* a breed: the tract's three resonances (Hz, mouth half open), the chest's share, a bark's fall (semitones, ms) */
static const struct {
    float f[3], chest, bark_semi, bark_ms, size;   /* size: the jaw's reach against the hound's, (F1 / 425)^0.7 */
} BREED[NBREED] = {
    {{748.0f, 2244.0f, 3739.0f}, 0.12f, 14.0f, 18.0f, 1.49f},     /* 11.7 cm */
    {{583.0f, 1750.0f, 2917.0f}, 0.32f, 10.0f, 30.0f, 1.25f},     /* 15 cm */
    {{425.0f, 1274.0f, 2124.0f}, 0.50f, 8.0f, 45.0f, 1.00f},      /* 20.6 cm */
    {{337.0f, 1010.0f, 1683.0f}, 0.68f, 6.0f, 65.0f, 0.85f},      /* 26 cm */
};

static struct {
    dv_params_t p;
    volatile uint8_t fresh;              /* p changed: derive again */
    /* derived from p */
    float gcoef, treat, wag_rate, wag_w, pw, norm, jaw_hz, jaw01, bite, res, env_oct, growl, whine, pant;
    float dcoef, rcoef, mdec, bdec, size;
    /* the note */
    float pitch, target, span, bend;
    uint8_t gate, howling, howled, attack, barking, running, whine_oct;
    float amp, peak, arate;
    float menv, benv, renv, wenv, howl_v;
    /* oscillators */
    float ph1, ph2, inc1, inc2, inv1, inv2, wph, winc, lph, rph, rinc, vph;
    uint32_t rnd;
    /* filters */
    svf_t fm[3], pf[2];
    float fgain[3];
    float l1, l2, l3, l4, la, la_to;
    /* breath */
    float penv, plevel;
    uint32_t pattack, pfree;
    uint32_t tick;
    dv_meter_t meter;
} d;

static inline float noise(void)
{
    d.rnd = d.rnd * 1664525u + 1013904223u;
    return (float)(int32_t)d.rnd * (1.0f / 2147483648.0f);
}

static inline float blep(float t, float dt, float inv)
{
    if (t < dt) {
        t *= inv;
        return t + t - t * t - 1.0f;
    }
    if (t > 1.0f - dt) {
        t = (t - 1.0f) * inv;
        return t * t + t + t + 1.0f;
    }
    return 0.0f;
}

static inline float pulse(float ph, float inc, float inv, float pw)
{
    float t2 = ph + 1.0f - pw;
    if (t2 >= 1.0f)
        t2 -= 1.0f;
    return (ph < pw ? 1.0f : -1.0f) + blep(ph, inc, inv) - blep(t2, inc, inv) - (2.0f * pw - 1.0f);
}

float dv_fetch_gate(uint32_t fetch) { return 0.30f + 0.65f * (float)(fetch > DV_MAX ? DV_MAX : fetch) / (float)DV_MAX; }

static void derive(void)
{
    const dv_params_t *p = &d.p;
    float lead = (float)p->lead / 16.0f, fetch = (float)p->fetch / 16.0f, food = (float)p->food / 16.0f, tau;
    d.fresh = 0;
    tau = 0.008f * fm_exp2f(lead * 6.5f);                  /* a howl's glide: 8 ms .. 0.72 s */
    d.gcoef = DTC / (tau + DTC);
    d.treat = (float)p->treats / (float)DV_TREATS_MAX;
    d.wag_rate = 0.25f * fm_exp2f((float)p->wag_speed / 16.0f * 5.6f);   /* 0.25 .. 12 wags a second */
    d.wag_w = (float)p->wag_width / 16.0f;
    d.pw = 0.5f - 0.41f * food;                            /* bowl: a square, hollow; bone: a narrow buzzing pulse */
    d.norm = 0.5f / fm_sqrtf(d.pw * (1.0f - d.pw));        /* the same loudness whatever the width */
    d.jaw01 = (float)p->jaw / (float)DV_JAW_MAX;
    d.jaw_hz = 110.0f * fm_exp2f(d.jaw01 * 5.3f);          /* 110 Hz .. 4.3 kHz */
    d.bite = (float)p->bite / 16.0f;
    d.res = 0.86f * d.bite;
    d.env_oct = 0.4f + 4.2f * d.bite;
    d.growl = (float)p->growl / 16.0f;
    d.whine = (float)p->whine / 16.0f;
    d.pant = (float)p->pant / 16.0f;
    tau = 0.07f * fm_exp2f(fetch * 6.0f);                  /* the note dies away: 70 ms .. 4.5 s */
    d.dcoef = fm_expf(-1.0f / (tau * FS));
    tau = 0.008f + fetch * fetch * 0.11f;                  /* and stops when let go: 8 ms .. 0.12 s */
    d.rcoef = fm_expf(-1.0f / (tau * FS));
    tau = 0.08f * fm_exp2f(fetch * 3.5f);                  /* the jaw closes again: 80 ms .. 0.9 s */
    d.mdec = 1.0f - DTC / tau;
    d.bdec = 1.0f - DTC / (BREED[p->breed % NBREED].bark_ms * 0.001f);
    d.size = BREED[p->breed % NBREED].size;
}

void dv_init(void)
{
    uint32_t i;
    d.rnd = 0x1234567u;
    d.pitch = d.target = 33.0f;
    d.la = d.la_to = 0.02f;
    d.span = 1.0f;
    for (i = 0; i < 3u; i++)
        svf_set(&d.fm[i], BREED[1].f[i], 5.0f);
    svf_set(&d.pf[0], 1750.0f, 1.2f);
    svf_set(&d.pf[1], 3500.0f, 1.5f);
    d.fresh = 1;
}

void dv_set(const dv_params_t *p)
{
    d.p = *p;
    d.fresh = 1;
}

void dv_note_on(int note, int bark, int howl)
{
    float f, k;
    d.target = (float)note;
    if (howl && d.gate && d.amp > 0.001f) {              /* a howl: glide there, swell, no new attack */
        d.span = fm_fabsf(d.target - d.pitch);
        if (d.span < 0.01f)
            d.span = 0.01f;
        d.howling = d.howled = 1;
        d.attack = 1;
        d.arate = 1.0f / (0.03f * FS);
    } else {
        d.pitch = d.target;
        d.howling = d.howled = 0;
        d.attack = 1;
        d.arate = 1.0f / (0.003f * FS);
        d.menv = 1.0f;
        d.wenv = 1.0f;
        d.benv = 0.0f;
        f = 440.0f * fm_exp2f((d.target - 69.0f) * (1.0f / 12.0f));   /* the whine: the octave that lands in 450-900 Hz */
        for (k = 4.0f, d.whine_oct = 2; f * k < 450.0f && d.whine_oct < 5u; k *= 2.0f)
            d.whine_oct++;
    }
    d.barking = 0;
    d.peak = 1.0f;
    if (bark) {                                          /* a bark: louder, brighter, noisy, its pitch falling in */
        d.barking = 1;
        d.peak = 1.0f + 0.9f * d.treat;
        d.menv = 1.0f + 0.7f * d.treat;
        d.benv = d.renv = 1.0f;
        d.attack = 1;
        if (!d.howling)
            d.arate = d.peak / (0.002f * FS);
    }
    d.gate = 1;
}

void dv_note_off(void) { d.gate = 0; }
void dv_bend(float semitones) { d.bend = semitones; }
void dv_running(int on) { d.running = (uint8_t)(on != 0); }

void dv_pant(int inward)
{
    const float *f = BREED[d.p.breed % NBREED].f;
    if (d.pant <= 0.0f)
        return;
    svf_set(&d.pf[0], f[1] * (inward ? 0.72f : 1.0f), 1.3f);
    svf_set(&d.pf[1], f[2] * (inward ? 0.9f : 1.25f), 1.6f);
    d.plevel = d.pant * (inward ? 0.34f : 0.6f);
    d.pattack = (uint32_t)(0.012f * FS);
}

void dv_panic(void)
{
    d.gate = 0;
    d.amp = 0.0f;
    d.penv = 0.0f;
    d.pattack = 0;
    d.l1 = d.l2 = d.l3 = d.l4 = 0.0f;
}

const dv_meter_t *dv_meter(void) { return &d.meter; }

static void control(void)                /* every CR samples: the slow things */
{
    const float *bf = BREED[d.p.breed % NBREED].f;
    float p, f0, m, fc, wag, oo, t = d.barking ? d.treat : 0.0f;
    if (d.fresh)
        derive();
    if (d.howling) {                     /* the howl's glide; the mouth follows how far there is still to go */
        d.pitch += (d.target - d.pitch) * d.gcoef;
        d.howl_v = fm_fabsf(d.target - d.pitch) / d.span;
        if (d.howl_v < 0.02f) {
            d.pitch = d.target;
            d.howling = 0;
        }
    } else {
        d.howl_v *= 0.98f;
    }
    d.menv *= d.mdec;
    d.benv *= d.bdec;
    d.renv *= 1.0f - DTC / 0.12f;
    d.wenv *= 1.0f - DTC / 0.12f;
    d.lph += d.wag_rate * DTC;
    if (d.lph >= 1.0f)
        d.lph -= 1.0f;
    wag = fm_sin_turns(d.lph);
    d.vph += 6.5f * DTC;
    if (d.vph >= 1.0f)
        d.vph -= 1.0f;

    p = d.pitch + d.bend + BREED[d.p.breed % NBREED].bark_semi * t * d.benv;
    f0 = fm_clampf(440.0f * fm_exp2f((p - 69.0f) * (1.0f / 12.0f)), 16.0f, 3000.0f);
    d.inc1 = f0 / FS;
    d.inv1 = 1.0f / d.inc1;
    d.inc2 = d.inc1 * fm_exp2f(-(0.10f + 0.45f * d.growl) * (1.0f / 12.0f));
    d.inv2 = 1.0f / d.inc2;
    d.winc = d.inc1 * (float)(1u << d.whine_oct) * fm_exp2f((2.5f * d.wenv + 0.25f * fm_sin_turns(d.vph)) * (1.0f / 12.0f));
    if (d.winc > 0.2f)
        d.winc = 0.2f;

    /* the mouth: the jaw's setting, each note's snap, a howl's ah -> oo, the tail, a bark's gape */
    oo = d.howled ? 1.0f - d.howl_v : 0.0f;              /* a howl ends with the mouth nearly shut */
    m = fm_clampf(d.jaw01 * 0.55f + d.menv * (0.2f + 0.3f * d.bite) + 0.5f * d.howl_v - 0.3f * oo + 0.15f * wag * d.wag_w + 0.4f * t,
                   0.0f, 1.2f);
    svf_set(&d.fm[0], bf[0] * (0.55f + 0.75f * m), 5.0f);
    svf_set(&d.fm[1], bf[1] * (0.60f + 0.50f * m), 7.0f);
    svf_set(&d.fm[2], bf[2] * (0.90f + 0.10f * m), 8.0f);
    d.fgain[0] = 1.6f * (0.5f + 0.5f * m);
    d.fgain[1] = 1.3f * (0.3f + 0.7f * m);
    d.fgain[2] = 0.8f * (0.2f + 0.8f * m);
    fc = d.jaw_hz * d.size * fm_exp2f(d.menv * d.env_oct + 2.0f * d.howl_v - 1.2f * oo + 1.5f * wag * d.wag_w + 2.4f * t);
    fc = fm_clampf(fc, 60.0f, 7000.0f);
    d.la_to = 1.0f - fm_expf(-FM_TWO_PI * fc / FS);

    /* the growl's chop: 24-42 a second, each one a different length */
    if (d.rph >= 1.0f || d.rinc <= 0.0f) {
        d.rph = d.rph >= 1.0f ? d.rph - 1.0f : 0.0f;
        d.rinc = (24.0f + 18.0f * d.growl) * (0.75f + 0.25f * (noise() + 1.0f)) / FS;
    }
    /* the voice's own breath when no walk is running: 5.3 pants a second while it sounds */
    if (!d.running && d.pant > 0.0f && d.amp > 0.02f) {
        if (d.pfree == 0u) {
            d.pfree = (uint32_t)(FS / (2.0f * 5.33f) / (float)CR);
            d.tick++;
            dv_pant((int)(d.tick & 1u));
        }
        d.pfree--;
    } else if (!d.running) {
        d.pfree = 0;
    }

    d.meter.mouth = m > 1.0f ? 1.0f : m;
    d.meter.level = d.amp;
    d.meter.pitch = p;
    d.meter.wag = wag;
    d.meter.bark = d.barking ? d.renv : 0.0f;       /* (the slower of the bark's two fades: long enough to see) */
    d.meter.howl = d.howling ? d.howl_v : 0.0f;
    d.meter.pant = d.penv;
    d.meter.gate = d.gate;
}

void dv_render(float *out, uint32_t n)
{
    static uint32_t left;
    const float chest = BREED[d.p.breed % NBREED].chest;
    uint32_t i;
    for (i = 0; i < n; i++) {
        float x, v, am, s, y, in, w, pn, nb;
        if (left == 0u) {
            control();
            left = CR;
        }
        left--;
        /* the note's loudness */
        if (d.attack) {
            d.amp += d.arate;
            if (d.amp >= d.peak) {
                d.amp = d.peak;
                d.attack = 0;
            }
        } else {
            d.amp *= d.gate ? d.dcoef : d.rcoef;
        }
        if (d.amp < 1e-5f && !d.gate)
            d.amp = 0.0f;
        /* the larynx: one pulse, and for a growl a second a little flat */
        d.ph1 += d.inc1;
        if (d.ph1 >= 1.0f)
            d.ph1 -= 1.0f;
        d.ph2 += d.inc2;
        if (d.ph2 >= 1.0f)
            d.ph2 -= 1.0f;
        x = pulse(d.ph1, d.inc1, d.inv1, d.pw);
        if (d.growl > 0.0f)
            x += 0.7f * d.growl * pulse(d.ph2, d.inc2, d.inv2, d.pw);
        x *= d.norm;
        nb = d.barking ? (d.benv + 0.5f * d.renv) * d.treat : 0.0f;   /* a bark is rough: breath in the larynx */
        if (nb > 0.001f)
            x += 1.4f * nb * noise();
        d.rph += d.rinc;
        am = 1.0f;
        if (d.growl > 0.0f && d.rph < 0.4f) {
            s = fm_sin_turns(d.rph * 1.25f);                /* half a sine over the first 0.4 of the cycle */
            am = 1.0f - 0.8f * d.growl * s * s;
        }
        x *= am;
        /* the tract */
        v = 0.5f * x + d.fgain[0] * svf_bp(&d.fm[0], x) + d.fgain[1] * svf_bp(&d.fm[1], x) +
            d.fgain[2] * svf_bp(&d.fm[2], x);
        /* the jaw: four poles and their ring */
        d.la += (d.la_to - d.la) * 0.01f;
        in = fm_tanhf(0.5f * v - 4.0f * d.res * (d.l4 - 0.2f * v));
        d.l1 += d.la * (in - d.l1) + 1e-18f;
        d.l2 += d.la * (d.l1 - d.l2);
        d.l3 += d.la * (d.l2 - d.l3);
        d.l4 += d.la * (d.l3 - d.l4);
        y = d.l4 * (2.5f + 2.6f * d.res);
        /* the chest, under everything */
        y += chest * 0.62f * am * fm_sin_turns(d.ph1);
        y = fm_tanhf(y * d.amp * 0.9f) * 0.62f;
        /* the whine, thin and high */
        if (d.whine > 0.0f) {
            d.wph += d.winc;
            if (d.wph >= 1.0f)
                d.wph -= 1.0f;
            w = fm_sin_turns(d.wph);
            y += (w + 0.25f * w * w * w) * d.whine * 0.30f * (d.amp > 1.0f ? 1.0f : d.amp);
        }
        /* the breath */
        if (d.pattack) {
            d.pattack--;
            d.penv += (1.0f - d.penv) * 0.006f;
        } else {
            d.penv *= 0.99955f;
        }
        if (d.penv > 0.0005f) {
            pn = noise();
            y += (svf_bp(&d.pf[0], pn) + 0.6f * svf_bp(&d.pf[1], pn)) * d.penv * d.plevel;
        }
        out[i] = y;
    }
}
