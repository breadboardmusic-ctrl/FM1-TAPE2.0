#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Make firmware/gen/samples.h, the sounds that come with the firmware: grandpiano, marimba and bowed breath.

  python3 tools/make_samples.py DIR        (needs numpy and ffmpeg)

DIR holds the notes named in ZONES below, from the Versilian Community Sample Library, which is CC0 (public domain):
github.com/sgossner/VCSL, "Grand Piano, Kawai - Legacy/Sustains/GrandPno_Main_Sus_*_v3_rr1.wav" as p_*.wav and
"Marimba/Marimba_hit_Outrigger_*_med_01.wav" as m_*.wav,
"Baroque Tenor Recorder/SusVib/TenRecorder_SusVib_*_rr1_Main.wav" as b_*.wav and
"Vibraphone/Bowed/Vibes_bowed_*_rr1_Main.wav" as v_*.wav.

Each note: one channel, 22.05 kHz, its decay taken out (sample.h puts it back: the quiet end keeps its detail in 8 bits),
the piano's looped at its end, then 8 bits by mu-law. The marimba is the exception: only its partials, 16 bits, 11.025 or 22.05 kHz (see marimba()). Bowed breath is stereo, 16 kHz: two passes of the
recorder's breath, one a little sharp and to the left, one a little flat and to the right, with a vibraphone bar played by a
bow swelling in the middle of them; looped for as long as the key is down. The bytes are written as C strings, so FM-1 Studio takes them as text."""
import subprocess
import sys
from pathlib import Path

import numpy as np

FS = 22050
#          file   root  highest note, seconds, looped
ZONES = {
    "GRANDPIANO": [("p_C2", 48, 52, 1.5, 1), ("p_A2", 57, 58, 1.4, 1), ("p_C3", 60, 63, 1.5, 1), ("p_G3", 67, 70, 1.2, 1),
                   ("p_D4", 74, 77, 0.9, 1), ("p_A4", 81, 86, 0.8, 1), ("p_G5", 91, 127, 0.5, 1)],
    "MARIMBA": [("m_F1", 41, 48, 1.3, 0), ("m_G2", 55, 60, 1.0, 0), ("m_F3", 65, 71, 0.8, 0), ("m_G4", 79, 87, 0.4, 0),
                ("m_C6", 96, 127, 0.22, 0)],
}

FB = 16000
#          name    root highest, recorder (its note), bowed bar (its note), seconds
BOWED = [("c_C4", 60, 64, "b_C3", 60, "v_E3", 64, 1.8), ("c_A4", 69, 73, "b_A3", 69, "v_G3", 67, 1.8), ("c_F5", 78, 127, "b_F#4", 78, "v_D4", 74, 1.8)]


def read(path):
    raw = subprocess.run(["ffmpeg", "-v", "error", "-i", str(path), "-ac", "2", "-ar", "44100", "-f", "f32le", "-"],
                         capture_output=True, check=True).stdout
    return np.frombuffer(raw, np.float32).reshape(-1, 2).astype(float)


def halve(x):                                   # 44.1 -> 22.05 kHz, all above 10 kHz gone
    n = len(x) + len(x) % 2
    s = np.fft.rfft(x, n)
    f = np.arange(len(s)) * 44100 / n
    s *= np.clip((10800 - f) / 800, 0, 1)
    return np.fft.irfft(s, n)[::2]


def pitch(x, root, partials):                   # the first partials' tuning near the root, in semitones off it
    n = 1 << 19
    w = x[1000:1000 + FS]
    s = np.abs(np.fft.rfft(w * np.hanning(len(w)), n))
    k = np.arange(-60, 61) / 100
    hz = 440 * 2 ** ((root + k - 69) / 12)
    v = sum(np.log(1e-9 + s[np.round(hz * h * n / FS).astype(int)]) for h in partials)
    return k[v.argmax()]


def varispeed(x, ratio, fs):                    # both channels at `ratio` times the speed, 44.1 kHz -> fs
    n = len(x)
    s = np.fft.rfft(x, axis=0)
    f = np.arange(len(s)) * 44100 / n
    s *= np.clip((fs * 0.47 / ratio - f) / (fs * 0.03 / ratio), 0, 1)[:, None]
    y = np.fft.irfft(s, n * 4, axis=0) * 4      # (four times finer, then a straight line between two)
    at = np.arange(0, len(y) - 4, 4 * ratio * 44100 / fs)
    i = at.astype(int)
    return y[i] + (y[i + 1] - y[i]) * (at - i)[:, None]


def onset(a, part):
    m = np.abs(a).max(1)
    return np.nonzero(m > m.max() * part)[0][0]


def bowed(src, name, root, rec, rec_note, bar, bar_note, seconds):
    r, v = read(src / (rec + ".wav")), read(src / (bar + ".wav"))
    def off(a, at, note):                       # how far it is from its note, semitones
        x = halve(a[at:at + 88200].sum(1) if abs(np.corrcoef(a[at:at + 88200].T)[0, 1]) > .5 else a[at:at + 88200, 0])
        return pitch(x, note, (1, 2) if a is r else (1,))
    n, on = int(seconds * FB), max(0, onset(r, 0.1) - 400)
    pr, pv = off(r, on + 22050, rec_note), off(v, onset(v, 0.3), bar_note)
    def layer(a, at, semis):
        y = varispeed(a[at:at + int(44100 * 3.4)], 2 ** (semis / 12), FB)[:n]
        return y / np.sqrt((y ** 2).mean())
    left = layer(r, on, root - rec_note - pr + 0.05)
    right = layer(r, on + int(44100 * 1.1), root - rec_note - pr - 0.05)
    bow = layer(v, max(0, onset(v, 0.12) - 400), root - bar_note - pv)
    t = np.arange(n) / FB
    right *= np.minimum(1, t / 0.12)[:, None]   # (it is cut from inside a note: it fades in)
    side = lambda y, l, rr: np.stack([y.mean(1) * l + y[:, 0] * 0.15, y.mean(1) * rr + y[:, 1] * 0.15], 1)
    x = side(left, 0.92, 0.08) + side(right, 0.08, 0.92) + bow * 0.8 * np.minimum(1, 0.2 + t / 0.9)[:, None]
    cf = int(0.35 * FB)                         # the loop, as note() does, over both channels
    tail, best = x[n - cf:], (-2, 0)
    for s in range(cf + int(0.08 * FB), int(n * 0.4)):
        h = x[s - cf:s]
        c = (h * tail).sum() / np.sqrt((h * h).sum() * (tail * tail).sum())
        if c > best[0]:
            best = (c, s)
    corr, loop = best
    w = np.linspace(0, 1, cf)[:, None]
    h = x[loop - cf:loop]
    x[n - cf:] = (tail * (1 - w) + h * w) / np.sqrt((1 - w) ** 2 + w ** 2 + 2 * w * (1 - w) * max(corr, 0))
    x /= np.abs(x).max() / 0.98
    x[:64] *= np.linspace(0, 1, 64)[:, None]
    b = mulaw(x.reshape(-1))
    err = unlaw(b) - x.reshape(-1)
    print("%-6s root %d  layers off %+.2f %+.2f  %5d frames  loop %5d (alike %.3f)  left/right %.2f  noise %.1f dB" % (
        name, root, pr, pv, n, loop, corr, np.corrcoef(x.T)[0, 1], 10 * np.log10((err ** 2).mean() / (x ** 2).mean())))
    return b, n, loop


def mulaw(x):                                   # x -1..1 -> bytes; sample.h's table undoes it
    y = np.sign(x) * np.log1p(255 * np.abs(x)) / np.log(256)
    return (np.clip(np.round(y * 127), -127, 127).astype(int) + 128).astype(np.uint8)


def unlaw(b):
    y = (b.astype(int) - 128) / 127
    return np.sign(y) * (256 ** np.abs(y) - 1) / 255


def c_string(b):
    out, line = [], ""
    for i, v in enumerate(b):
        nxt = b[i + 1] if i + 1 < len(b) else 0
        if 32 <= v < 127 and v not in (34, 63, 92):
            t = chr(v)
        else:
            t = "\\%o" % v if not 48 <= nxt < 56 else "\\%03o" % v
        line += t
        if len(line) > 150:
            out.append('"%s"' % line)
            line = ""
    if line:
        out.append('"%s"' % line)
    return "\n".join(out)


def pcm16(name, b):
    rows = [",".join(map(str, b[i:i + 20])) for i in range(0, len(b), 20)]
    return "static const int16_t SMP_%s[%d] __attribute__((aligned(4))) = {\n%s};" % (name, len(b), ",\n".join(rows))


def marimba(x, root):
    """A struck bar is a few pure partials: after the mallet (30 ms, gone over by 60) only those stay, the rest of the
    recording (hiss, rumble) goes. 16 bit; the low bars at 11.025 kHz (nothing but noise above 5.3 kHz), so that costs no
    more than 8 did. From G4 up at 22.05 kHz: halved, the FM-1's linear interpolation would let a whistle at 11025 - f through"""
    f0 = 440 * 2 ** ((root - 69) / 12)
    n = 1 << 16
    X = np.fft.rfft(x, n)
    f = np.fft.rfftfreq(n, 1 / FS)
    P = np.abs(X) ** 2
    reach = int(25 * n / FS)                    # a partial: the strongest within 25 Hz, within 45 dB of the loudest
    keep = np.zeros(len(f))
    for k in np.nonzero((f > 0.8 * f0) & (P > P[f > 0.8 * f0].max() * 10 ** -4.5))[0]:
        if P[k] == P[max(0, k - reach):k + reach + 1].max():
            keep = np.maximum(keep, np.clip((40 - np.abs(f - f[k])) / 20, 0, 1))  # +-20 Hz whole, gone at 40
    low = np.clip((f - 0.5 * f0) / (0.3 * f0), 0, 1)        # (nothing under the note, the mallet's part neither)
    hit = np.fft.irfft(X * low)[:len(x)]
    ring = np.fft.irfft(X * keep)[:len(x)]
    w = np.clip((int(0.06 * FS) - np.arange(len(x))) / (0.03 * FS), 0, 1)
    y = hit * w + ring * (1 - w)
    f4 = len(y) // 4
    y[-f4:] *= np.linspace(1, 0, f4) ** 2
    m = len(y) // 2 * 2
    if f0 < 500:                                # half the rate
        y = np.fft.irfft(np.fft.rfft(y[:m])[:m // 4 + 1]) / 2
    y[:4] *= np.linspace(0, 1, 4)
    return np.round(y * 0.98 / np.abs(y).max() * 32767).astype(np.int16), FS // 2 if f0 < 500 else FS


def note(path, root, seconds, looped):
    a = read(path)
    ch = np.abs(a).max(0).argmax()
    x = a[:, ch]
    on = np.nonzero(np.abs(x) > np.abs(x).max() * 0.02)[0][0]
    x = halve(x[max(0, on - 60):on + int(44100 * 4)])
    cents = pitch(x, root, (1, 2) if looped else (1,))    # (a bar's are not harmonic)
    t = np.arange(len(x)) / FS                  # the decay: a line through the level in dB
    win = FS // 20
    lv = np.array([np.sqrt((x[i:i + win] ** 2).mean()) for i in range(0, len(x) - win, win)]) + 1e-9
    tm = (np.arange(len(lv)) + 0.5) * win / FS
    use = (tm > 0.08) & (tm < seconds)
    slope = np.polyfit(tm[use], np.log(lv[use]), 1)[0]
    rate = min(max(-slope, 0.3), 12.0)          # 1/s
    n = int(seconds * FS)
    x = x[:n + 100] * np.exp(rate * t[:n + 100])
    loop, corr = 0, 0
    if looped:                                  # end on n; the loop's length: where the sound before both ends is most alike
        cf = int(0.12 * seconds * FS)
        e = n
        tail = x[e - cf:e]
        best = (-2, 0)
        for s in range(int(n * 0.45), int(n * 0.86)):
            h = x[s - cf:s]
            r = (h * tail).sum() / np.sqrt((h * h).sum() * (tail * tail).sum() + 1e-12)
            if r > best[0]:
                best = (r, s)
        corr, loop = best
        w = np.linspace(0, 1, cf)
        h = x[loop - cf:loop]
        g = np.sqrt((tail ** 2).mean() / (h ** 2).mean())
        x = x[:e].copy()
        x[e - cf:e] = (tail * (1 - w) + h * w * (1 + (g - 1) * (1 - w))) / np.sqrt((1 - w) ** 2 + w ** 2 + 2 * w * (1 - w) * max(corr, 0))
    else:
        x = x[:n].copy()
        f = n // 4
        x[-f:] *= np.linspace(1, 0, f) ** 2
    x /= np.abs(x).max() / 0.98
    x[:8] *= np.linspace(0, 1, 8)
    b, fs = mulaw(x), FS
    err = unlaw(b) - x
    if path.stem.startswith("m_"):
        b, fs = marimba(x, root)
    print("%-6s root %d %+.2f  decay %.2f/s  %5d frames  loop %5d (alike %.3f)  noise %.1f dB" % (
        path.stem, root, cents, rate, len(b), loop, corr, 10 * np.log10((err ** 2).mean() / (x ** 2).mean())))
    return b, loop, cents, rate, fs


def main():
    src, out = Path(sys.argv[1]), ["/* Made by tools/make_samples.py from the Versilian Community Sample Library (CC0, github.com/sgossner/VCSL).",
                                   " * mu-law; one channel, 22050 Hz (bowed breath: two, 16000 Hz). zone_t is in firmware/src/sample.h */"]
    total = 0
    for name, zones in ZONES.items():
        out.append("#ifndef NO_" + name)
        rows = []
        for f, root, hi, sec, looped in zones:
            b, loop, cents, rate, fs = note(src / (f + ".wav"), root, sec, looped)
            total += len(b)
            pcm = b.dtype == np.int16                       # (the marimba)
            out.append(pcm16(f, b) if pcm else
                       "static const uint8_t SMP_%s[%d] __attribute__((aligned(4))) =\n%s;" % (f, len(b) + 1, c_string(b)))
            step = round(65536 * fs / 44100 * 2 ** (-(cents) / 12))
            rows.append("    {SMP_%s, %d, %d, %d, %d, %d, %d, %s, 1}," % (f, len(b), loop, step, round(rate * 32 / 44100 * (1 << 20)),
                                                                        root, hi, "SMP_PCM16" if pcm else "SMP_MULAW"))
        out.append("static const zone_t ZONE_%s[%d] = {\n%s\n};\n#endif" % (name, len(rows), "\n".join(rows)))
    out.append("#ifndef NO_BOWED_BREATH")
    rows = []
    for name, root, hi, rec, rn, bar, bn, sec in BOWED:
        b, n, loop = bowed(src, name, root, rec, rn, bar, bn, sec)
        total += len(b)
        out.append("static const uint8_t SMP_%s[%d] __attribute__((aligned(4))) =\n%s;" % (name, len(b) + 1, c_string(b)))
        rows.append("    {SMP_%s, %d, %d, %d, 0, %d, %d, SMP_MULAW, 2}," % (name, n, loop, round(65536 * FB / 44100), root, hi))
    out.append("static const zone_t ZONE_BOWED_BREATH[%d] = {\n%s\n};\n#endif" % (len(rows), "\n".join(rows)))
    Path(__file__).resolve().parent.parent.joinpath("firmware/gen/samples.h").write_text("\n".join(out) + "\n")
    print(total, "bytes")


main()
