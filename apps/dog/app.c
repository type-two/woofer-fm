/* SPDX-License-Identifier: MPL-2.0
 * Copyright (C) 2026 Charles Vestal (the fm1-base template this began as) and monster (the dog) */
/* WOOFER: a bass synth that is a dog. One voice (dog_voice.c), a walk of up to 64 steps that plays it, eight
 * walks kept in the flash, and a screen for each control, every one a thing from a dog's world. docs/MANUAL.md says
 * what each really does. Part of the unity build (device/unity.c, host/plat_host.c), after the platform: gfx.c and
 * announce.c are in scope. */
#include "fastmath.h"
#include "dog_voice.h"

#define FS 44100.0f
#define NWALK 8u
#define NSTEP 64u
#define F_ON 1u                          /* the step has a note (else the dog sits: a rest) */
#define F_HOWL 2u                        /* it howls into the next step: held, and the next note is glided to */
#define F_BARK 4u                        /* it is barked: an accent */
#define BARK_VEL 112u                    /* a key or a MIDI note at least this hard is a bark */
#define NOTE_LO 12
#define NOTE_HI 96

#define SET_MAGIC 0x444F4731u            /* "DOG1" */
#define WALK_MAGIC 0x57414C31u           /* "WAL1" */
typedef struct {
    uint32_t magic;
    dv_params_t v;                       /* the voice (12 bytes) */
    uint8_t pace;                        /* steps of a quarter beat: beats a minute, 40..240 */
    int8_t octave;                       /* the keys: -3 .. +1 (0: the left key is F3) */
    uint8_t skip;                        /* 0..16: every second step late (a skipping walk) */
    uint8_t walk;                        /* the walk chosen, 0..7 */
} settings_t;
typedef struct {
    uint8_t len, rsv[3];
    uint8_t note[NSTEP], flag[NSTEP];
} walk_t;
typedef struct {
    uint32_t magic;
    walk_t w[NWALK];
} walks_t;
static settings_t set;
static walks_t walks;
static uint8_t set_dirty, walks_dirty;   /* changed since the last save: SAVE is lit */

enum { PG_WALK, PG_LEAD, PG_TREATS, PG_TAIL, PG_FETCH, PG_CHEW, PG_MOOD, PG_KENNEL, NPAGE };
static const char *const PAGE_NAME[NPAGE] = {"WALK", "LEAD", "TREATS", "TAIL", "FETCH", "CHEW", "MOOD", "KENNEL"};
static const char *const BREED_NAME[NBREED] = {"TERRIER", "COLLIE", "HOUND", "MASTIFF"};

/* ---------------------------------------------------------------- the walk --- */
/* the sequencer: all of it runs in the audio interrupt; the main loop asks through cmd and reads step and run */
static struct {
    volatile uint8_t run, cmd, step, ext, first;
    volatile int8_t walk_next;           /* a walk chosen while running: taken at the end of the round (-1 none) */
    volatile int8_t skip_once;           /* a step just taught by hand: not played again as the walk reaches it */
    volatile float pos, len;             /* samples into this step, and its length */
    float gate;                          /* samples the note is still held; -1: into the next step; 0: none */
    int16_t note;                        /* the note the walk holds, -1 none */
    uint8_t howl_prev;
    uint32_t ticks, ext_idle;            /* the clock followed: ticks since its start, samples since the last one */
    uint8_t ext_timed;                   /* ext_idle is a whole tick's length */
    float ext_step;                      /* its step, in samples (0: not known yet) */
    volatile uint32_t fired;             /* steps played since boot (the screen redraws on a change) */
} sq;
static volatile int16_t man_note = -1;   /* the note the keys or MIDI in hold */
static uint8_t held[8], nheld;
static volatile uint32_t kq[16], kq_w, kq_r;   /* the keys' notes, main loop -> audio interrupt */
static float gain_now;
static volatile uint32_t midi_notes_out, n_barks, n_howls;   /* counted for the simulator's checks */

static void midi3(uint32_t st, uint32_t d1, uint32_t d2)
{
    plat_midi_send((st >> 4) | st << 8 | d1 << 16 | d2 << 24, TO_USB | TO_BLE);
    if ((st & 0xF0u) == 0x90u)
        midi_notes_out++;
}

static float step_len(uint32_t i)        /* every second step later by the skip, the pair still two steps long */
{
    float base = FS * 15.0f / (float)set.pace, s = (float)set.skip / 16.0f * 0.33f;
    if (sq.ext && sq.ext_step > 0.0f)
        return sq.ext_step;
    return base * (i & 1u ? 1.0f - s : 1.0f + s);
}

static void seq_off(void)                /* the walk's note let go */
{
    if (sq.note >= 0) {
        if (man_note < 0)
            dv_note_off();
        midi3(0x80u, (uint32_t)sq.note, 0);
        sq.note = -1;
    }
    sq.gate = 0.0f;
    sq.howl_prev = 0;
}

static void seq_fire(void)               /* the next step */
{
    walk_t *w = &walks.w[set.walk];
    uint32_t i = (uint32_t)sq.step + 1u, fl;
    if (sq.first || i >= w->len) {
        i = 0;
        if (!sq.first && sq.walk_next >= 0) {
            set.walk = (uint8_t)sq.walk_next;
            w = &walks.w[set.walk];
        }
        sq.walk_next = -1;
        sq.first = 0;
    }
    sq.step = (uint8_t)i;
    sq.len = step_len(i);
    sq.fired++;
    dv_pant((int)(i & 1u));
    fl = w->flag[i];
    if (sq.skip_once == (int8_t)i) {     /* taught by hand a moment ago, and heard then */
        sq.skip_once = -1;
        return;
    }
    if (fl & F_ON) {
        int note = w->note[i], bark = (fl & F_BARK) != 0;
        n_barks += (uint32_t)bark;
        if (sq.note >= 0 && sq.howl_prev) {              /* howled into: the old note ends after the new begins */
            n_howls++;
            dv_note_on(note, bark, 1);
            if (note != sq.note) {
                midi3(0x90u, (uint32_t)note, bark ? 127u : 100u);
                midi3(0x80u, (uint32_t)sq.note, 0);
            }
        } else {
            if (sq.note >= 0)
                midi3(0x80u, (uint32_t)sq.note, 0);
            dv_note_on(note, bark, 0);
            midi3(0x90u, (uint32_t)note, bark ? 127u : 100u);
        }
        sq.note = (int16_t)note;
        sq.howl_prev = (uint8_t)(fl & F_HOWL);
        sq.gate = sq.howl_prev ? -1.0f : dv_fetch_gate(set.v.fetch) * sq.len;
    } else {
        seq_off();
    }
}

static void seq_start(int from_top)
{
    if (from_top) {
        seq_off();
        sq.first = 1;
        sq.pos = sq.len = 0.0f;
        sq.ticks = 0;
    }
    sq.skip_once = -1;
    sq.run = 1;
    dv_running(1);
}

static void seq_stop(void)
{
    sq.run = 0;
    sq.walk_next = -1;                   /* a walk chosen for the round's end is forgotten with the round */
    seq_off();
    dv_running(0);
}

/* the keys and MIDI in: one voice, the last note wins; a note pressed over a held one is howled to */
static void man_on(uint32_t note, uint32_t vel)
{
    uint32_t i, j;
    for (i = j = 0; i < nheld; i++)
        if (held[i] != note)
            held[j++] = held[i];
    nheld = (uint8_t)j;
    if (nheld == 8u) {
        for (i = 1; i < 8u; i++)
            held[i - 1u] = held[i];
        nheld = 7;
    }
    held[nheld++] = (uint8_t)note;
    dv_note_on((int)note, vel >= BARK_VEL, nheld > 1u);
    n_barks += vel >= BARK_VEL;
    n_howls += nheld > 1u;
    man_note = (int16_t)note;
}

static void man_off(uint32_t note)
{
    uint32_t i, j, top = nheld && held[nheld - 1u] == note;
    for (i = j = 0; i < nheld; i++)
        if (held[i] != note)
            held[j++] = held[i];
    if (j == nheld)
        return;
    nheld = (uint8_t)j;
    if (!nheld) {
        man_note = -1;
        if (sq.note < 0)
            dv_note_off();
    } else if (top) {
        dv_note_on(held[nheld - 1u], 0, 1);
        n_howls++;
        man_note = held[nheld - 1u];
    }
}

static void clock_tick(void)             /* a MIDI clock: six to a step */
{
    /* its pace, from the samples rendered between ticks: each reading is a block out at most, their mean is right */
    if (sq.ext && sq.ext_timed) {
        float one = (float)sq.ext_idle * 6.0f;
        if (one > 600.0f && one < 40000.0f)
            sq.ext_step = sq.ext_step > 0.0f ? sq.ext_step + (one - sq.ext_step) * 0.08f : one;
    }
    if (!sq.ext) {
        sq.ext = 1;
        sq.ticks = 0;
        sq.ext_step = 0.0f;
    }
    sq.ext_timed = 1;
    sq.ext_idle = 0;
    if (sq.run) {
        if (sq.ticks % 6u == 0u) {
            seq_fire();
            sq.pos = 0.0f;
        }
        sq.ticks++;
    }
}

