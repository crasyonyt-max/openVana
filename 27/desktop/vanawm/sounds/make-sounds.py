#!/usr/bin/env python3
"""openVana 27 desktop sounds, synthesised from scratch (no samples):
startup.wav - synthwave chord swell with an arpeggio and echo
notify.wav  - short two-note neon blip
Run:  python3 make-sounds.py   (needs numpy)"""
import wave, numpy as np

SR = 44100

def saw(f, t, detune=(0.0,)):
    out = np.zeros_like(t)
    for d in detune:
        ph = (f * (1 + d) * t) % 1.0
        out += 2 * ph - 1
    return out / len(detune)

def lowpass(x, cutoff):
    # one-pole low-pass, cutoff may be an array (filter sweep)
    cutoff = np.broadcast_to(cutoff, x.shape)
    a = 1 - np.exp(-2 * np.pi * cutoff / SR)
    y = np.empty_like(x); acc = 0.0
    for i in range(len(x)):
        acc += a[i] * (x[i] - acc); y[i] = acc
    return y

def echo(x, delay, fb, n=5):
    d = int(delay * SR); y = x.copy()
    for k in range(1, n + 1):
        y[d * k:] += x[:len(x) - d * k] * fb ** k
    return y

def note(m): return 440 * 2 ** ((m - 69) / 12)

def save(name, l, r):
    st = np.stack([l, r], 1)
    st = st / np.max(np.abs(st)) * 0.85
    with wave.open(name, 'wb') as w:
        w.setnchannels(2); w.setsampwidth(2); w.setframerate(SR)
        w.writeframes((st * 32767).astype('<i2').tobytes())

def startup():
    dur = 3.6; t = np.arange(int(SR * dur)) / SR
    env = np.minimum(t / 0.9, 1) * np.exp(-np.maximum(t - 1.6, 0) * 1.6)
    pad = sum(saw(note(m), t, (-0.006, 0, 0.007)) for m in (57, 60, 64, 67, 71))   # Am9 swell
    pad = lowpass(pad * env, 300 + 2600 * np.minimum(t / 1.4, 1))
    bass = np.sin(2 * np.pi * note(45) * t) * np.exp(-t * 1.2) * 0.9
    arp = np.zeros_like(t)
    for i, m in enumerate((69, 72, 76, 79, 81, 84, 88)):                          # rising arpeggio
        s = int((0.25 + i * 0.14) * SR); n = int(0.5 * SR); tt = np.arange(n) / SR
        tone = saw(note(m), tt, (-0.003, 0.004)) * np.exp(-tt * 7)
        arp[s:s + n] += tone[:len(arp) - s]
    arp = lowpass(arp, 3500)
    l = pad * 0.55 + bass * 0.5 + echo(arp, 0.21, 0.45) * 0.5
    r = pad * 0.55 + bass * 0.5 + echo(np.roll(arp, int(0.012 * SR)), 0.27, 0.45) * 0.5
    fade = np.minimum((dur - t) / 0.5, 1)
    save('startup.wav', l * fade, r * fade)

def notify():
    dur = 0.45; t = np.arange(int(SR * dur)) / SR; x = np.zeros_like(t)
    for start, m in ((0.0, 81), (0.08, 88)):
        s = int(start * SR); tt = t[: len(t) - s]
        x[s:] += (np.sin(2 * np.pi * note(m) * tt) + 0.3 * saw(note(m), tt)) * np.exp(-tt * 14)
    x = echo(x, 0.09, 0.3, 3)
    save('notify.wav', x, np.roll(x, int(0.006 * SR)))

startup(); notify()
