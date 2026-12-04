"""Original cinematic soundtrack for the Tesseract Equalizer promo (30 s, 48 kHz stereo).

Fully synthesised (no samples, no licensed music): drone, pad progression,
riser, impacts on the scene cuts, a soft pulse under the feature montage,
shimmer notes and whooshes, through an FFT-convolution reverb.

    python make_soundtrack.py out.wav
"""
import sys
import wave

import numpy as np

SR = 48000
DUR = 30.0
N = int(SR * DUR)
t = np.arange(N) / SR
rng = np.random.default_rng(7)

# Scene cuts (must match make_video.py)
TITLE_HIT = 4.25
FEATURES = 8.5
PLATFORMS = 21.5
END = 25.5
CUTS = [FEATURES + 3.25 * i for i in range(1, 4)]


def note(midi):
    return 440.0 * 2 ** ((midi - 69) / 12)


def env(start, attack, hold, release):
    e = np.zeros(N)
    a0, a1 = int(start * SR), int((start + attack) * SR)
    h1 = int((start + attack + hold) * SR)
    r1 = int((start + attack + hold + release) * SR)
    a1, h1, r1 = min(a1, N), min(h1, N), min(r1, N)
    if a1 > a0:
        e[a0:a1] = np.linspace(0, 1, a1 - a0) ** 2
    e[a1:h1] = 1
    if r1 > h1:
        e[h1:r1] = np.linspace(1, 0, r1 - h1) ** 2
    return e


def lowpass(x, cutoff):
    """One-pole low-pass applied in the frequency domain (same response, no Python loop)."""
    a = np.exp(-2 * np.pi * cutoff / SR)
    size = 1 << int(np.ceil(np.log2(len(x) * 2)))
    w = 2 * np.pi * np.fft.rfftfreq(size) # radians per sample
    H = (1 - a) / (1 - a * np.exp(-1j * w))
    return np.fft.irfft(np.fft.rfft(x, size) * H, size)[: len(x)]


def saw(freq, phase=0.0):
    p = (freq * t + phase) % 1.0
    return 2 * p - 1


def reverb(x, seconds=2.6, mix=0.35):
    n = int(seconds * SR)
    tail = rng.standard_normal((2, n)) * np.exp(-np.arange(n) / SR * (6.9 / seconds))
    tail[:, : int(0.012 * SR)] *= np.linspace(0, 1, int(0.012 * SR))
    out = []
    size = 1 << int(np.ceil(np.log2(x.shape[1] + n)))
    for c in range(2):
        X = np.fft.rfft(x[c], size)
        H = np.fft.rfft(tail[c] / np.sqrt(np.sum(tail[c] ** 2)), size)
        wet = np.fft.irfft(X * H, size)[: len(x[c])]
        out.append(x[c] * (1 - mix) + wet * mix * 2.2)
    return np.array(out)


L = np.zeros(N)
R = np.zeros(N)


def add(sig, pan=0.0, gain=1.0):
    global L, R
    L += sig * gain * np.sqrt(0.5 * (1 - pan))
    R += sig * gain * np.sqrt(0.5 * (1 + pan))


# --- Drone (A1 + E2), slowly opening
drone = (saw(note(33)) + saw(note(33) * 1.004, 0.3) + 0.6 * saw(note(40) * 0.998, 0.6)) / 2.6
drone = lowpass(drone, 380)
drone_env = env(0.0, 3.5, 22.0, 4.5) * (0.55 + 0.45 * np.clip((t - 4.25) / 3.0, 0, 1))
add(drone * drone_env, -0.15, 0.22)
add(np.roll(drone, 900) * drone_env, 0.15, 0.22)

# --- Pad chords: Am - F - C - G - Am (sine stacks, slow attack, detuned)
chords = [(0.0, [57, 60, 64, 69]), (8.5, [53, 57, 60, 65]), (14.9, [48, 55, 60, 64]),
          (21.5, [55, 59, 62, 67]), (25.5, [57, 60, 64, 69, 76])]
