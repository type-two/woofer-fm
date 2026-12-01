# WOOFER (apps/dog)

> **Just want to use it? You don't need anything on this page.**
> Go to **[https://type-two.github.io/woofer-fm/](https://type-two.github.io/woofer-fm/)**: play it in your browser, or plug in your FM-1 and press Install (Chrome or Edge).
> We recommend having M-VAVE's firmware 016 on the FM-1 first: that is what this was tested over.
> The same page puts M-VAVE's own firmware back whenever you like. Everything below is for people who want the code.

A bass synth that is a dog. One voice, a walk of up to 64 steps that plays it, eight walks kept in the flash, and a
screen for each control, every one a thing from a dog's world: the player never sees a synth word.
`docs/MANUAL.md` says how to play it and what each control really does; `docs/MEASURED.md` has the numbers.

WOOFER is a working name. It began as a copy of fm1-base's `template/` (MPL-2.0, Charles Vestal).

**Where it stands (2026-11-30):** it builds for the chip, passes its simulator checks, and boots and plays in the
chip emulator on both flash chips. It has never run on a synth, and nobody has listened to it: every claim about
the sound here is a measurement of a WAV file.

## Files

| File | What |
|---|---|
| `../../lib/dogvoice/dog_voice.c`, `dog_voice.h` | The voice, shared with other apps. Its own unit, compiled at -O2; everything in it but `dv_set` runs in the audio interrupt. |
| `app.c` | The walk (the sequencer, also in the audio interrupt), MIDI, the eight screens and the drawn dog. |
| `app.h`, `fm1.toml`, `words.tsv` | The contract with the base, the build settings (`id_prefix = "FM-1_36"`), the screen reader's words. |
| `tests/basic.txt` | The screens and knobs, teaching a walk, walking it, what a restart keeps. |
| `tests/midi.txt` | MIDI in (notes, a howl from legato, a bark from velocity, the bend wheel), following a clock, teaching while walking. |
| `tests/sound.txt`, `tests/colours.txt` | Walks and notes rendered to WAVs for `tools/measure.py`. |
| `tests/screens.txt` | The guide's pictures, rendered straight into `docs/img/` (not one of the checks). |
| `docs/MANUAL.md`, `docs/guide.html` | The user guide, and the same as one file with its pictures inside (`uv run tools/guide.py dog`). |
| `tools/measure.py` | Measures the WAVs: tempo, pitch, the howl's glide, the bark, the low end, the formants. |
| `tools/emu_load.sh` | The chip emulator on one flash chip, keeping the line that says how busy the audio interrupt is. |

## Build and check

From the repository's top:

```sh
./build.sh dog                 # the package for the FM-1: apps/dog/build/fm3000dog-usb.fwsc
./build.sh dog host            # the Mac simulator, then tests/*.txt except screens.txt
tools/emu.sh dog 9000 '2500-2600:PLAY,6000-6100:LFO,7200-7300:GLO' 2000,3300,4600,6600,8200
apps/dog/build/host/fm3000dog_host apps/dog/tests/screens.txt apps/dog/docs/img
uv run tools/guide.py dog
uv run --with numpy --with scipy apps/dog/tools/measure.py apps/dog/build/host
uv run --with numpy --with scipy apps/dog/tools/measure.py emu apps/dog/build/emu/uc25hq80.wav
```

`fm1.toml` keeps `ble = true` although the firmware has no Bluetooth: `build.sh` passes `--no-ble`, and the
package then gets the `-usb` name `tools/emu.sh` looks for.

## How a dog makes sound, and what the voice does with it

A dog's voice works like ours. The larynx makes a buzz, and the throat and mouth, a tube about as long as the
dog's head and neck, pick out bands of it (formants). A longer tube puts the bands lower and closer together, which
is how a growl tells you the size of the dog. The voice here is built the same way:

| Part | In the voice | From |
|---|---|---|
| Larynx | A band-limited pulse at the note's pitch. A growl's pitch is 60 to 130 Hz in real dogs, so a bass line is already in a dog's range. | [3] |
| Throat and mouth | Three band-pass filters at the resonances of a tube closed at one end, F = (2n-1) c / 4L with c = 350 m/s. | [4], [5] |
| Breed | The tube's length: 11.7 cm (terrier), 15 cm (collie), 20.6 cm (hound), 26 cm (mastiff). The first two are the lengths [4] gives for a 6 kg and a 40 kg dog; the mastiff's is our own, past the paper's range. A bigger dog also gets more chest. | [3], [4] |
| Jaw | A four-pole resonant low-pass over the lot. Each note snaps it open and it closes again, and opening the mouth also raises the first two formants (oo to ah). | our own |
| Chest | A sine at the note's pitch added after the jaw, so the note keeps its weight when the jaw is shut. | our own |
| Bark | Louder, brighter, with breath noise in the larynx, the pitch falling on to the note in 18 to 65 ms. Real barks last about 250 to 350 ms, and the harsh ones are only 5 dB more tone than noise. | [1], [2] |
| Howl | The pitch glides to the next note with no new attack; the mouth opens as it starts and is nearly shut as it arrives (ah to oo). Wolf howls peak in pitch early and fall away, and are one unbroken breath. | [6] |
| Growl | A second pulse a little flat, and the whole voice chopped 24 to 42 times a second at uneven lengths. | [3]; the chop rate is our own |
| Whine | A thin sine at 450 to 900 Hz (the note two to four octaves up) that droops on to its pitch. The low voice of a real whine is 460 to 800 Hz. | [7] |
| Pant | Noise through the tract's second and third resonances, a breath out and a breath in by turns, one a step while walking. A real dog pants 5.3 times a second; at pace 120 this gives 4. | [8] |

What is ours and not from the papers: how far a bark's pitch falls (6 to 14 semitones at the most treats), the
growl's chop rate, how the mouth's opening moves the formants, and the mastiff's 26 cm.

### Sources

Read on 2026-11-30. [2] was seen only as search snippets, [5] only as its abstract (the full text is paywalled),
and [8] only as quoted in a later paper.

1. Yin and McCowan 2004, "Barking in domestic dogs: context specificity and individual identification",
   Animal Behaviour 68:343-355. https://cattledogpublishing.com/wp-content/uploads/2022/01/YinMcCowan04.pdf
2. Pongrácz, Molnár, Miklósi and Csányi 2005, on how people classify dog barks, Journal of Comparative
   Psychology 119:136-144 (title not checked). https://core.ac.uk/download/42929816.pdf
3. Faragó and others 2010, "Dogs' expectation about signalers' body size by
   virtue of their growls", PLoS ONE 5(12):e15175.
   https://journals.plos.org/plosone/article?id=10.1371/journal.pone.0015175
4. Taylor, Reby and McComb 2011, "Cross modal perception of body size in domestic dogs", PLoS ONE 6(2):e17069.
   https://pmc.ncbi.nlm.nih.gov/articles/PMC3040207
5. Riede and Fitch 1999, "Vocal tract length and acoustics of vocalization in the domestic dog", Journal of
   Experimental Biology 202:2859-2867.
   https://journals.biologists.com/jeb/article/202/20/2859/8241/Vocal-tract-length-and-acoustics-of-vocalization
6. Palacios, Font and Márquez 2007, "Iberian wolf howls: acoustic structure, individual variation, and a
   comparison with North American populations", Journal of Mammalogy 88:606-613.
   https://www.uv.es/fon/Palacios_etal2007.pdf
7. Sibiryakova, Volodin and Volodina 2021, "Polyphony of domestic dog whines and vocal cues to body size",
   Current Zoology 67(2):165. https://academic.oup.com/cz/article/67/2/165/5870435
8. Crawford 1962, "Mechanical aspects of panting in dogs", Journal of Applied Physiology 17:249-251, as quoted
   in Richards 1970. https://rnd.edpsciences.org/10.1051/rnd:19700614/pdf

## What the dog and the cat could share

`apps/cats/cat_engine.c` is built on the same idea (a glottal pulse and breath noise into three moving formant
filters). Nothing here depends on it. Worth moving to `lib/` once both are settled:

- the state-variable filter both use for formants (`svf_set`, the band-pass with gain 1 at its centre);
- the band-limited pulse (polyBLEP) and the noise source;
- a small "tract": three formants from a tube's length and how open the mouth is;
- the drawing helpers in `app.c` (`disc`, `oval`, `limb`, `tri`), which any flat-colour animal needs;
- `tools/measure.py`: onsets, pitch by autocorrelation, formant peaks. It measures any app's WAVs.

## Build it

```sh
git submodule update --init --recursive
brew install fribidi
base/tools/setup_toolchain.sh --only jieli,ac79-sdk,python     # Docker must be running
./build.sh dog          # the package for the FM-1: apps/dog/build/*.fwsc
./build.sh dog host     # the same firmware as a Mac program, and its checks
```

Install a package with `base/tools/fm1_install.py apps/dog/build/NAME.fwsc` (needs `mido` and `python-rtmidi`).
The guide with pictures is `apps/dog/docs/guide.html`.

## Credit and licence

Made by Monster Robot Soft. Apache-2.0 (`LICENSE`): use it, change it, share it, and keep `NOTICE` with it, which
says who made it first. It is built on [fm1-base](https://github.com/charlesvestal/fm1-base) by Charles Vestal and
felucca-bsp by Leo Kuroshita (`base/`, MPL-2.0). This repository is made from FM-3000 (`2eca93f`), where the work is done.
