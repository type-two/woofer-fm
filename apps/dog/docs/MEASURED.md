# WOOFER, measured

Nobody has listened to WOOFER and it has never run on a synth. This is what can be said without ears: WAV files
written by the Mac simulator and the chip emulator, measured by `tools/measure.py`. Run on 2026-11-30.

```sh
./build.sh dog host
uv run --with numpy --with scipy apps/dog/tools/measure.py apps/dog/build/host
uv run --with numpy --with scipy apps/dog/tools/measure.py emu apps/dog/build/emu/uc25hq80.wav apps/dog/build/emu/p25q80.wav
```

## What the numbers say

**As a bass.** The walk keeps time: 60.04 beats a minute against 60 set, no onset more than 2.7 ms off the grid
(the simulator renders in blocks of 5.8 ms; the walk itself is counted in samples). Held notes are within 3.4 cents
of their pitch; the barked one reads 12 cents sharp between 140 and 230 ms because its pitch is still landing. The
two lowest notes of the test walk, E1 (41.2 Hz) and G1 (49 Hz), have their fundamental as the strongest harmonic,
at about -9 dBFS, carrying 60 % of the harmonics' power, and 77 % of the power is below 120 Hz. By these measures
it holds a low note with weight. What they do not say is how it sits in a mix, or whether the low end is too much
for the FM-1's small speaker.

**As a dog.** The pieces of the model are all there in the sound: each breed's three formants stand 7 to 11 dB
over their surroundings within a harmonic or two of where a tube of that length puts them, and the voice above
300 Hz gets darker from terrier to mastiff (714, 608, 503, 408 Hz). A bark is 2.1 dB louder at 5 treats of 8,
brighter, and falls 290 cents on to its note. A howl glides between its two notes in one breath while the mouth
opens and closes. A growl chops the note 38 times a second, a whine adds a line at 877 Hz that droops into place,
and the pant breathes in time with the steps.

It is also plainly not a recording of a dog, and three things are far from one:

- Real barks have their loudest band at 390 to 1500 Hz and last about 250 to 350 ms. These are bass notes at 40 to
  100 Hz, as long as the step. Only the gesture is a bark's: the hard start, the noise, the falling pitch.
- Real howls are at 270 to 720 Hz and last seconds. A howl here is a slide of 8 ms to 0.7 s between two bass notes.
- Most of the power is the note's fundamental. The formants, the part that says "dog", are a colour on top: 23 % of the
  power is above 120 Hz in the test walk.

So by measurement it is a bass first, with a dog's articulation. Whether a listener hears a dog is not known.

## The simulator's WAVs

`measure.wav` is the walk `tests/sound.txt` teaches step by step; the others come from `tests/colours.txt`.