for i, (start, notes) in enumerate(chords):
    end = chords[i + 1][0] if i + 1 < len(chords) else DUR
    e = env(start, 1.6, max(0.1, end - start - 1.2), 2.4)
    pad = np.zeros(N)
    for k, m in enumerate(notes):
        f = note(m)
        pad += np.sin(2 * np.pi * f * t + k) + 0.35 * np.sin(2 * np.pi * f * 1.003 * t)
        pad += 0.18 * np.sin(2 * np.pi * f * 2 * t)
    add(pad * e / len(notes), -0.35, 0.10)
    add(np.roll(pad, 1400) * e / len(notes), 0.35, 0.10)

# --- Riser into the title hit
rise = (t > 2.4) & (t < TITLE_HIT)
x = np.clip((t - 2.4) / (TITLE_HIT - 2.4), 0, 1)
noise = rng.standard_normal(N)
riser = noise * x ** 3 * rise
riser = riser - lowpass(riser, 200 + 2500 * 0.5)  # high-passed hiss
sweep = np.sin(2 * np.pi * np.cumsum(220 + 660 * x ** 2) / SR) * x ** 2 * rise
add(riser, 0.0, 0.12)
add(sweep, 0.0, 0.05)


# --- Impacts (sub drop + filtered noise burst)
def impact(at, size=1.0):
    d = np.clip(t - at, 0, None)
    on = t >= at
    sub = np.sin(2 * np.pi * np.cumsum(np.where(on, 32 + 70 * np.exp(-d * 9), 0)) / SR)
    sub *= np.exp(-d * 2.2) * on
    burst = lowpass(rng.standard_normal(N) * np.exp(-d * 14) * on, 900)
    add(sub, 0.0, 0.85 * size)
    add(burst, -0.2, 0.9 * size)
    add(np.roll(burst, 600), 0.2, 0.9 * size)


impact(TITLE_HIT, 1.0)
impact(FEATURES, 0.55)
impact(PLATFORMS, 0.55)
impact(END, 1.0)

# --- Soft pulse (120 bpm) under the montage and platforms
for beat in np.arange(FEATURES, END, 0.5):
    d = np.clip(t - beat, 0, None)
    on = (t >= beat) & (t < beat + 0.35)
    kick = np.sin(2 * np.pi * np.cumsum(np.where(on, 45 + 90 * np.exp(-d * 30), 0)) / SR) * np.exp(-d * 11) * on
    add(kick, 0.0, 0.28)

# --- Shimmer notes (A minor pentatonic), on the off-beats
scale = [69, 72, 74, 76, 79, 81, 84]
for i, beat in enumerate(np.arange(FEATURES + 0.25, END + 3.0, 0.5)):
    m = scale[(i * 3) % len(scale)] + (12 if i % 8 == 7 else 0)
    d = np.clip(t - beat, 0, None)
    on = t >= beat
    tone = (np.sin(2 * np.pi * note(m) * d) + 0.3 * np.sin(2 * np.pi * note(m) * 2.01 * d)) * np.exp(-d * 3.2) * on
    add(tone, 0.5 if i % 2 else -0.5, 0.05)

# --- Whooshes on the feature cuts
for at in CUTS:
    d = t - (at - 0.35)
    w = np.exp(-((d - 0.35) / 0.16) ** 2)
    hiss = rng.standard_normal(N) * w
    hiss = lowpass(hiss, 3500) - lowpass(hiss, 500)
    add(hiss, -0.4, 0.5)
    add(np.roll(hiss, 2400), 0.4, 0.5)

# --- Master: reverb, gentle saturation, fade, normalise
mix = reverb(np.array([L, R]), 2.8, 0.30)
fade = np.clip((DUR - t) / 1.6, 0, 1) * np.clip(t / 0.15, 0, 1)
mix *= fade
mix = np.tanh(mix * 1.4) / np.tanh(1.4)
mix /= np.max(np.abs(mix)) / 0.89  # -1 dBFS
pcm = (mix.T * 32767).astype(np.int16)

with wave.open(sys.argv[1] if len(sys.argv) > 1 else "soundtrack.wav", "wb") as w:
    w.setnchannels(2)
    w.setsampwidth(2)
    w.setframerate(SR)
    w.writeframes(pcm.tobytes())
print("ok")
