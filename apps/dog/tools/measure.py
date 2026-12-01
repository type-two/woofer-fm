#!/usr/bin/env python3
# SPDX-License-Identifier: MPL-2.0
"""Measure the WAVs the simulator checks write (tests/sound.txt, tests/colours.txt), so that what the dog is said
to do is a number and not an opinion. Needs numpy and scipy:

    uv run --with numpy --with scipy apps/dog/tools/measure.py apps/dog/build/host

Prints a report (docs/MEASURED.md is a copy of one) and exits 1 if a measurement is outside its limit."""
import sys, os, wave
import numpy as np
from scipy.signal import butter, sosfiltfilt, find_peaks

FS = 44100
bad = []


def load(path):
    w = wave.open(path)
    n, ch, sw = w.getnframes(), w.getnchannels(), w.getsampwidth()
    raw = np.frombuffer(w.readframes(n), dtype=np.uint8).reshape(-1, sw)
    if sw == 2:
        x = raw.view(np.int16).reshape(-1).astype(np.float64) / 32768
    else:
        b = raw.astype(np.int32)
        v = b[:, 0] | b[:, 1] << 8 | b[:, 2] << 16
        x = np.where(v >= 1 << 23, v - (1 << 24), v).astype(np.float64) / (1 << 23)
    assert w.getframerate() == FS
    return x.reshape(-1, ch)[:, 0]


def db(v):
    return 20 * np.log10(max(v, 1e-12))


def rms(x):
    return float(np.sqrt(np.mean(x * x))) if len(x) else 0.0


def env(x, ms=4.0):
    n = int(FS * ms / 1000)
    return np.sqrt(np.convolve(x * x, np.ones(n) / n, mode="same"))


def hz(note):
    return 440.0 * 2 ** ((note - 69) / 12)


def cents(f, ref):
    return 1200 * np.log2(f / ref)


def pitch(x, lo=30.0, hi=400.0):
    """the fundamental of x by autocorrelation, refined by a parabola; 0 when there is none"""
    x = x - np.mean(x)
    if rms(x) < 1e-4:
        return 0.0
    x = sosfiltfilt(butter(4, 600, fs=FS, output="sos"), x)
    n = len(x)
    f = np.fft.rfft(x * np.hanning(n), 2 * n)
    ac = np.fft.irfft(np.abs(f) ** 2)[:n]
    ac /= ac[0]
    a, b = int(FS / hi), min(int(FS / lo), n - 2)
    if b <= a + 2:
        return 0.0
    k = a + int(np.argmax(ac[a:b]))
    if ac[k] < 0.3 or k <= a or k >= b - 1:
        return 0.0
    y0, y1, y2 = ac[k - 1], ac[k], ac[k + 1]
    k = k + 0.5 * (y0 - y2) / (y0 - 2 * y1 + y2)
    return FS / k


def spectrum(x):
    w = np.hanning(len(x))
    s = np.abs(np.fft.rfft(x * w)) / (np.sum(w) / 2)
    return np.fft.rfftfreq(len(x), 1 / FS), s


def centroid(x, lo=20, hi=12000):
    f, s = spectrum(x)
    m = (f >= lo) & (f <= hi)
    p = s[m] ** 2
    return float(np.sum(f[m] * p) / max(np.sum(p), 1e-20))


def band(x, lo, hi):
    f, s = spectrum(x)
    m = (f >= lo) & (f < hi)
    return float(np.sqrt(np.sum(s[m] ** 2)))


def onsets(x, thresh_db=-34.0, gap=0.1, rise=1.5):
    """where a note starts: the level (over 26 ms, longer than the lowest note's period) is above the threshold and
    at least `rise` times what it was 30 ms before; then the exact moment is where the wave first leaves the range
    it kept over the 20 ms before"""
    e = env(x, 26.0)
    lag = int(0.030 * FS)
    was = np.concatenate([np.zeros(lag), e[:-lag]])
    on = (e > 10 ** (thresh_db / 20)) & (e > rise * was)
    out, last = [], -1e9
    for i in np.flatnonzero(on):
        if (i - last) / FS > gap:
            a = max(0, i - int(0.045 * FS))
            for j in range(a, i + int(0.01 * FS)):
                ref = np.max(np.abs(x[max(0, j - int(0.02 * FS)):j])) if j > 0 else 0.0
                if abs(x[j]) > max(1.6 * ref, 10 ** (thresh_db / 20)):
                    break
            out.append(j / FS)
        last = i
    return np.array(out)