```
## measure.wav: the taught walk at pace 60 (a step is 250 ms)
  length 4.56 s, peak -4.3 dBFS, rms -12.4 dBFS
  onsets (s): 0.010 0.505 1.009 2.004 2.506 3.006 3.507
  ok   7 onsets for 7 notes that start (the howled-to note does not start anew)
  ok   tempo from the onsets: 60.04 beats a minute (set: 60); a step 249.84 ms; the worst onset 2.69 ms off the grid
  pitches (autocorrelation over 140..230 ms of each note, after a bark's fall has landed):
  ok   step  1:   41.26 Hz, wanted  41.20 Hz (+2.4 cents)
  ok   step  3:   41.50 Hz, wanted  41.20 Hz (+12.3 cents)
  ok   step  5:   55.05 Hz, wanted  55.00 Hz (+1.7 cents)
  ok   step  9:   55.05 Hz, wanted  55.00 Hz (+1.7 cents)
  ok   step 11:   98.12 Hz, wanted  98.00 Hz (+2.1 cents)
  ok   step 13:   65.42 Hz, wanted  65.41 Hz (+0.5 cents)
  ok   step 15:   49.10 Hz, wanted  49.00 Hz (+3.4 cents)
  the howl, step 5 into step 6: pitch every 20 ms (window 60 ms) from the start of step 6
    -60ms:55.2 -40ms:55.2 -20ms:55.2 +0ms:57.0 +20ms:61.3 +40ms:65.2 +60ms:68.4 +80ms:71.6 +100ms:73.9 +120ms:76.1 +140ms:77.6 +160ms:78.7 +180ms:79.6 +200ms:80.2 +220ms:80.7
  ok   before the howl 55.01 Hz (A1 is 55.00)
  ok   190..240 ms into it 80.72 Hz (E2 is 82.41): -36 cents
  ok   6 of the readings between 20 and 120 ms lie between the two notes, and they only rise: a glide, not a jump
  ok   the level never falls below 83 % of the first note's peak across the join: one breath, no new attack
  ok   the vowel moves with the pitch: the centroid of everything above 300 Hz is 575 Hz just before, 699 Hz as the howl starts and 514 Hz as it arrives: the mouth opens, then closes, ah to oo
  the bark, step 3 against step 1 (both E1), TREATS 5 of 8:
  ok   louder: rms -7.9 against -10.0 dBFS (+2.1 dB), peak -4.3 against -4.7 dBFS
  ok   brighter: spectral centroid 235 against 151 Hz; in its first 120 ms the part above 800 Hz is 29 % against 18 % of the amplitude
  ok   its pitch drops in: 49.2 Hz over the first 62 ms, 41.62 Hz after 100 ms (+290 cents)
  weight, the two lowest notes (the spectrum of 60..230 ms):
  ok   step 1 (41.2 Hz): the fundamental is at -9.2 dBFS and carries 60 % of the harmonics' power; the strongest harmonic is number 1; below 120 Hz lies 77 % of the power
  ok   step 15 (49.0 Hz): the fundamental is at -9.8 dBFS and carries 62 % of the harmonics' power; the strongest harmonic is number 1; below 120 Hz lies 79 % of the power

## the breeds: A1 held, JAW 26, BITE 0, the note's last 400 ms
  terrier  tract 11.7 cm: pitch 55.00 Hz, fundamental -11.2 dBFS, centroid 181 Hz (above 300 Hz: 714 Hz), rms -11.4 dBFS
  ok       formant 1: strongest harmonic near 726 Hz is at 770 Hz, +10.0 dB over the slope of its neighbourhood
  ok       formant 2: strongest harmonic near 1976 Hz is at 1925 Hz, +10.2 dB over the slope of its neighbourhood
  ok       formant 3: strongest harmonic near 3575 Hz is at 3685 Hz, +7.0 dB over the slope of its neighbourhood
  collie   tract 15.0 cm: pitch 55.00 Hz, fundamental -10.2 dBFS, centroid 171 Hz (above 300 Hz: 608 Hz), rms -10.7 dBFS
  ok       formant 1: strongest harmonic near 567 Hz is at 550 Hz, +10.2 dB over the slope of its neighbourhood
  ok       formant 2: strongest harmonic near 1541 Hz is at 1485 Hz, +9.3 dB over the slope of its neighbourhood
  ok       formant 3: strongest harmonic near 2789 Hz is at 2805 Hz, +8.5 dB over the slope of its neighbourhood
  hound    tract 20.6 cm: pitch 55.00 Hz, fundamental -9.3 dBFS, centroid 138 Hz (above 300 Hz: 503 Hz), rms -10.3 dBFS
  ok       formant 1: strongest harmonic near 413 Hz is at 385 Hz, +9.5 dB over the slope of its neighbourhood
  ok       formant 2: strongest harmonic near 1122 Hz is at 1210 Hz, +7.9 dB over the slope of its neighbourhood
  ok       formant 3: strongest harmonic near 2031 Hz is at 2090 Hz, +6.8 dB over the slope of its neighbourhood
  mastiff  tract 26.0 cm: pitch 54.99 Hz, fundamental -8.7 dBFS, centroid 139 Hz (above 300 Hz: 408 Hz), rms -9.6 dBFS
  ok       formant 1: strongest harmonic near 327 Hz is at 330 Hz, +10.8 dB over the slope of its neighbourhood
  ok       formant 2: strongest harmonic near 889 Hz is at 990 Hz, +7.2 dB over the slope of its neighbourhood
  ok       formant 3: strongest harmonic near 1609 Hz is at 1650 Hz, +8.1 dB over the slope of its neighbourhood
  ok   the bigger the dog the darker: the centroid above 300 Hz falls from terrier to mastiff

## growl: A1 held, GROWL 0 against 12
  growl_0.wav: the loudness swings 7 % of its top; strongest swing at 55.0 Hz; rms -10.4 dBFS
  growl_12.wav: the loudness swings 29 % of its top; strongest swing at 38.3 Hz; rms -10.5 dBFS
  ok   a growl chops the note: 29 % against 7 %, at 38 times a second (the model: 24 to 42, uneven)

## whine: A1 held, WHINE 0 against 12
  without: strongest line in 400..1000 Hz at 550 Hz, -26.8 dBFS; with: 877 Hz, -17.8 dBFS
  ok   a whine adds a line at 877 Hz (+9.1 dB): 15.9 times the note
  ok   and it droops on to it: 967 Hz in the first 70 ms, 877 Hz later

## pant: an empty walk running at pace 120, PANT 0 against 12
  ok   without: silence (-240 dBFS)
  ok   with: 17 breaths in 2.4 s, 124.8 ms apart (a step is 125 ms: 4.0 breaths in and out a second), rms -28.9 dBFS, centroid 2880 Hz
    breaths out and in differ: centroids 3036 Hz and 2379 Hz by turns

every measurement inside its limit
```