static volatile uint32_t midi_seen;
static void midi_in(void)                /* audio interrupt: the packets that came in */
{
    uint32_t pkt;
    int port;
    while (plat_midi_in(&pkt, &port)) {
        uint32_t st = (pkt >> 8) & 0xFFu, d1 = (pkt >> 16) & 0x7Fu, d2 = (pkt >> 24) & 0x7Fu;
        if (st == 0xF8u)
            clock_tick();
        else if (st == 0xFAu) {              /* Start: the first step waits for the clock that follows */
            seq_start(1);
            sq.ext = 1;
            sq.ext_idle = 0;
            sq.ext_timed = 0;
            sq.ext_step = 0.0f;
        }
        else if (st == 0xFBu)
            seq_start(0);
        else if (st == 0xFCu)
            seq_stop();
        else if ((st & 0xF0u) == 0x90u && d2)
            man_on(d1, d2);
        else if ((st & 0xF0u) == 0x80u || (st & 0xF0u) == 0x90u)
            man_off(d1);
        else if ((st & 0xF0u) == 0xE0u)
            dv_bend(((float)(int32_t)(d1 | d2 << 7) - 8192.0f) * (2.0f / 8192.0f));   /* two semitones each way */
        else if ((st & 0xF0u) == 0xB0u && d1 >= 120u) {  /* all sound off, all notes off */
            nheld = 0;
            man_note = -1;
            if (sq.note < 0)
                dv_note_off();
        }
        if (st < 0xF8u)
            midi_seen++;
    }
}

void app_render(int32_t *lr, uint32_t n, uint32_t master_q12)
{
    static float buf[APP_BLOCK];
    float gain = (float)master_q12 / 4096.0f * 8300000.0f;
    uint32_t i, done = 0, c = sq.cmd;
    if (n > APP_BLOCK)
        n = APP_BLOCK;
    if (c) {
        sq.cmd = 0;
        if (c == 1u)
            seq_start(1);
        else
            seq_stop();
    }
    midi_in();
    while (kq_r != kq_w) {               /* the keys the main loop saw */
        uint32_t ev = kq[kq_r & 15u];
        kq_r++;
        if (ev >> 16)
            man_on(ev & 0x7Fu, ev >> 8 & 0x7Fu);
        else
            man_off(ev & 0x7Fu);
    }
    if (sq.ext && (sq.ext_idle += n) > 22050u) {         /* the clock stopped half a second ago: our own pace again */
        sq.ext = 0;
        if (!sq.first)
            sq.len = step_len(sq.step);
    }
    while (done < n) {
        uint32_t m = n - done;
        if (sq.run) {
            if (!sq.ext) {
                if (sq.pos >= sq.len) {
                    sq.pos -= sq.len;
                    seq_fire();
                }
                i = (uint32_t)(sq.len - sq.pos) + 1u;
                if (i < m)
                    m = i;
            }
            if (sq.gate > 0.0f) {
                i = (uint32_t)sq.gate + 1u;
                if (i < m)
                    m = i;
            }
        }
        dv_render(buf + done, m);
        done += m;
        if (sq.run) {
            sq.pos += (float)m;
            if (sq.gate > 0.0f && (sq.gate -= (float)m) <= 0.0f)
                seq_off();
        }
    }
    for (i = 0; i < n; i++) {
        int32_t s;
        gain_now += (gain - gain_now) * 0.004f;          /* ~5 ms: turning MASTER does not click */
        s = (int32_t)(buf[i] * gain_now);
        lr[2 * i] = s;
        lr[2 * i + 1] = s;
    }
}

void app_panic(void)
{
    sq.run = 0;
    sq.note = -1;
    nheld = 0;
    man_note = -1;
    dv_panic();
}

/* --------------------------------------------------------------- settings --- */
static void put(walk_t *w, const uint8_t *notes, const uint8_t *flags, uint32_t n)
{
    uint32_t i;
    w->len = 16;
    for (i = 0; i < n; i++) {
        w->note[i] = notes[i];
        w->flag[i] = flags[i];
    }
}

static void walks_defaults(void)
{
    /* walk 1 and 2: two lines to start from; the rest are empty paths */
    static const uint8_t N1[16] = {33, 33, 0, 45, 33, 36, 0, 33, 31, 0, 33, 40, 43, 33, 38, 40};
    static const uint8_t F1[16] = {5, 1, 0, 1, 3, 1, 0, 1, 5, 0, 1, 3, 1, 1, 3, 5};
    static const uint8_t N2[16] = {28, 0, 40, 28, 0, 31, 33, 35, 28, 0, 40, 28, 38, 0, 35, 31};
    static const uint8_t F2[16] = {5, 0, 1, 1, 0, 1, 3, 1, 1, 0, 5, 1, 3, 0, 1, 1};
    uint32_t i, k;
    walks.magic = WALK_MAGIC;
    for (k = 0; k < NWALK; k++) {
        walks.w[k].len = 16;
        for (i = 0; i < NSTEP; i++) {
            walks.w[k].note[i] = 33;
            walks.w[k].flag[i] = 0;
        }
    }
    put(&walks.w[0], N1, F1, 16);
    put(&walks.w[1], N2, F2, 16);
}

static void settings_defaults(void)
{
    static const dv_params_t V = {BREED_HOUND, 5, 5, 4, 0, 7, 10, 12, 9, 0, 0, 0};
    set.magic = SET_MAGIC;
    set.v = V;
    set.pace = 124;
    set.octave = -2;
    set.skip = 0;
    set.walk = 0;
}

static int settings_ok(void)
{
    const dv_params_t *v = &set.v;
    return set.magic == SET_MAGIC && v->breed < NBREED && v->lead <= DV_MAX && v->treats <= DV_TREATS_MAX &&
           v->wag_speed <= DV_MAX && v->wag_width <= DV_MAX && v->fetch <= DV_MAX && v->food <= DV_MAX &&
           v->jaw <= DV_JAW_MAX && v->bite <= DV_MAX && v->growl <= DV_MAX && v->whine <= DV_MAX && v->pant <= DV_MAX &&
           set.pace >= 40u && set.pace <= 240u && set.octave >= -3 && set.octave <= 1 && set.skip <= 16u &&
           set.walk < NWALK;
}

static int walks_ok(void)
{
    uint32_t i, k;
    if (walks.magic != WALK_MAGIC)
        return 0;
    for (k = 0; k < NWALK; k++) {
        if (walks.w[k].len < 1u || walks.w[k].len > NSTEP)
            return 0;
        for (i = 0; i < NSTEP; i++)
            if (walks.w[k].note[i] > 127u || walks.w[k].flag[i] > 7u)
                return 0;
    }
    return 1;
}

void app_init(void)
{
    dv_init();
    if (plat_store_load(OBJ_SETTINGS, &set, sizeof set) != (int)sizeof set || !settings_ok())
        settings_defaults();
    if (plat_store_load(OBJ_WALKS, &walks, sizeof walks) != (int)sizeof walks || !walks_ok())
        walks_defaults();
    dv_set(&set.v);
    sq.note = -1;
    sq.walk_next = -1;
    sq.skip_once = -1;
}

/* --------------------------------------------------------------------- UI --- */
static struct {
    char msg[2][24];                     /* a short message over the header */
    uint32_t msg_until;
    uint32_t keys, btn;                  /* held at the last input */
    uint8_t key_note[NKEYS];             /* the note each held key started (the octave may change under it) */
    uint8_t page, cur, armed;            /* the screen, the step the hand is on, TEACH on */
    uint8_t last_note;                   /* the note entered last: what a new step starts from */
    int8_t rec_step;                     /* the step taught last while running (a howl joins from it) */
    uint32_t sel_t, arp_t, cur_t;        /* SEL / ARP went down (0: not held, or done); the hand last moved */
    uint8_t sel_used, arp_used;
    uint8_t redraw;                      /* bit 0 the header, 1 the scene, 2 the foot */
    uint32_t scene_t, fired;
} ui;

static void text_cat(char *d, const char *s)
{
    while (*d)
        d++;
    while (*s)
        *d++ = *s++;
    *d = 0;
}

static void int_text(int32_t v, char *b)     /* signed, no padding */
{
    char t[12];
    int n = 0;
    uint32_t u = (uint32_t)(v < 0 ? -v : v);
    do
        t[n++] = (char)('0' + u % 10u);
    while ((u /= 10u) && n < 11);
    if (v < 0)
        *b++ = '-';
    while (n)
        *b++ = t[--n];
    *b = 0;
}