def check(ok, text):
    print(("  ok   " if ok else "  FAIL ") + text)
    if not ok:
        bad.append(text)


def seg(x, t0, t1):
    return x[int(t0 * FS):int(t1 * FS)]


def measure_walk(path):
    print(f"\n## {os.path.basename(path)}: the taught walk at pace 60 (a step is 250 ms)")
    x = load(path)
    print(f"  length {len(x) / FS:.2f} s, peak {db(np.max(np.abs(x))):.1f} dBFS, rms {db(rms(x)):.1f} dBFS")
    on = onsets(x)
    print("  onsets (s):", " ".join(f"{t:.3f}" for t in on))
    # the walk: step -> note (a howl's second note has no onset of its own)
    steps = {0: 28, 2: 28, 4: 33, 8: 33, 10: 43, 12: 36, 14: 31}
    check(len(on) == len(steps), f"{len(on)} onsets for {len(steps)} notes that start (the howled-to note does not start anew)")
    if len(on) != len(steps):
        return
    t0 = on[0]
    st = np.array(sorted(steps))
    fit = np.polyfit(st, on, 1)
    step_s = fit[0]
    resid = on - np.polyval(fit, st)
    bpm = 60 / (4 * step_s)
    check(abs(bpm - 60) < 0.3, f"tempo from the onsets: {bpm:.2f} beats a minute (set: 60); a step {step_s * 1000:.2f} ms; "
          f"the worst onset {np.max(np.abs(resid)) * 1000:.2f} ms off the grid")
    print("  pitches (autocorrelation over 140..230 ms of each note, after a bark's fall has landed):")
    for s, t in zip(st, on):
        f = pitch(seg(x, t + 0.14, t + 0.23))
        c = cents(f, hz(steps[s])) if f else 9999
        check(abs(c) < 15, f"step {s + 1:2d}: {f:7.2f} Hz, wanted {hz(steps[s]):6.2f} Hz ({c:+.1f} cents)")
    # the howl: step 5 (A1) glides into step 6 (E2)
    t5 = t0 + 4 * step_s
    print("  the howl, step 5 into step 6: pitch every 20 ms (window 60 ms) from the start of step 6")
    track = []
    for k in range(-3, 12):
        t = t5 + step_s + k * 0.02
        track.append((k * 20, pitch(seg(x, t - 0.03, t + 0.03), 40, 200)))
    print("   ", " ".join(f"{ms:+d}ms:{f:.1f}" for ms, f in track))
    before = pitch(seg(x, t5 + 0.08, t5 + 0.22))
    after = pitch(seg(x, t5 + step_s + 0.19, t5 + step_s + 0.24), 40, 200)
    mid = [f for ms, f in track if 20 <= ms <= 120 and f > 0]
    inside = [f for f in mid if hz(33) * 1.03 < f < hz(40) * 0.97]
    rising = all(b >= a - 0.5 for a, b in zip(mid, mid[1:]))
    check(abs(cents(before, hz(33))) < 15, f"before the howl {before:.2f} Hz (A1 is {hz(33):.2f})")
    check(abs(cents(after, hz(40))) < 40, f"190..240 ms into it {after:.2f} Hz (E2 is {hz(40):.2f}): {cents(after, hz(40)):+.0f} cents")
    check(len(inside) >= 3 and rising, f"{len(inside)} of the readings between 20 and 120 ms lie between the two notes, and they only rise: a glide, not a jump")
    e = env(x, 26.0)
    dip = np.min(e[int((t5 + step_s - 0.02) * FS):int((t5 + step_s + 0.05) * FS)]) / np.max(e[int(t5 * FS):int((t5 + step_s) * FS)])
    check(dip > 0.3, f"the level never falls below {dip * 100:.0f} % of the first note's peak across the join: one breath, no new attack")
    def voice(a, b):                    # the centroid of the part above 300 Hz: where the mouth's resonances are
        return centroid(seg(x, t5 + step_s + a, t5 + step_s + b), 300, 6000)
    v_pre, v0, v1 = voice(-0.07, -0.01), voice(0.0, 0.06), voice(0.17, 0.23)
    check(v0 > v1 * 1.25 and v0 > v_pre * 1.1,
          f"the vowel moves with the pitch: the centroid of everything above 300 Hz is {v_pre:.0f} Hz just before, {v0:.0f} Hz as the howl starts "
          f"and {v1:.0f} Hz as it arrives: the mouth opens, then closes, ah to oo")
    # the bark: step 3 against step 1, the same note
    a, b = seg(x, on[0], on[0] + 0.23), seg(x, on[1], on[1] + 0.23)
    la, lb = db(rms(a)), db(rms(b))
    pa, pb = db(np.max(np.abs(a))), db(np.max(np.abs(b)))
    ca, cb = centroid(a), centroid(b)
    a1, b1 = seg(x, on[0], on[0] + 0.12), seg(x, on[1], on[1] + 0.12)
    ha, hb = band(a1, 800, 8000) / band(a1, 20, 8000), band(b1, 800, 8000) / band(b1, 20, 8000)
    print("  the bark, step 3 against step 1 (both E1), TREATS 5 of 8:")
    check(lb - la > 1.5, f"louder: rms {lb:.1f} against {la:.1f} dBFS ({lb - la:+.1f} dB), peak {pb:.1f} against {pa:.1f} dBFS")
    check(cb > ca * 1.2 and hb > ha * 1.2, f"brighter: spectral centroid {cb:.0f} against {ca:.0f} Hz; in its first 120 ms the part above 800 Hz is {hb * 100:.0f} % against {ha * 100:.0f} % of the amplitude")
    f_early = pitch(seg(x, on[1] + 0.002, on[1] + 0.062), 40, 300)
    f_late = pitch(seg(x, on[1] + 0.10, on[1] + 0.22))
    check(f_early > f_late * 1.08, f"its pitch drops in: {f_early:.1f} Hz over the first 62 ms, {f_late:.2f} Hz after 100 ms ({cents(f_early, f_late):+.0f} cents)" if f_early else "no pitch found at the bark's start")
    # weight: the lowest notes
    print("  weight, the two lowest notes (the spectrum of 60..230 ms):")
    for s in (0, 14):
        t = t0 + s * step_s
        y = seg(x, t + 0.06, t + 0.23)
        f, sp = spectrum(y)
        f0 = hz(steps[s])
        h = [float(np.max(sp[(f > f0 * k * 0.93) & (f < f0 * k * 1.07)])) for k in range(1, 40) if f0 * k < 8000]
        share = h[0] ** 2 / sum(v * v for v in h)
        strongest = int(np.argmax(h)) + 1
        check(share > 0.25 and db(h[0]) > -30,
              f"step {s + 1} ({f0:.1f} Hz): the fundamental is at {db(h[0]):.1f} dBFS and carries {share * 100:.0f} % of the harmonics' power; "
              f"the strongest harmonic is number {strongest}; below 120 Hz lies {(band(y, 20, 120) / band(y, 20, 12000)) ** 2 * 100:.0f} % of the power")


