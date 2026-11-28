#!/usr/bin/env python3
"""Compare two 48 kHz stereo WAV recordings (our HLE vs a Project64 reference).

Usage: audio_compare.py reference.wav ours.wav

Prints the aligned lag, level, per-band balance and tempo estimate. The
alignment uses a 12-bin chroma fingerprint so different engine gain/filters do
not prevent matching the same music passage.
"""

import sys
import wave

import numpy as np

RATE = 48000
N = 4096
H = 1024
BANDS = [(0, 150), (150, 300), (300, 1000), (1000, 3000), (3000, 6000), (6000, 12000), (12000, 20000)]


def load(path):
    with wave.open(path, "rb") as w:
        rate = w.getframerate()
        channels = w.getnchannels()
        raw = w.readframes(w.getnframes())
    x = np.frombuffer(raw, dtype="<i2").astype(np.float32) / 32768.0
    x = x.reshape(-1, channels).mean(1)
    if rate != RATE:
        # Linear resample to 48 kHz for comparison.
        t = np.arange(int(len(x) * RATE / rate)) * (rate / RATE)
        x = np.interp(t, np.arange(len(x)), x).astype(np.float32)
    return x


def stft(x):
    if len(x) < N:
        x = np.pad(x, (0, N - len(x)))
    frames = np.lib.stride_tricks.sliding_window_view(x, N)[::H]
    win = np.hanning(N).astype(np.float32)
    return np.abs(np.fft.rfft(frames * win, axis=1)).astype(np.float32)


def chroma(spec):
    freqs = np.fft.rfftfreq(N, 1 / RATE)
    mask = (freqs >= 65) & (freqs <= 2000)
    f = freqs[mask]
    pc = np.mod(np.round(69 + 12 * np.log2(f / 440.0)).astype(int), 12)
    c = np.zeros((spec.shape[0], 12), np.float32)
    for k in range(12):
        c[:, k] = spec[:, mask][:, pc == k].sum(1)
    c /= np.linalg.norm(c, axis=1, keepdims=True) + 1e-9
    return c.T


def align(a_spec, b_spec):
    a, b = chroma(a_spec), chroma(b_spec)
    na, nb = a.shape[1], b.shape[1]
    n = 1 << (na + nb - 1).bit_length()
    num = np.zeros(n)
    for k in range(12):
        num += np.fft.irfft(np.fft.rfft(a[k], n) * np.conj(np.fft.rfft(b[k], n)), n)
    lags = np.arange(-(nb - 1), na)
    seq = np.concatenate([num[n - (nb - 1):n], num[:na]]) if nb > 1 else num[:na]
    overlap = np.maximum(np.minimum(na, lags + nb) - np.maximum(0, lags), 1)
    corr = seq / overlap
    # Ignore lags with less than 5 s of overlap: a high correlation over a
    # couple of frames is an edge artifact, not a shared passage.
    min_overlap = int(20 * RATE / H)
    valid = overlap >= min_overlap
    if valid.any():
        idx = np.nonzero(valid)[0]
        order = idx[np.argsort(corr[idx])[-5:][::-1]]
        for j in order:
            print(f"  candidate lag {lags[j] * H / RATE:+.2f}s overlap {overlap[j] * H / RATE:.1f}s corr {corr[j]:.3f}")
        i = int(order[0])
    else:
        i = int(np.argmax(corr))
    return int(lags[i]), float(corr[i])


def bands(x):
    spec = stft(x)
    power = (spec ** 2).mean(0)
    freqs = np.fft.rfftfreq(N, 1 / RATE)
    total = power.sum() + 1e-12
    out = []
    for lo, hi in BANDS:
        out.append(float(power[(freqs >= lo) & (freqs < hi)].sum() / total))
    return out


def tempo(x):
    spec = stft(x)
    flux = np.maximum(0, np.diff(spec, axis=0)).sum(1)
    flux -= flux.mean()
    ac = np.correlate(flux, flux, "full")[len(flux) - 1:]
    ac /= ac[0] + 1e-9
    frame_rate = RATE / H
    lo = int(frame_rate * 60 / 200)
    hi = int(frame_rate * 60 / 50)
    lag = lo + int(np.argmax(ac[lo:hi]))
    return 60.0 * frame_rate / lag, float(ac[lag])


def main():
    if len(sys.argv) != 3:
        print(__doc__)
        return 1
    a, b = load(sys.argv[1]), load(sys.argv[2])
    sa, sb = stft(a), stft(b)
    lag_frames, score = align(sa, sb)
    print(f"chroma match {score:.3f} at lag {lag_frames * H / RATE:+.3f} s")
    print(f"lengths {len(a) / RATE:.2f}s / {len(b) / RATE:.2f}s")
    # Align the waveforms at the frame lag.
    if lag_frames >= 0:
        aa, bb = a[lag_frames * H:], b
    else:
        aa, bb = a, b[-lag_frames * H:]
    n = min(len(aa), len(bb))
    aa, bb = aa[:n], bb[:n]
    if n == 0:
        print("no overlap")
        return 1
    rms_a, rms_b = float(np.sqrt((aa * aa).mean())), float(np.sqrt((bb * bb).mean()))
    peak_a, peak_b = float(np.abs(aa).max()), float(np.abs(bb).max())
    print(f"rms  ref {rms_a:.5f}  ours {rms_b:.5f}  ratio {rms_b / (rms_a + 1e-12):.3f} ({20 * np.log10(rms_b / (rms_a + 1e-12)):+.1f} dB)")
    print(f"peak ref {peak_a:.3f}  ours {peak_b:.3f}")
    for name, x in (("ref ", aa), ("ours", bb)):
        pct = bands(x)
        print(name, "bands%", " ".join(f"{100 * p:5.1f}" for p in pct))
    t_a, c_a = tempo(aa)
    t_b, c_b = tempo(bb)
    print(f"tempo ref {t_a:.2f} BPM (ac {c_a:.3f})  ours {t_b:.2f} BPM (ac {c_b:.3f})")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