## The chip emulator

The same package that would go on a synth, run instruction by instruction by fm1-emu
(`tools/emu.sh dog 9000 '2500-2600:PLAY,6000-6100:LFO,7200-7300:GLO' 2000,3300,4600,6600,8200`), on both flash
chips. PLAY is pressed at 2.5 s and walk 1 runs as it ships, at pace 124.

```
## apps/dog/build/emu/uc25hq80.wav: walk 1 at pace 124 from the chip emulator
  length 8.85 s, peak -6.5 dBFS, rms -15.2 dBFS
  ok   35 onsets over 53 steps; tempo 123.96 beats a minute (set: 124); a step 121.01 ms; the worst onset 27.4 ms off the grid
  ok   step 4 (A2, 110 Hz) each round: 110.2 Hz, 110.2 Hz, 110.2 Hz, 110.2 Hz
  the first rounds: below 120 Hz lies 63 % of the power, centroid 312 Hz

## apps/dog/build/emu/p25q80.wav: walk 1 at pace 124 from the chip emulator
  length 8.85 s, peak -6.5 dBFS, rms -15.2 dBFS
  ok   35 onsets over 53 steps; tempo 123.96 beats a minute (set: 124); a step 121.01 ms; the worst onset 27.4 ms off the grid
  ok   step 4 (A2, 110 Hz) each round: 110.2 Hz, 110.2 Hz, 110.2 Hz, 110.2 Hz
  the first rounds: below 120 Hz lies 63 % of the power, centroid 312 Hz

every measurement inside its limit
```

The onsets furthest off the grid are the steps a howl arrives on, which swell in over 30 ms instead of starting
at once.

The audio interrupt's load, from `tools/emu_load.sh` (walk 1 running, the screen redrawn twenty times a second):

```
cpu0: 11.1% in an ISR, 0.3% nested (27.4 M ISR instructions per emulated s)
```

The emulator counts one instruction a cycle at 240 MHz, so this is a count of instructions, not a timing on a
real chip, where code read from the flash can be slower.