BREEDS = [("terrier", 11.7), ("collie", 15.0), ("hound", 20.6), ("mastiff", 26.0)]


def envelope_peaks(x, f0):
    """the harmonics' levels, and the strongest ones between 250 Hz and 4 kHz"""
    f, sp = spectrum(x)
    hs = [(f0 * k, float(np.max(sp[(f > f0 * (k - 0.4)) & (f < f0 * (k + 0.4))]))) for k in range(1, int(5000 / f0))]
    return hs


def measure_colours(d):
    print("\n## the breeds: A1 held, JAW 26, BITE 0, the note's last 400 ms")
    cs = []
    for name, cm in BREEDS:
        p = os.path.join(d, f"breed_{name}.wav")
        if not os.path.exists(p):
            print("  (no", p + ")")
            return
        x = load(p)
        y = x[-int(0.42 * FS):-int(0.02 * FS)]
        f0 = pitch(y)
        hs = envelope_peaks(y, f0)
        fr = np.array([h[0] for h in hs])
        lv = np.array([h[1] for h in hs])
        tube = [350 * 100 * (2 * n - 1) / (4 * cm) for n in (1, 2, 3)]
        # the mouth at this setting, half a second into the note: the jaw's share and what is left of the note's snap
        m = 26 / 32 * 0.55 + 0.2 * float(np.exp(-0.5 / 0.9))
        want = [tube[0] * (0.55 + 0.75 * m), tube[1] * (0.60 + 0.50 * m), tube[2] * (0.90 + 0.10 * m)]
        found = []
        ldb = 20 * np.log10(np.maximum(lv, 1e-9))
        for w in want:                  # the harmonic that stands highest over the slope of its neighbourhood
            near = (fr > w * 0.5) & (fr < w * 1.7)
            fit = np.polyfit(np.log(fr[near]), ldb[near], 1)
            over = ldb - np.polyval(fit, np.log(fr))
            sel = (fr > w * 0.75) & (fr < w * 1.25)
            k = np.argmax(np.where(sel, over, -99))
            found.append((fr[k], over[k]))
        c = centroid(y)
        cv = centroid(y, 300, 6000)
        cs.append(cv)
        fund = db(lv[0])
        print(f"  {name:8s} tract {cm:4.1f} cm: pitch {f0:.2f} Hz, fundamental {fund:.1f} dBFS, centroid {c:.0f} Hz (above 300 Hz: {cv:.0f} Hz), rms {db(rms(y)):.1f} dBFS")
        for i, (w, (ff, up)) in enumerate(zip(want, found)):
            check(up > 3.0, f"    formant {i + 1}: strongest harmonic near {w:.0f} Hz is at {ff:.0f} Hz, {up:+.1f} dB over the slope of its neighbourhood")
    check(all(a > b for a, b in zip(cs, cs[1:])), "the bigger the dog the darker: the centroid above 300 Hz falls from terrier to mastiff")

    def note(name):
        return load(os.path.join(d, name))

    print("\n## growl: A1 held, GROWL 0 against 12")
    for name in ("growl_0.wav", "growl_12.wav"):
        x = note(name)
        y = x[int(0.15 * FS):-int(0.05 * FS)]
        e = env(y, 1000.0 / hz(33))       # over exactly one period of the note, so the note's own wave cancels
        e = e[int(0.05 * FS):-int(0.05 * FS)]
        depth = (np.percentile(e, 95) - np.percentile(e, 5)) / np.percentile(e, 95)
        f, sp = spectrum(e - np.mean(e))
        m = (f > 8) & (f < 70)
        fm = f[m][np.argmax(sp[m])]
        print(f"  {name}: the loudness swings {depth * 100:.0f} % of its top; strongest swing at {fm:.1f} Hz; rms {db(rms(y)):.1f} dBFS")
        if name == "growl_0.wav":
            d0 = depth
        else:
            check(depth > d0 + 0.15 and 15 < fm < 50, f"a growl chops the note: {depth * 100:.0f} % against {d0 * 100:.0f} %, at {fm:.0f} times a second (the model: 24 to 42, uneven)")

    print("\n## whine: A1 held, WHINE 0 against 12")
    lv = []
    for name in ("whine_0.wav", "whine_12.wav"):
        x = note(name)
        y = x[int(0.3 * FS):int(0.6 * FS)]
        f, sp = spectrum(y)
        m = (f > 400) & (f < 1000)
        k = np.argmax(sp[m])
        lv.append((f[m][k], db(sp[m][k])))
    early = note("whine_12.wav")
    f, sp = spectrum(early[int(0.01 * FS):int(0.07 * FS)])
    m = (f > 400) & (f < 1200)
    fe = f[m][np.argmax(sp[m])]
    print(f"  without: strongest line in 400..1000 Hz at {lv[0][0]:.0f} Hz, {lv[0][1]:.1f} dBFS; with: {lv[1][0]:.0f} Hz, {lv[1][1]:.1f} dBFS")
    check(lv[1][1] > lv[0][1] + 6 and 430 < lv[1][0] < 950, f"a whine adds a line at {lv[1][0]:.0f} Hz ({lv[1][1] - lv[0][1]:+.1f} dB): {lv[1][0] / hz(33):.1f} times the note")
    check(fe > lv[1][0] * 1.04, f"and it droops on to it: {fe:.0f} Hz in the first 70 ms, {lv[1][0]:.0f} Hz later")

    print("\n## pant: an empty walk running at pace 120, PANT 0 against 12")
    for name in ("pant_0.wav", "pant_12.wav"):
        x = note(name)
        e = env(x, 5.0)
        on = onsets(x, -50.0, 0.05)
        level = db(rms(x))
        if name == "pant_0.wav":
            check(level < -80, f"without: silence ({level:.0f} dBFS)")
        else:
            gaps = np.diff(on)
            c = centroid(x)
            check(len(on) >= 12 and abs(np.median(gaps) - 0.125) < 0.004,
                  f"with: {len(on)} breaths in {len(x) / FS:.1f} s, {np.median(gaps) * 1000:.1f} ms apart (a step is 125 ms: {1 / np.median(gaps) / 2:.1f} breaths in and out a second), "
                  f"rms {level:.1f} dBFS, centroid {c:.0f} Hz")
            ev, od = [], []
            for i, t in enumerate(on[:16]):
                (ev if i % 2 == 0 else od).append(centroid(seg(x, t, t + 0.06)))
            print(f"    breaths out and in differ: centroids {np.mean(ev):.0f} Hz and {np.mean(od):.0f} Hz by turns")


