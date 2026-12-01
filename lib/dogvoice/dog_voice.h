/* SPDX-License-Identifier: MPL-2.0 */
/* The dog's voice (dog_voice.c, its own -O2 unit): one bass voice built the way a dog makes sound. A pulse source
 * (the larynx) goes through three formant filters (the throat and mouth, sized by the breed) and a resonant
 * low-pass (the jaw), with a chest tone under it. Everything is synthesised; nothing is a recording.
 * The main loop sets the parameters (dv_set); everything else is called from the audio interrupt. */
#pragma once
#include <stdint.h>

enum { BREED_TERRIER, BREED_COLLIE, BREED_HOUND, BREED_MASTIFF, NBREED };
#define DV_MAX 16u                       /* most controls run 0..16 */
#define DV_JAW_MAX 32u
#define DV_TREATS_MAX 8u

typedef struct {                         /* what the player set; bytes, read by the render as they are */
    uint8_t breed;                       /* BREED_*: the size of the voice */
    uint8_t lead;                        /* 0..16: how long a howl takes to reach its note */
    uint8_t treats;                      /* 0..8: how strong a bark is */
    uint8_t wag_speed, wag_width;        /* 0..16: the tail's wobble on the jaw */
    uint8_t fetch;                       /* 0..16: how long a note rings */
    uint8_t food;                        /* 0 bowl (round, hollow) .. 16 bone (hard, buzzing) */
    uint8_t jaw;                         /* 0..32: how far the jaw is open (how bright) */
    uint8_t bite;                        /* 0..16: how hard each note snaps the jaw open, and how it rings */
    uint8_t growl, whine, pant;          /* 0..16: the three moods */
} dv_params_t;

typedef struct {                         /* what sounds now, for the drawn dog (written by the render) */
    float mouth;                         /* 0..1: how open the mouth is */
    float level;                         /* 0..2: how loud the voice is */
    float pitch;                         /* the pitch sounding, as a MIDI note with fractions */
    float wag;                           /* -1..1: where the tail is in its wag */
    float bark;                          /* 1 at a bark's start, falling to 0 over a quarter of a second */
    float howl;                          /* 1 at a howl's start, 0 once it reached its note */
    float pant;                          /* 0..1: the breath */
    uint8_t gate;                        /* a note is held */
} dv_meter_t;

void dv_init(void);
void dv_set(const dv_params_t *p);       /* main loop */
/* audio interrupt only */
void dv_note_on(int note, int bark, int howl);   /* howl: glide there from the note sounding, no new attack */
void dv_note_off(void);
void dv_bend(float semitones);
void dv_pant(int inward);                /* a breath now (the sequencer: one a step, out and in by turns) */
void dv_running(int on);                 /* the walk is running: the breaths come from dv_pant, not the voice's own */
void dv_render(float *out, uint32_t n);  /* n mono samples, about -1..1 */
void dv_panic(void);
const dv_meter_t *dv_meter(void);
float dv_fetch_gate(uint32_t fetch);     /* the part of a step a note is held for, 0.3..0.95 */