static void cat_int(char *d, int32_t v)
{
    char t[12];
    int_text(v, t);
    text_cat(d, t);
}

static void note_name(int32_t note, char *b)
{
    static const char *const N[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
    b[0] = 0;
    text_cat(b, N[note % 12]);
    cat_int(b, note / 12 - 1);
}

void app_say(const char *a, const char *b)
{
    uint32_t i;
    char t[48];
    for (i = 0; i < 23u && a && a[i]; i++)
        ui.msg[0][i] = a[i];
    ui.msg[0][i] = 0;
    for (i = 0; i < 23u && b && b[i]; i++)
        ui.msg[1][i] = b[i];
    ui.msg[1][i] = 0;
    ui.msg_until = plat_ms() + 1300u;
    ui.redraw |= 1u;
    if (ann_on()) {                          /* and to a screen reader (announce.c, fm1-reader) */
        t[0] = 0;
        text_cat(t, ui.msg[0]);
        if (ui.msg[1][0]) {
            text_cat(t, " ");
            text_cat(t, ui.msg[1]);
        }
        ann_say(t, 0, ANN_NOW);
    }
}

static void say_num(const char *a, int32_t v)
{
    char t[12];
    int_text(v, t);
    app_say(a, t);
}

/* a knob on a screen: its name, the byte it sets, how far it goes */
typedef struct {
    const char *name;
    uint8_t *v;
    uint8_t max;
} knob_t;
static const knob_t KNOB[NPAGE][4] = {
    [PG_LEAD] = {{"LEAD", &set.v.lead, DV_MAX}},
    [PG_TREATS] = {{"TREATS", &set.v.treats, DV_TREATS_MAX}},
    [PG_TAIL] = {{"WAG SPEED", &set.v.wag_speed, DV_MAX}, {"WAG WIDTH", &set.v.wag_width, DV_MAX}},
    [PG_FETCH] = {{"THROW", &set.v.fetch, DV_MAX}},
    [PG_CHEW] = {{"FOOD", &set.v.food, DV_MAX}, {"JAW", &set.v.jaw, DV_JAW_MAX}, {"BITE", &set.v.bite, DV_MAX}},
    [PG_MOOD] = {{"GROWL", &set.v.growl, DV_MAX}, {"WHINE", &set.v.whine, DV_MAX}, {"PANT", &set.v.pant, DV_MAX}},
    [PG_KENNEL] = {{"BREED", &set.v.breed, NBREED - 1u}},
};
static const char *const WALK_KNOB[4] = {"PACE", "NOTE", "STEPS", "SKIP"};

static void knob_text(uint32_t page, uint32_t k, char *t)    /* what a knob's value reads as */
{
    walk_t *w = &walks.w[set.walk];
    t[0] = 0;
    if (page == PG_WALK) {
        if (k == 0u)
            int_text(sq.ext && sq.ext_step > 0.0f ? (int32_t)(FS * 15.0f / sq.ext_step + 0.5f) : set.pace, t);
        else if (k == 1u) {
            if (w->flag[ui.cur] & F_ON)
                note_name(w->note[ui.cur], t);
            else
                text_cat(t, "SIT");
        } else if (k == 2u)
            int_text(w->len, t);
        else
            int_text(set.skip, t);
    } else if (KNOB[page][k].v) {
        uint32_t v = *KNOB[page][k].v;
        if (page == PG_KENNEL)
            text_cat(t, BREED_NAME[v % NBREED]);
        else if (page == PG_CHEW && k == 0u && (v == 0u || v == DV_MAX))
            text_cat(t, v ? "BONE" : "BOWL");
        else
            int_text((int32_t)v, t);
    }
}

/* a screen reader that has just started listening (or asks) hears the whole screen */
static void speak(void)
{
    char t[120], v[12];
    uint32_t k;
    if (ann_on() && ann_where()) {
        t[0] = 0;
        text_cat(t, APP_NAME ". ");
        text_cat(t, PAGE_NAME[ui.page]);
        if (ui.page == PG_WALK) {
            text_cat(t, " ");
            cat_int(t, set.walk + 1);
            text_cat(t, ". STEP ");
            cat_int(t, ui.cur + 1);
        }
        for (k = 0; k < 4u; k++) {
            const char *name = ui.page == PG_WALK ? WALK_KNOB[k] : KNOB[ui.page][k].name;
            if (!name)
                continue;
            knob_text(ui.page, k, v);
            text_cat(t, ". ");
            text_cat(t, name);
            text_cat(t, " ");
            text_cat(t, v);
        }
        ann_say(t, 0, ANN_NOW);
    }
    ann_tick(plat_ms());
}

static void octave_step(int32_t d)
{
    int32_t o = clamp(set.octave + d, -3, 1);
    char t[4];
    if (o == set.octave)
        return;
    set.octave = (int8_t)o;
    set_dirty = 1;
    t[0] = o < 0 ? '-' : '+';
    t[1] = (char)('0' + (o < 0 ? -o : o));
    t[2] = 0;
    app_say("OCTAVE", t);
}

static void go_page(uint32_t p)
{
    if (p == ui.page)
        return;
    ui.page = (uint8_t)p;
    ui.redraw = 7u;
    app_say(PAGE_NAME[p], "");
    ui.msg_until = 0;                        /* (said, not shown: the header already has the name) */
}

static void step_flag(uint32_t bit, const char *name)   /* SEL / ARP tapped: the hand's step howls or barks, or not */
{
    walk_t *w = &walks.w[set.walk];
    w->flag[ui.cur] ^= (uint8_t)bit;
    walks_dirty = 1;
    app_say(name, w->flag[ui.cur] & bit ? "ON" : "OFF");
    ui.redraw |= 6u;
}

static void hand_to(int32_t step)
{
    walk_t *w = &walks.w[set.walk];
    int32_t n = w->len;
    ui.cur = (uint8_t)(((step % n) + n) % n);
    ui.cur_t = plat_ms();
    ui.redraw |= 6u;
}

/* a key, while TEACH is on: stopped, the note goes on the hand's step and the hand moves on; running, it goes on
 * the step nearest to now */
static void teach(uint32_t note, uint32_t vel, uint32_t btn, int legato)
{
    walk_t *w = &walks.w[set.walk];
    uint32_t fl = F_ON, i;
    if (btn >> B_ARP & 1u)
        fl |= F_BARK;
    if (!sq.run) {
        if (btn >> B_SEL & 1u)
            fl |= F_HOWL;
        w->note[ui.cur] = (uint8_t)note;
        w->flag[ui.cur] = (uint8_t)fl;
        hand_to(ui.cur + 1);
    } else {
        i = sq.step;
        if (sq.len > 0.0f && sq.pos > 0.5f * sq.len) {   /* nearer the next one: that step, and not heard twice */
            i = (i + 1u) % w->len;
            sq.skip_once = (int8_t)i;
        }
        if (vel >= BARK_VEL)
            fl |= F_BARK;
        if ((legato || (btn >> B_SEL & 1u)) && ui.rec_step >= 0 && (uint32_t)ui.rec_step != i)
            w->flag[ui.rec_step] |= F_HOWL;
        w->note[i] = (uint8_t)note;
        w->flag[i] = (uint8_t)fl;
        ui.rec_step = (int8_t)i;
    }
    ui.last_note = (uint8_t)note;
    walks_dirty = 1;
    ui.redraw |= 6u;
}

static void turn_knob(uint32_t k, int32_t e)
{
    walk_t *w = &walks.w[set.walk];
    char t[12];
    if (ui.page == PG_WALK) {
        if (k == 0u) {
            set.pace = (uint8_t)clamp(set.pace + e, 40, 240);
            set_dirty = 1;
            say_num("PACE", set.pace);
        } else if (k == 1u) {
            if (w->flag[ui.cur] & F_ON)
                w->note[ui.cur] = (uint8_t)clamp(w->note[ui.cur] + e, NOTE_LO, NOTE_HI);
            else {
                w->note[ui.cur] = ui.last_note;
                w->flag[ui.cur] |= F_ON;
            }
            ui.last_note = w->note[ui.cur];
            walks_dirty = 1;
            note_name(w->note[ui.cur], t);
            app_say("NOTE", t);
        } else if (k == 2u) {
            w->len = (uint8_t)clamp(w->len + e, 1, NSTEP);
            if (ui.cur >= w->len)
                ui.cur = (uint8_t)(w->len - 1u);
            walks_dirty = 1;
            say_num("STEPS", w->len);
        } else {
            set.skip = (uint8_t)clamp(set.skip + e, 0, 16);
            set_dirty = 1;
            say_num("SKIP", set.skip);
        }
    } else if (KNOB[ui.page][k].v) {
        const knob_t *kn = &KNOB[ui.page][k];
        *kn->v = (uint8_t)clamp(*kn->v + e, 0, kn->max);
        set_dirty = 1;
        dv_set(&set.v);
        knob_text(ui.page, k, t);
        app_say(kn->name, t);
    }
    ui.redraw |= 6u;
}

static void key_event(uint32_t note, uint32_t vel, uint32_t on)
{
    kq[kq_w & 15u] = note | vel << 8 | on << 16;
    kq_w++;
}

static void input(void)
{
    static const uint8_t PAGE_OF[NB] = {[B_FX] = PG_MOOD + 1, [B_ENV] = PG_FETCH + 1, [B_LFO] = PG_TAIL + 1,
                                        [B_EDIT] = PG_CHEW + 1, [B_GLO] = PG_KENNEL + 1, [B_HOME] = PG_WALK + 1};
    uint32_t keys, btn = plat_buttons(), k, now = plat_ms(), lit, klit = 0;
    walk_t *w = &walks.w[set.walk];
    int32_t e, n;
    touch_poll();                            /* the sensed keys' presses and velocities */
    keys = touch_keys();
    for (k = 0; k < NKEYS; k++) {            /* key 0 is F3 (MIDI 53) */
        uint32_t bit = 1u << k, v;
        if ((keys & bit) && !(ui.keys & bit)) {
            uint32_t note = (uint32_t)clamp(53 + (int32_t)k + 12 * set.octave, NOTE_LO, NOTE_HI);
            v = touch_vel(k);
            if (!v)
                v = 1;
            ui.key_note[k] = (uint8_t)note;
            key_event(note, v, 1);
            midi3(0x90u, note, v);
            if (ui.armed)
                teach(note, v, btn, (ui.keys & ~bit) != 0u);
            ui.sel_used = ui.arp_used = 1;
        } else if (!(keys & bit) && (ui.keys & bit)) {
            key_event(ui.key_note[k], 0, 0);
            midi3(0x80u, ui.key_note[k], 0);
        }
    }
    for (k = 0; k < NB; k++) {
        uint32_t bit = 1u << k;
        if (!(btn & bit) || (ui.btn & bit))
            continue;
        if (PAGE_OF[k])
            go_page(PAGE_OF[k] - 1u);
        else if (k == B_OCTDN)
            octave_step(-1);
        else if (k == B_OCTUP)
            octave_step(1);
        else if (k == B_PLAY) {
            sq.cmd = sq.run ? 2u : 1u;
            ui.rec_step = -1;
            app_say(sq.run ? "STAY" : "WALKIES", "");
        } else if (k == B_REC) {
            ui.armed ^= 1u;
            ui.rec_step = -1;
            app_say("TEACH", ui.armed ? "ON" : "OFF");
        } else if (k == B_SEL) {             /* on the walk: a tap marks the step, a hold opens the lead */
            if (ui.page == PG_WALK) {
                ui.sel_t = now ? now : 1u;
                ui.sel_used = 0;
            } else
                go_page(PG_LEAD);
        } else if (k == B_ARP) {
            if (ui.page == PG_WALK) {
                ui.arp_t = now ? now : 1u;
                ui.arp_used = 0;
            } else
                go_page(PG_TREATS);
        } else if (k == B_SEQ) {             /* on the walk: the dog sits on this step (a rest) */
            if (ui.page != PG_WALK)
                go_page(PG_WALK);
            else {
                w->flag[ui.cur] = 0;
                walks_dirty = 1;
                app_say("SIT", "");
                hand_to(ui.cur + 1);
            }
        } else if (k == B_SAVE) {
            int bad = plat_store_save(OBJ_SETTINGS, &set, sizeof set) != 0;
            if (!bad && walks_dirty)
                bad = plat_store_save(OBJ_WALKS, &walks, sizeof walks) != 0;
            if (!bad) {
                set_dirty = walks_dirty = 0;
                app_say("GOOD DOG", "SAVED");
            } else {
                app_say("SAVE", "FAILED");
            }
        }
    }
    if (ui.sel_t) {
        if (!(btn >> B_SEL & 1u)) {
            if (!ui.sel_used)
                step_flag(F_HOWL, "HOWL");
            ui.sel_t = 0;
        } else if (!ui.sel_used && now - ui.sel_t >= 600u) {
            ui.sel_t = 0;
            go_page(PG_LEAD);
        }
    }
    if (ui.arp_t) {
        if (!(btn >> B_ARP & 1u)) {
            if (!ui.arp_used)
                step_flag(F_BARK, "BARK");
            ui.arp_t = 0;
        } else if (!ui.arp_used && now - ui.arp_t >= 600u) {
            ui.arp_t = 0;
            go_page(PG_TREATS);
        }
    }
    for (k = 0; k < NE; k++) {
        if ((e = plat_enc((int)k)) == 0)
            continue;
        if (k == EN_ALGO)
            go_page((uint32_t)((((int32_t)ui.page + e) % (int32_t)NPAGE + (int32_t)NPAGE) % (int32_t)NPAGE));
        else if (k == EN_PRESET) {
            n = clamp((sq.walk_next >= 0 ? sq.walk_next : (int32_t)set.walk) + e, 0, (int32_t)NWALK - 1);
            if (sq.run)
                sq.walk_next = (int8_t)n;
            else {
                set.walk = (uint8_t)n;
                if (ui.cur >= walks.w[n].len)
                    ui.cur = 0;
            }
            ui.rec_step = -1;
            set_dirty = 1;
            say_num("WALK", n + 1);
            ui.redraw = 7u;
        } else if (k == EN_SELECT) {
            if (ui.page == PG_WALK) {
                hand_to((int32_t)ui.cur + e);
                say_num("STEP", ui.cur + 1);
            }
        } else
            turn_knob(k - EN_K1, e);
    }
    if (keys != ui.keys || btn != ui.btn)
        ui.redraw |= 1u;
    ui.keys = keys;
    ui.btn = btn;
    /* the lights: the screen's button, PLAY while walking, REC while teaching, SAVE when there is something to
     * save, SEL / ARP / SEQ for the hand's step; the keys held and the note sounding */
    lit = btn | (set_dirty || walks_dirty ? 1u << B_SAVE : 0u) | (sq.run ? 1u << B_PLAY : 0u) |
          (ui.armed ? 1u << B_REC : 0u);
    for (k = 0; k < NB; k++)
        if (PAGE_OF[k] && PAGE_OF[k] - 1u == ui.page)
            lit |= 1u << k;
    if (ui.page == PG_LEAD)
        lit |= 1u << B_SEL;
    if (ui.page == PG_TREATS)
        lit |= 1u << B_ARP;
    if (ui.page == PG_WALK) {
        w = &walks.w[set.walk];
        lit |= (w->flag[ui.cur] & F_HOWL ? 1u << B_SEL : 0u) | (w->flag[ui.cur] & F_BARK ? 1u << B_ARP : 0u) |
               (w->flag[ui.cur] & F_ON ? 0u : 1u << B_SEQ);
    }
    n = man_note >= 0 ? man_note : sq.note;
    if (n >= 0) {
        n -= 53 + 12 * set.octave;
        if (n >= 0 && n < NKEYS)
            klit = 1u << n;
    }
    plat_glow(1);
    plat_play_red(ui.armed);
    plat_leds(lit, keys | klit);
}

void app_input_only(void) { input(); }

/* ---------------------------------------------------------------- drawing --- */
#define K_SKY RGB(120, 190, 235)
#define K_GRASS RGB(96, 176, 84)
#define K_GRASS_D RGB(60, 130, 60)
#define K_EARTH RGB(140, 96, 58)
#define K_EARTH_D RGB(104, 70, 44)
#define K_WATER RGB(50, 110, 200)
#define K_BONE RGB(250, 244, 226)
#define K_RED RGB(226, 60, 50)
#define K_PINK RGB(244, 130, 150)
#define K_YELLOW RGB(250, 214, 70)
#define K_INK RGB(30, 26, 30)
#define K_WOOD RGB(170, 112, 60)

static void disc(int32_t cx, int32_t cy, int32_t r, uint16_t c)
{
    int32_t dy, w;
    if (r < 1) {
        cv_rect(cx, cy, 1, 1, c);
        return;
    }
    for (dy = -r; dy <= r; dy++) {
        w = (int32_t)(fm_sqrtf((float)(r * r - dy * dy)) + 0.5f);
        cv_rect(cx - w, cy + dy, 2 * w + 1, 1, c);
    }
}

static void oval(int32_t cx, int32_t cy, int32_t rx, int32_t ry, uint16_t c)
{
    int32_t dy, w;
    if (ry < 1)
        ry = 1;
    for (dy = -ry; dy <= ry; dy++) {
        w = (int32_t)((float)rx * fm_sqrtf(1.0f - (float)(dy * dy) / (float)(ry * ry)) + 0.5f);
        cv_rect(cx - w, cy + dy, 2 * w + 1, 1, c);
    }
}

static void limb(float x0, float y0, float x1, float y1, float r0, float r1, uint16_t c)   /* a thick line, tapered */
{
    float dx = x1 - x0, dy = y1 - y0, len = fm_sqrtf(dx * dx + dy * dy), step = (r0 < r1 ? r0 : r1) * 0.5f, t;
    int32_t n, i;
    if (step < 0.5f)
        step = 0.5f;
    n = (int32_t)(len / step) + 1;
    for (i = 0; i <= n; i++) {
        t = (float)i / (float)n;
        disc((int32_t)(x0 + dx * t + 0.5f), (int32_t)(y0 + dy * t + 0.5f), (int32_t)(r0 + (r1 - r0) * t + 0.5f), c);
    }
}

static void tri(int32_t x0, int32_t y0, int32_t x1, int32_t y1, int32_t x2, int32_t y2, uint16_t c)
{
    int32_t y, t, xa, xb;
    if (y0 > y1) { t = y0; y0 = y1; y1 = t; t = x0; x0 = x1; x1 = t; }
    if (y0 > y2) { t = y0; y0 = y2; y2 = t; t = x0; x0 = x2; x2 = t; }
    if (y1 > y2) { t = y1; y1 = y2; y2 = t; t = x1; x1 = x2; x2 = t; }
    for (y = y0; y <= y2; y++) {
        xa = y2 == y0 ? x0 : x0 + (x2 - x0) * (y - y0) / (y2 - y0);
        if (y < y1)
            xb = y1 == y0 ? x1 : x0 + (x1 - x0) * (y - y0) / (y1 - y0);
        else
            xb = y2 == y1 ? x1 : x1 + (x2 - x1) * (y - y1) / (y2 - y1);
        if (xa > xb) { t = xa; xa = xb; xb = t; }
        cv_rect(xa, y, xb - xa + 1, 1, c);
    }
}

static void bone(int32_t x, int32_t y, int32_t len, int32_t r, uint16_t c)   /* a bone lying flat, its middle at x, y */
{
    cv_rect(x - len / 2, y - r / 2, len, r + 1, c);
    disc(x - len / 2, y - r, r, c);
    disc(x - len / 2, y + r, r, c);
    disc(x + len / 2, y - r, r, c);
    disc(x + len / 2, y + r, r, c);
}

/* how a breed looks: its size, its coat, its darker parts, its lighter chest, its ears and tail */
static const struct {
    float size, body, legs, head;
    uint16_t coat, dark, light;
    uint8_t ear;                         /* 0 pricked, 1 half folded, 2 long and hanging, 3 small and folded */
    float tail;
} LOOK[NBREED] = {
    {0.72f, 0.80f, 0.80f, 1.00f, RGB(244, 236, 220), RGB(196, 120, 58), RGB(255, 255, 255), 0, 0.55f},
    {0.90f, 1.00f, 1.00f, 0.95f, RGB(52, 46, 48), RGB(28, 24, 26), RGB(244, 240, 232), 1, 1.20f},
    {1.00f, 1.22f, 0.72f, 1.00f, RGB(190, 118, 56), RGB(104, 58, 30), RGB(246, 236, 214), 2, 1.00f},
    {1.22f, 1.05f, 1.00f, 1.22f, RGB(216, 170, 108), RGB(70, 46, 34), RGB(236, 204, 150), 3, 0.90f},
};

typedef struct {
    float mouth;                         /* 0 shut .. 1 wide */
    float up;                            /* 0 the head level .. 1 thrown back (a howl) */
    float wag;                           /* -1..1 */
    float walk;                          /* the legs' swing, -1..1 */
    uint8_t sit, tongue, teeth, brow;
} pose_t;

/* the dog, facing right, its feet on the ground at gy and its middle at cx. Drawn in a space of its own (about 110
 * wide and 80 tall, y up) and scaled by sc */
static void dog(int32_t cx, int32_t gy, float sc, const pose_t *po)
{
    const uint32_t b = set.v.breed % NBREED;
    const uint16_t coat = LOOK[b].coat, dark = LOOK[b].dark, light = LOOK[b].light;
    float s = sc * LOOK[b].size, bl = LOOK[b].body, ll = LOOK[b].legs, hs = LOOK[b].head;
    float leg = 30.0f * ll, by = leg + 8.0f, a, ca, sa, hx, hy, tx, ty, jx, jy, ja, ex, ey, sw = po->walk * 9.0f;
    float rx = -22.0f * bl, fx = 20.0f * bl, ta;
#define X(u) ((float)cx + (u) * s)
#define Y(v) ((float)gy - (v) * s)
    if (po->sit) {                       /* the back slopes down to the haunches; the tail lies on the ground */
        float hx0 = fx - 26.0f * bl, hy0 = 13.0f;
        ta = 0.25f * po->wag;
        limb(X(hx0 - 6.0f), Y(5.0f), X(hx0 - 6.0f - 26.0f * LOOK[b].tail), Y(5.0f + 26.0f * LOOK[b].tail * ta), 3.5f * s, 1.8f * s, dark);
        limb(X(fx - 3.0f), Y(by - 2.0f), X(fx - 3.0f), Y(2.5f), 4.5f * s, 4.0f * s, dark);
        limb(X(hx0), Y(hy0), X(fx), Y(by + 4.0f), 14.0f * s, 15.0f * s, coat);
        disc((int32_t)X(hx0 + 2.0f), (int32_t)Y(11.0f), (int32_t)(11.5f * s), coat);
        limb(X(hx0 + 2.0f), Y(3.0f), X(hx0 + 16.0f), Y(3.0f), 3.5f * s, 3.5f * s, coat);
        limb(X(fx + 3.0f), Y(by), X(fx + 3.0f), Y(2.5f), 4.5f * s, 4.0f * s, coat);
        disc((int32_t)X(fx + 6.0f), (int32_t)Y(by - 2.0f), (int32_t)(8.0f * s), light);
        hx = fx + 8.0f;
        hy = by + 26.0f;
    } else {
        ta = 2.2f + 0.55f * po->wag;     /* the tail: up and back, swinging */
        limb(X(rx - 10.0f), Y(by + 8.0f), X(rx - 10.0f + 28.0f * LOOK[b].tail * fm_cosf(ta)),
             Y(by + 8.0f + 28.0f * LOOK[b].tail * fm_sinf(ta)), 3.8f * s, 1.8f * s, b == BREED_COLLIE ? light : dark);
        limb(X(rx + 3.0f), Y(by - 4.0f), X(rx + 3.0f + sw), Y(2.5f), 4.6f * s, 3.8f * s, dark);    /* the far legs */
        limb(X(fx - 5.0f), Y(by - 4.0f), X(fx - 5.0f - sw), Y(2.5f), 4.6f * s, 3.8f * s, dark);
        limb(X(rx), Y(by + 2.0f), X(fx), Y(by + 4.0f), 13.0f * s, 15.0f * s, coat);                 /* the body */
        disc((int32_t)X(fx + 4.0f), (int32_t)Y(by - 1.0f), (int32_t)(9.0f * s), light);            /* the chest */
        limb(X(rx - 3.0f), Y(by - 2.0f), X(rx - 3.0f - sw), Y(2.5f), 5.0f * s, 4.0f * s, coat);    /* the near legs */
        limb(X(fx + 3.0f), Y(by - 4.0f), X(fx + 3.0f + sw), Y(2.5f), 5.0f * s, 4.0f * s, coat);
        hx = fx + 20.0f - 8.0f * po->up;
        hy = by + 24.0f + 4.0f * po->up;
    }
    /* the neck and its collar, the head, the muzzle along the way it looks */
    limb(X(fx + 6.0f), Y(by + 8.0f), X(hx), Y(hy), 9.0f * s, 9.0f * s * hs, coat);
    limb(X((fx + 6.0f + hx) * 0.5f - 5.0f), Y((by + 8.0f + hy) * 0.5f + 6.0f), X((fx + 6.0f + hx) * 0.5f + 6.0f),
         Y((by + 8.0f + hy) * 0.5f - 6.0f), 2.2f * s, 2.2f * s, K_RED);
    a = 0.05f + 1.15f * po->up + 0.25f * po->mouth * (1.0f - po->up);
    ca = fm_cosf(a);
    sa = fm_sinf(a);
    ja = a - 0.25f - 0.95f * po->mouth;  /* the lower jaw drops as the mouth opens */
    jx = hx + 6.0f * hs * ca + 5.0f * hs * sa;
    jy = hy + 6.0f * hs * sa - 5.0f * hs * ca;
    tx = hx + 23.0f * hs * ca;
    ty = hy + 23.0f * hs * sa;
    if (po->mouth > 0.12f)               /* the inside of the mouth */
        tri((int32_t)X(jx), (int32_t)Y(jy), (int32_t)X(tx), (int32_t)Y(ty - 3.0f * hs),
            (int32_t)X(jx + 18.0f * hs * fm_cosf(ja)), (int32_t)Y(jy + 18.0f * hs * fm_sinf(ja)), RGB(120, 30, 40));
    limb(X(jx), Y(jy), X(jx + 18.0f * hs * fm_cosf(ja)), Y(jy + 18.0f * hs * fm_sinf(ja)), 4.2f * s * hs, 3.2f * s * hs,
         b == BREED_MASTIFF ? dark : light);
    if (po->tongue) {                    /* the tongue hangs out over the jaw */
        float qx = jx + 13.0f * hs * fm_cosf(ja), qy = jy + 13.0f * hs * fm_sinf(ja);
        limb(X(qx), Y(qy), X(qx + 3.0f), Y(qy - 9.0f * hs), 3.0f * s * hs, 2.6f * s * hs, K_PINK);
    }
    disc((int32_t)X(hx), (int32_t)Y(hy), (int32_t)(13.0f * s * hs), coat);
    limb(X(hx + 4.0f * ca), Y(hy + 4.0f * sa), X(tx), Y(ty), 9.0f * s * hs, 6.5f * s * hs, b == BREED_MASTIFF ? dark : coat);
    if (b == BREED_COLLIE || b == BREED_HOUND)           /* a pale blaze down the muzzle */
        limb(X(hx + 12.0f * ca), Y(hy + 12.0f * sa), X(tx), Y(ty), 4.5f * s * hs, 5.5f * s * hs, light);
    if (po->teeth) {                     /* teeth along the upper jaw, more of them the harder the bite */
        uint32_t i, nt = 1u + po->teeth / 3u;
        for (i = 0; i < nt && i < 6u; i++) {
            float u = 20.0f - 3.4f * (float)i, px = hx + u * hs * ca + 7.0f * hs * sa, py = hy + u * hs * sa - 7.0f * hs * ca;
            float th = (2.5f + 0.28f * (float)po->teeth) * hs;
            tri((int32_t)X(px - 1.6f * hs * ca), (int32_t)Y(py - 1.6f * hs * sa), (int32_t)X(px + 1.6f * hs * ca),
                (int32_t)Y(py + 1.6f * hs * sa), (int32_t)X(px + th * sa), (int32_t)Y(py - th * ca), C_WHITE);
        }
    }
    disc((int32_t)X(tx + 2.0f * ca), (int32_t)Y(ty + 2.0f * sa + 2.0f), (int32_t)(3.6f * s * hs + 0.5f), K_INK);   /* the nose */
    ex = hx + 5.0f * hs * ca - 5.0f * hs * sa;
    ey = hy + 5.0f * hs * sa + 5.0f * hs * ca;
    disc((int32_t)X(ex), (int32_t)Y(ey), (int32_t)(2.4f * s * hs + 0.4f), K_INK);                      /* the eye */
    if (2.4f * s * hs >= 2.0f)
        cv_rect((int32_t)X(ex) + 1, (int32_t)Y(ey) - 1, 1, 1, C_WHITE);
    if (po->brow)                        /* a cross brow */
        limb(X(ex - 5.0f * hs), Y(ey + 6.5f * hs), X(ex + 4.0f * hs), Y(ey + 3.0f * hs), 1.2f * s, 1.2f * s, K_INK);
    /* the ear */
    ex = hx - 6.0f * hs * ca - 9.0f * hs * sa;
    ey = hy - 6.0f * hs * sa + 9.0f * hs * ca;
    if (LOOK[b].ear == 0u)
        tri((int32_t)X(ex - 6.0f * hs), (int32_t)Y(ey - 2.0f), (int32_t)X(ex + 6.0f * hs), (int32_t)Y(ey - 1.0f),
            (int32_t)X(ex - 1.0f), (int32_t)Y(ey + 14.0f * hs), dark);
    else if (LOOK[b].ear == 1u) {
        tri((int32_t)X(ex - 6.0f * hs), (int32_t)Y(ey - 2.0f), (int32_t)X(ex + 6.0f * hs), (int32_t)Y(ey - 1.0f),
            (int32_t)X(ex - 1.0f), (int32_t)Y(ey + 11.0f * hs), dark);
        limb(X(ex - 1.0f), Y(ey + 10.0f * hs), X(ex + 5.0f * hs), Y(ey + 5.0f * hs), 2.4f * s, 1.6f * s, dark);
    } else if (LOOK[b].ear == 2u)
        limb(X(ex + 1.0f), Y(ey - 1.0f), X(ex - 5.0f - 5.0f * po->up), Y(ey - 24.0f * hs), 5.0f * s * hs, 6.5f * s * hs, dark);
    else
        limb(X(ex + 1.0f), Y(ey), X(ex - 4.0f), Y(ey - 11.0f * hs), 5.0f * s * hs, 4.0f * s * hs, dark);
#undef X
#undef Y
}

/* what the voice is doing now, as a pose */
static void pose_now(pose_t *po, uint32_t now)
{
    const dv_meter_t *m = dv_meter();
    po->mouth = m->level > 0.03f ? fm_clampf(0.15f + 0.5f * m->mouth * m->level + 0.6f * m->bark, 0.0f, 1.0f) : 0.0f;
    po->up = fm_clampf(m->howl * 1.6f, 0.0f, 1.0f);
    if (po->up > 0.2f && po->mouth < 0.45f)
        po->mouth = 0.45f;
    po->wag = m->wag * (0.35f + 0.65f * (float)set.v.wag_width / 16.0f);
    po->walk = sq.run ? fm_sin_turns((float)(now % 400u) / 400.0f) : 0.0f;
    po->sit = 0;
    po->tongue = (uint8_t)(set.v.pant > 0u && (m->pant > 0.08f || (!sq.run && m->level < 0.03f)));
    po->teeth = 0;
    po->brow = (uint8_t)(set.v.growl >= 6u);
}

static void backdrop(uint16_t sky, int32_t gy)
{
    cv_begin(240, 144, sky);
    cv_rect(0, gy, 240, 144 - gy, K_GRASS);
    cv_rect(0, gy, 240, 3, K_GRASS_D);
}

static const uint16_t SKY[NWALK] = {RGB(120, 190, 235), RGB(250, 190, 120), RGB(150, 210, 190), RGB(190, 170, 235),
                                    RGB(245, 215, 130), RGB(110, 150, 215), RGB(235, 160, 170), RGB(60, 70, 120)};

static void scene_walk(uint32_t now)
{
    walk_t *w = &walks.w[set.walk];
    int32_t lo = 127, hi = 0, i, top[16], x, s, at, show, page0;
    pose_t po;
    for (i = 0; i < w->len; i++)
        if (w->flag[i] & F_ON) {
            if (w->note[i] < lo)
                lo = w->note[i];
            if (w->note[i] > hi)
                hi = w->note[i];
        }
    if (lo > hi)
        lo = hi = 33;
    if (hi - lo < 12)
        hi = lo + 12;
    at = sq.run ? sq.step : ui.cur;
    show = sq.run && now - ui.cur_t > 2000u ? sq.step : ui.cur;
    page0 = show / 16 * 16;
    cv_begin(240, 144, SKY[set.walk]);
    disc(206, 26, 13, set.walk == 7u ? RGB(240, 240, 220) : K_YELLOW);
    oval(60, 144, 90, 40, K_GRASS_D);
    oval(190, 144, 80, 28, K_GRASS_D);
    cv_rect(0, 136, 240, 8, K_WATER);
    for (i = 0; i < 16; i++) {           /* each step a pillar of earth, as tall as its note is high */
        s = page0 + i;
        x = 18 + i * 13;
        top[i] = 130;
        if (s >= w->len)
            continue;
        if (w->flag[s] & F_ON) {
            top[i] = 122 - (w->note[s] - lo) * 62 / (hi - lo);
            cv_rect(x, top[i], 12, 144 - top[i], s % 4 == 0 ? K_EARTH_D : K_EARTH);
            cv_rect(x, top[i], 12, 4, w->flag[s] & F_BARK ? K_RED : K_GRASS);
            if (w->flag[s] & F_BARK)
                bone(x + 6, top[i] + 11, 6, 1, K_BONE);
        } else {
            cv_rect(x + 3, 131, 7, 3, RGB(170, 170, 176));   /* a rest: a flat stone in the water to sit on */
        }
        if (s == ui.cur) {               /* the hand: a white mark under the step */
            cv_rect(x, 140, 12, 4, C_WHITE);
            tri(x + 1, 139, x + 10, 139, x + 5, 135, C_WHITE);
        }
        if (sq.run && s == sq.step)
            cv_rect(x, top[i], 12, 2, C_WHITE);
    }
    for (i = 0; i < 16; i++) {           /* a howl: a rope from this step up or down to the next */
        s = page0 + i;
        if (s < w->len && (w->flag[s] & F_ON) && (w->flag[s] & F_HOWL)) {
            int32_t x1 = 18 + (i + 1) * 13 + 6, y1 = i < 15 ? top[i + 1] : top[i];
            x = 18 + i * 13 + 6;
            cv_line(x, top[i] - 2, x1, y1 - 2, K_YELLOW);
            cv_line(x, top[i] - 3, x1, y1 - 3, K_YELLOW);
            disc(x, top[i] - 3, 2, K_YELLOW);
        }
    }
    if (at >= page0 && at < page0 + 16) {
        pose_now(&po, now);
        po.sit = (uint8_t)!(w->flag[at] & F_ON);
        if (!sq.run)
            po.walk = 0.0f;
        dog(18 + (at - page0) * 13 + 4, top[at - page0], 0.42f, &po);
    }
    if (w->len > 16u) {                  /* which stretch of a long walk this is */
        for (i = 0; i < (w->len + 15) / 16; i++)
            cv_rect(8 + i * 10, 4, 8, 3, i == page0 / 16 ? C_WHITE : K_GRASS_D);
    }
}

static void scene_lead(uint32_t now)
{
    pose_t po;
    int32_t dx = 78 + set.v.lead * 7, sag = 2 + set.v.lead * 2, i, px = 22, py = 70, hx, hy, x0, y0, x1, y1;
    backdrop(K_SKY, 122);
    pose_now(&po, now);
    cv_rect(18, 66, 9, 58, K_WOOD);
    disc(22, 66, 6, K_WOOD);
    dog(dx, 122, 0.62f, &po);
    hx = dx + (int32_t)(14.0f * LOOK[set.v.breed].size);     /* about where the collar is */
    hy = 122 - (int32_t)(36.0f * LOOK[set.v.breed].size * LOOK[set.v.breed].legs);
    x0 = px;
    y0 = py;
    for (i = 1; i <= 12; i++) {          /* the lead hangs lower the longer it is */
        x1 = px + (hx - px) * i / 12;
        y1 = py + (hy - py) * i / 12 + sag * (36 - (i - 6) * (i - 6)) / 36;
        cv_line(x0, y0, x1, y1, K_RED);
        cv_line(x0, y0 + 1, x1, y1 + 1, K_RED);
        x0 = x1;
        y0 = y1;
    }
}

static void scene_treats(uint32_t now)
{
    pose_t po;
    uint32_t i;
    backdrop(RGB(250, 214, 150), 122);
    pose_now(&po, now);
    po.sit = 1;
    po.up = 0.25f;
    dog(58, 122, 0.95f, &po);
    for (i = 0; i < DV_TREATS_MAX; i++) {
        int32_t x = 138 + (int32_t)(i % 4u) * 28, y = 38 + (int32_t)(i / 4u) * 30;
        if (i < set.v.treats)
            bone(x, y, 12, 3, K_BONE);
        else
            cv_rect(x - 6, y, 13, 1, RGB(200, 160, 100));
    }
}

static void scene_tail(uint32_t now)
{
    pose_t po;
    int32_t i, n = 1 + set.v.wag_speed / 4;
    backdrop(RGB(150, 210, 190), 126);
    pose_now(&po, now);
    po.wag = dv_meter()->wag * (0.2f + 1.4f * (float)set.v.wag_width / 16.0f);
    dog(132, 126, 1.25f, &po);
    for (i = 0; i < n && set.v.wag_width; i++) {   /* the faster the wag, the more lines of movement */
        cv_line(26 + i * 7, 40 - i * 3, 20 + i * 7, 54 - i * 3, C_WHITE);
        cv_line(27 + i * 7, 40 - i * 3, 21 + i * 7, 54 - i * 3, C_WHITE);
    }
}

static void scene_fetch(uint32_t now)
{
    pose_t po;
    int32_t land = 84 + set.v.fetch * 9, i, x, y, peak = 20 + set.v.fetch * 4;
    float t = (float)(now % 1400u) / 1400.0f;
    backdrop(K_SKY, 124);
    pose_now(&po, now);
    dog(34, 124, 0.6f, &po);
    for (i = 0; i <= 16; i++) {          /* where the ball flies: further is a longer note */
        x = 60 + (land - 60) * i / 16;
        y = 112 - peak * 4 * i * (16 - i) / 256;
        cv_rect(x, y, 2, 2, C_WHITE);
    }
    cv_rect(land, 104, 2, 20, K_INK);
    tri(land + 2, 104, land + 2, 112, land + 12, 108, K_RED);
    x = 60 + (int32_t)((float)(land - 60) * t);
    y = 112 - (int32_t)((float)peak * 4.0f * t * (1.0f - t));
    disc(x, y, 5, K_YELLOW);
    cv_line(x - 4, y - 2, x + 4, y + 2, C_WHITE);
}

static void scene_chew(uint32_t now)
{
    pose_t po;
    int32_t x = 157 + set.v.food * 58 / 16;
    backdrop(RGB(245, 215, 130), 128);
    pose_now(&po, now);
    po.mouth = fm_clampf(0.1f + 0.75f * (float)set.v.jaw / 32.0f + 0.3f * dv_meter()->mouth * dv_meter()->level, 0.0f, 1.0f);
    po.teeth = (uint8_t)(1u + set.v.bite);
    dog(-14, 196, 1.9f, &po);
    /* the bowl and the bone, and a mark between them for where the food is set */
    tri(142, 106, 172, 106, 166, 120, K_RED);
    tri(142, 106, 148, 120, 166, 120, K_RED);
    oval(157, 106, 15, 4, RGB(120, 70, 40));
    bone(214, 112, 20, 4, K_BONE);
    cv_rect(157, 132, 58, 2, K_INK);
    tri(x - 5, 142, x + 5, 142, x, 134, C_WHITE);
}

static void scene_mood(uint32_t now)
{
    pose_t po;
    int32_t i, y, a;
    backdrop(RGB(190, 170, 235), 128);
    pose_now(&po, now);
    po.tongue = (uint8_t)(set.v.pant > 0u);
    if (set.v.growl >= 4u && po.mouth < 0.25f)
        po.mouth = 0.25f;
    po.teeth = (uint8_t)set.v.growl;
    dog(18, 170, 1.45f, &po);
    /* a growl: a jagged line; a whine: a thin wave; a pant: puffs of breath. Bigger for more */
    a = set.v.growl;
    for (i = 0; i < 8; i++)
        cv_line(150 + i * 10, 26 + (i & 1 ? a : -a) * 12 / 16, 160 + i * 10, 26 + (i & 1 ? -a : a) * 12 / 16, K_INK);
    for (i = 0; i < 8; i++)
        cv_line(150 + i * 10, 27 + (i & 1 ? a : -a) * 12 / 16, 160 + i * 10, 27 + (i & 1 ? -a : a) * 12 / 16, K_INK);
    a = set.v.whine;
    for (i = 0; i < 80; i++) {
        y = 68 + (int32_t)((float)a * 0.7f * fm_sin_turns((float)i / 13.0f + (float)(now % 1000u) / 1000.0f));
        cv_rect(150 + i, y, 1, 1, C_WHITE);
    }
    a = set.v.pant;
    for (i = 0; i < 4; i++)
        if (a > i * 4)
            disc(160 + i * 22, 108, 3 + (a - i * 4 > 4 ? 4 : a - i * 4) + ((now / 180u + (uint32_t)i) & 1u), C_WHITE);
        else
            disc(160 + i * 22, 108, 1, C_WHITE);
}

static void scene_kennel(uint32_t now)
{
    pose_t po;
    uint32_t k, i, any;
    const char *name = BREED_NAME[set.v.breed % NBREED];
    backdrop(K_SKY, 112);
    pose_now(&po, now);
    cv_rect(14, 58, 84, 56, K_WOOD);
    tri(6, 58, 106, 58, 56, 18, K_RED);
    oval(56, 92, 20, 22, K_INK);
    cv_rect(36, 92, 41, 22, K_INK);
    cv_rect(22, 60, 68, 15, K_BONE);
    cv_text(56 - text_w(&FONT_T, name) / 2, 61, &FONT_T, name, K_INK);
    dog(160, 112, 0.72f, &po);
    for (k = 0; k < NWALK; k++) {        /* the eight walks as paw prints: white the one chosen, pale one with notes */
        int32_t x = 20 + (int32_t)k * 28, y = 131;
        uint16_t c;
        for (i = any = 0; i < walks.w[k].len; i++)
            any |= walks.w[k].flag[i] & F_ON;
        c = k == set.walk ? C_WHITE : any ? RGB(190, 230, 170) : K_GRASS_D;
        disc(x, y + 2, 5, c);
        disc(x - 6, y - 4, 2, c);
        disc(x - 2, y - 7, 2, c);
        disc(x + 3, y - 7, 2, c);
        disc(x + 7, y - 4, 2, c);
    }
}

static void draw_head(uint32_t now)
{
    char t[24];
    int32_t x;
    cv_begin(240, 28, C_BLACK);
    if (now < ui.msg_until) {
        x = cv_text(8, 6, &FONT_B, ui.msg[0], C_WHITE);
        cv_text(x + 8, 6, &FONT_B, ui.msg[1], C_HI);
    } else {
        x = cv_text(8, 6, &FONT_B, PAGE_NAME[ui.page], C_WHITE);
        if (ui.page == PG_WALK) {
            int_text(set.walk + 1, t);
            x = cv_text(x + 6, 6, &FONT_B, t, C_HI);
            if (sq.walk_next >= 0) {
                t[0] = '>';
                int_text(sq.walk_next + 1, t + 1);
                x = cv_text(x + 4, 8, &FONT_XS, t, C_GRAY);
            }
        }
        if (ui.armed)
            cv_text(x + 10, 8, &FONT_XS, "TEACH", K_RED);
        knob_text(PG_WALK, 0, t);
        x = 232 - text_w(&FONT_B, t);
        cv_text(x, 6, &FONT_B, t, sq.ext ? C_WHITE : C_HI);
        cv_text(x - 6 - text_w(&FONT_XS, "PACE"), 8, &FONT_XS, "PACE", C_GRAY);
        x -= 20 + text_w(&FONT_XS, "PACE");
        if (sq.run)                      /* walking: a paw print that steps with the beat */
            disc(x + 6, 14, (sq.step & 3u) == 0u ? 5 : 3, C_HI);
        else
            cv_rect(x + 2, 10, 8, 8, C_DIM);
    }
    cv_blit(0, 0);
}

static void draw_foot(void)
{
    static const char *const HINT[NPAGE] = {"", "HOW LONG A HOWL TAKES", "HOW LOUD A BARK IS", "THE WOBBLE IN THE VOICE",
                                            "HOW LONG A NOTE RINGS", "SOFT OR HARD, SHUT OR WIDE", "HOW THE DOG FEELS",
                                            "WHO IS SINGING"};
    walk_t *w = &walks.w[set.walk];
    char t[40];
    uint32_t k;
    cv_begin(240, 68, C_BLACK);
    if (ui.page == PG_WALK) {
        int32_t x;
        t[0] = 0;
        text_cat(t, "STEP ");
        cat_int(t, ui.cur + 1);
        x = cv_text(8, 4, &FONT_XS, t, C_WHITE);
        if (w->flag[ui.cur] & F_ON) {
            note_name(w->note[ui.cur], t);
            x = cv_text(x + 10, 4, &FONT_XS, t, C_HI);
            if (w->flag[ui.cur] & F_HOWL)
                x = cv_text(x + 10, 4, &FONT_XS, "HOWL", K_YELLOW);
            if (w->flag[ui.cur] & F_BARK)
                cv_text(x + 10, 4, &FONT_XS, "BARK", K_RED);
        } else {
            cv_text(x + 10, 4, &FONT_XS, "SIT", C_GRAY);
        }
    } else {
        cv_text(8, 4, &FONT_XS, HINT[ui.page], C_GRAY);
    }
    cv_rect(0, 23, 240, 1, C_LINE);
    for (k = 0; k < 4u; k++) {
        const char *name = ui.page == PG_WALK ? WALK_KNOB[k] : KNOB[ui.page][k].name;
        int32_t x = 6 + (int32_t)k * 59;
        if (!name)
            continue;
        cv_text(x, 28, &FONT_T, name, C_GRAY);
        knob_text(ui.page, k, t);
        cv_text(x, 43, text_w(&FONT_B, t) > 56 ? &FONT_XS : &FONT_B, t, C_HI);
    }
    cv_blit(0, 172);
}

static void draw_scene(uint32_t now)
{
    switch (ui.page) {
    case PG_WALK: scene_walk(now); break;
    case PG_LEAD: scene_lead(now); break;
    case PG_TREATS: scene_treats(now); break;
    case PG_TAIL: scene_tail(now); break;
    case PG_FETCH: scene_fetch(now); break;
    case PG_CHEW: scene_chew(now); break;
    case PG_MOOD: scene_mood(now); break;
    default: scene_kennel(now); break;
    }
    cv_blit(0, 28);
}

void app_ui_init(void)
{
    touch_on(1);                             /* velocity: the keys' readings on */
    lcd_fill(0, 0, 240, 240, C_BLACK);
    ui.redraw = 7u;
    ui.last_note = 33;
    ui.rec_step = -1;
}

void app_frame(void)
{
    static uint32_t last_ext;
    uint32_t now = plat_ms();
    input();
    speak();
    if (ui.msg_until && now >= ui.msg_until) {
        ui.msg_until = 0;
        ui.redraw |= 1u;
    }
    if (sq.fired != ui.fired || sq.ext != last_ext) {    /* the walk moved on */
        ui.fired = sq.fired;
        last_ext = sq.ext;
        if (ui.cur >= walks.w[set.walk].len)             /* (a shorter walk was taken at the round's end) */
            ui.cur = 0;
        ui.redraw |= 3u;
    }
    if (now - ui.scene_t >= 50u)             /* the dog moves: the scene twenty times a second */
        ui.redraw |= 2u;
    if (ui.redraw & 1u)
        draw_head(now);
    if (ui.redraw & 2u) {
        ui.scene_t = now;
        draw_scene(now);
    }
    if (ui.redraw & 4u)
        draw_foot();
    ui.redraw = 0;
}

#ifdef PLAT_HOST
void app_host_reboot(void)               /* a restart forgets what RAM held */
{
    memset(&ui, 0, sizeof ui);
    memset(&sq, 0, sizeof sq);
    nheld = 0;
    man_note = -1;
    kq_r = kq_w = 0;
    set_dirty = walks_dirty = 0;
    n_barks = n_howls = midi_notes_out = 0;
    dv_panic();
}

/* expect WHAT N. page, cur (the hand's step, from 0), playing, pos (the step sounding), len, walk, pace, octave,
 * skip, armed, ext, dirty, voice (the note sounding, -1 none), notes_out, note_N / howl_N / bark_N (step N of the
 * walk chosen; note_N is -1 for a rest), and the voice's settings by name */
int app_expect(const char *what, int *got)
{
    walk_t *w = &walks.w[set.walk];
    static const char *const VN[12] = {"breed", "lead", "treats", "wag_speed", "wag_width", "fetch", "food", "jaw",
                                       "bite", "growl", "whine", "pant"};
    int a, i;
    for (i = 0; i < 12; i++)
        if (!strcmp(what, VN[i])) {
            *got = ((const uint8_t *)&set.v)[i];
            return 1;
        }
    if (!strcmp(what, "page"))
        *got = ui.page;
    else if (!strcmp(what, "cur"))
        *got = ui.cur;
    else if (!strcmp(what, "playing"))
        *got = sq.run;
    else if (!strcmp(what, "pos"))
        *got = sq.step;
    else if (!strcmp(what, "len"))
        *got = w->len;
    else if (!strcmp(what, "walk"))
        *got = set.walk;
    else if (!strcmp(what, "pace"))
        *got = set.pace;
    else if (!strcmp(what, "octave"))
        *got = set.octave;
    else if (!strcmp(what, "skip"))
        *got = set.skip;
    else if (!strcmp(what, "armed"))
        *got = ui.armed;
    else if (!strcmp(what, "ext"))
        *got = sq.ext;
    else if (!strcmp(what, "ext_pace"))
        *got = sq.ext_step > 0.0f ? (int)(FS * 15.0f / sq.ext_step + 0.5f) : 0;
    else if (!strcmp(what, "dirty"))
        *got = set_dirty || walks_dirty;
    else if (!strcmp(what, "voice"))
        *got = man_note >= 0 ? man_note : sq.note;
    else if (!strcmp(what, "notes_out"))
        *got = (int)midi_notes_out;
    else if (!strcmp(what, "barks"))
        *got = (int)n_barks;
    else if (!strcmp(what, "howls"))
        *got = (int)n_howls;
    else if (!strcmp(what, "bend_cents"))
        *got = (int)fm_floorf((dv_meter()->pitch - (float)(man_note >= 0 ? man_note : sq.note)) * 100.0f + 0.5f);
    else if (!strcmp(what, "fired"))
        *got = (int)sq.fired;
    else if (sscanf(what, "note_%d", &a) == 1 && a >= 0 && a < (int)NSTEP)
        *got = w->flag[a] & F_ON ? w->note[a] : -1;
    else if (sscanf(what, "howl_%d", &a) == 1 && a >= 0 && a < (int)NSTEP)
        *got = (w->flag[a] & F_HOWL) != 0;
    else if (sscanf(what, "bark_%d", &a) == 1 && a >= 0 && a < (int)NSTEP)
        *got = (w->flag[a] & F_BARK) != 0;
    else
        return 0;
    return 1;
}
#endif