def measure_emu(path, pace=124.0):
    """the chip emulator's recording of walk 1 as it ships (tools/emu.sh dog ... with PLAY pressed): the real compiled
    firmware, so the tempo and a pitch here are the chip code's, not the Mac build's"""
    print(f"\n## {path}: walk 1 at pace {pace:.0f} from the chip emulator")
    x = load(path)
    print(f"  length {len(x) / FS:.2f} s, peak {db(np.max(np.abs(x))):.1f} dBFS, rms {db(rms(x)):.1f} dBFS")
    on = onsets(x, -36.0, 0.07)
    if len(on) < 8:
        check(False, f"only {len(on)} onsets")
        return
    nominal = 15.0 / pace
    k = np.round((on - on[0]) / nominal)
    fit = np.polyfit(k, on, 1)
    resid = on - np.polyval(fit, k)
    bpm = 15.0 / fit[0]
    check(abs(bpm - pace) < 0.5, f"{len(on)} onsets over {int(k[-1]) + 1} steps; tempo {bpm:.2f} beats a minute (set: {pace:.0f}); a step {fit[0] * 1000:.2f} ms; "
          f"the worst onset {np.max(np.abs(resid)) * 1000:.1f} ms off the grid")
    # step 4 of every round is A2, 110 Hz: short, but eight of its periods fit in the note
    got = []
    for t, kk in zip(on, k):
        if int(kk) % 16 == 3:
            f = pitch(seg(x, t + 0.012, t + 0.068), 60, 300)
            if f:
                got.append(f)
    if got:
        check(all(abs(cents(f, 110.0)) < 25 for f in got), "step 4 (A2, 110 Hz) each round: " + ", ".join(f"{f:.1f} Hz" for f in got))
    y = seg(x, on[0], on[0] + 4 * 16 * nominal)
    print(f"  the first rounds: below 120 Hz lies {(band(y, 20, 120) / band(y, 20, 12000)) ** 2 * 100:.0f} % of the power, centroid {centroid(y):.0f} Hz")


if __name__ == "__main__":
    if len(sys.argv) > 2 and sys.argv[1] == "emu":
        for p in sys.argv[2:]:
            measure_emu(p)
        print("\n" + (f"{len(bad)} MEASUREMENTS OUTSIDE THEIR LIMITS" if bad else "every measurement inside its limit"))
        sys.exit(1 if bad else 0)
    d = sys.argv[1] if len(sys.argv) > 1 else "apps/dog/build/host"
    measure_walk(os.path.join(d, "measure.wav"))
    if os.path.exists(os.path.join(d, "breed_hound.wav")):
        measure_colours(d)
    print("\n" + (f"{len(bad)} MEASUREMENTS OUTSIDE THEIR LIMITS" if bad else "every measurement inside its limit"))
    sys.exit(1 if bad else 0)
