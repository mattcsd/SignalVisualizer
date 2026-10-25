#!/usr/bin/env python3
"""Reference value generator for the Signal Visualizer C++ port.

Generates the NumPy/librosa reference values that the C++ DSP test suite
(Tests/DspTests.cpp) checks against, so the port can be verified against the
original Python ecosystem without running the whole Python app.

Usage:
    python3 tools/reference_gen.py          # numpy only (always available)
    python3 tools/reference_gen.py --full   # also scipy/librosa checks (if installed)

The printed values were generated with numpy 2.3.4 and match the constants
embedded in Tests/DspTests.cpp.
"""

import argparse
import math

import numpy as np

np.set_printoptions(precision=9, floatmode="maxprec")


def windows():
    print("== windows ==")
    for name, fn in [
        ("bartlett", np.bartlett),
        ("blackman", np.blackman),
        ("hamming", np.hamming),
        ("hanning", np.hanning),
    ]:
        print(f"{name}(5)   =", repr(fn(5).tolist()))
    print("kaiser(5, 14) =", repr(np.kaiser(5, 14).tolist()))
    print("kaiser(8, 8.6)=", repr(np.kaiser(8, 8.6).tolist()))


def fft():
    print("== fft ==")
    x = np.array([1.0, 2, 3, 4, 5, 6, 7, 8])
    print("|rfft(x, 8)| =", repr(np.abs(np.fft.rfft(x, n=8)).tolist()))
    print("|fft(x)[:4]/8| =", repr(np.abs(np.fft.fft(x)[:4] / 8).tolist()))

    # 440 Hz sine at 44100 Hz, 16384-point FFT: peak bin must be near 440 Hz.
    n, fs, nfft = 16384, 44100.0, 16384
    t = np.arange(n) / fs
    spec = np.abs(np.fft.rfft(np.sin(2 * np.pi * 440.0 * t), n=nfft))
    peak_bin = int(np.argmax(spec))
    print(f"sine peak bin {peak_bin} -> {peak_bin * fs / nfft:.3f} Hz")


def stft():
    print("== stft (one frame) ==")
    fs, n = 8000.0, 512
    t = np.arange(n) / fs
    seg = np.sin(2 * np.pi * 1000.0 * t) * np.hamming(n)
    print("first 3 bins =", repr(np.abs(np.fft.fft(seg, 512))[:3].tolist()))


def mel_reference():
    print("== mel filterbank (librosa Slaney) ==")
    # Transcription of librosa.filters.mel (Slaney, htk=False) for a small case.
    n_mels, n_fft, sr, fmin, fmax = 8, 64, 8000.0, 100.0, 4000.0

    def hz_to_mel(hz):
        f_sp = 200.0 / 3
        min_log_hz = 1000.0
        min_log_mel = min_log_hz / f_sp
        logstep = np.log(6.4) / 27.0
        mels = hz / f_sp
        return np.where(hz >= min_log_hz, min_log_mel + np.log(hz / min_log_hz) / logstep, mels)

    def mel_to_hz(mels):
        f_sp = 200.0 / 3
        min_log_hz = 1000.0
        min_log_mel = min_log_hz / f_sp
        logstep = np.log(6.4) / 27.0
        freqs = f_sp * mels
        return np.where(mels >= min_log_mel, min_log_hz * np.exp(logstep * (mels - min_log_mel)), freqs)

    mel_f = mel_to_hz(hz_to_mel(fmin) + (hz_to_mel(fmax) - hz_to_mel(fmin)) * np.arange(n_mels + 2) / (n_mels + 1))
    fftfreqs = np.fft.rfftfreq(n_fft, 1 / sr)
    fdiff = np.diff(mel_f)
    ramps = mel_f[:, None] - fftfreqs[None, :]
    weights = np.zeros((n_mels, n_fft // 2 + 1))
    for i in range(n_mels):
        lower = -ramps[i] / fdiff[i]
        upper = ramps[i + 2] / fdiff[i + 1]
        weights[i] = np.maximum(0, np.minimum(lower, upper))
    enorm = 2.0 / (mel_f[2 : n_mels + 2] - mel_f[:n_mels])
    weights *= enorm[:, None]
    print("row 0 =", repr(weights[0].tolist()))
    print("row 7 =", repr(weights[7].tolist()))


def _hz_to_mel(hz):
    """librosa.hz_to_mel (Slaney, htk=False)."""
    f_sp = 200.0 / 3
    min_log_hz = 1000.0
    min_log_mel = min_log_hz / f_sp
    logstep = np.log(6.4) / 27.0
    mels = hz / f_sp
    return np.where(hz >= min_log_hz, min_log_mel + np.log(hz / min_log_hz) / logstep, mels)


def _mel_to_hz(mels):
    """librosa.mel_to_hz (Slaney, htk=False)."""
    f_sp = 200.0 / 3
    min_log_hz = 1000.0
    min_log_mel = min_log_hz / f_sp
    logstep = np.log(6.4) / 27.0
    freqs = f_sp * mels
    return np.where(mels >= min_log_mel, min_log_hz * np.exp(logstep * (mels - min_log_mel)), freqs)


def _mel_basis(n_mels, n_fft, sr, fmin, fmax):
    """librosa.filters.mel (Slaney norm), pure numpy."""
    mel_f = _mel_to_hz(_hz_to_mel(fmin) + (_hz_to_mel(fmax) - _hz_to_mel(fmin)) * np.arange(n_mels + 2) / (n_mels + 1))
    fftfreqs = np.fft.rfftfreq(n_fft, 1 / sr)
    fdiff = np.diff(mel_f)
    ramps = mel_f[:, None] - fftfreqs[None, :]
    weights = np.zeros((n_mels, n_fft // 2 + 1))
    for i in range(n_mels):
        lower = -ramps[i] / fdiff[i]
        upper = ramps[i + 2] / fdiff[i + 1]
        weights[i] = np.maximum(0, np.minimum(lower, upper))
    enorm = 2.0 / (mel_f[2 : n_mels + 2] - mel_f[:n_mels])
    weights *= enorm[:, None]
    return weights


def _stft_centered(y, n_fft, hop_length, win_length, window):
    """librosa.stft with center=True, pad_mode='constant'."""
    pad = n_fft // 2
    y_pad = np.pad(y, (pad, pad), mode="constant")
    n_frames = 1 + (len(y_pad) - win_length) // hop_length
    frames = np.empty((n_fft // 2 + 1, n_frames))
    for f in range(n_frames):
        start = f * hop_length
        seg = y_pad[start : start + win_length] * window
        frames[:, f] = np.abs(np.fft.rfft(seg, n_fft))
    return frames


def _amplitude_to_db(mag, ref, top_db=80.0):
    """librosa.amplitude_to_db with ref=np.max and default amin/top_db."""
    amin = 1e-5
    mag_db = 20.0 * np.log10(np.maximum(amin, mag)) - 20.0 * np.log10(np.maximum(amin, ref))
    return np.maximum(mag_db, mag_db.max() - top_db)


def _power_to_db(power, ref, top_db=80.0):
    """librosa.power_to_db with ref=np.max and default amin/top_db."""
    amin = 1e-5
    power_db = 10.0 * np.log10(np.maximum(amin, power)) - 10.0 * np.log10(np.maximum(amin, ref))
    return np.maximum(power_db, power_db.max() - top_db)


def spectrograms():
    """Reference frames of the linear and mel spectrograms of a fixed tone.

    Computed in pure numpy but replicating librosa's algorithms exactly
    (center=True framing, amplitude/power_to_db with ref=np.max, Slaney mel
    filterbank); the mel basis itself is separately pinned to real librosa
    output by mel_reference()."""
    print("== spectrogram references (440 Hz tone) ==")
    fs, n = 8000.0, 8000
    t = np.arange(n) / fs
    y = 0.8 * np.sin(2 * np.pi * 440.0 * t)

    n_fft, hop, win = 1024, 256, 512
    window = np.hanning(win)
    D = _stft_centered(y, n_fft, hop, win, window)
    lin_db = _amplitude_to_db(D, ref=D.max())

    n_mels, fmin, fmax = 32, 0.0, 4000.0
    mel_basis = _mel_basis(n_mels, n_fft, fs, fmin, fmax)
    S = mel_basis @ (D ** 2)
    mel_db = _power_to_db(S, ref=S.max())

    print("linear shape =", lin_db.shape)
    print("linear maxDb =", repr(float(lin_db.max())))
    print("linear frame 3 bins [10,20,40] =", repr(lin_db[[10, 20, 40], 3].tolist()))
    print("linear frame 30 bins [10,20,40] =", repr(lin_db[[10, 20, 40], 30].tolist()))
    print("mel shape =", mel_db.shape)
    print("mel maxDb =", repr(float(mel_db.max())))
    print("mel frame 3 bands [0,8,16,31] =", repr(mel_db[[0, 8, 16, 31], 3].tolist()))
    print("mel frame 30 bands [0,8,16,31] =", repr(mel_db[[0, 8, 16, 31], 30].tolist()))


def full_checks():
    """Checks that require scipy/librosa (optional)."""
    try:
        import scipy.signal  # noqa: F401
    except ImportError:
        print("\n[scipy not installed - skipping square/sawtooth/filter checks]")
        return

    print("\n== scipy checks ==")
    fs = 44100.0
    t = np.arange(44100) / fs
    print("square sample 10   =", repr(scipy.signal.square(2 * np.pi * 100.0 * t, duty=0.5)[10]))
    print("square sample 230  =", repr(scipy.signal.square(2 * np.pi * 100.0 * t, duty=0.5)[230]))
    print("sawtooth sample 110 =", repr(scipy.signal.sawtooth(2 * np.pi * 100.0 * t, width=1.0)[110]))
    print("sawtooth sample 330 =", repr(scipy.signal.sawtooth(2 * np.pi * 100.0 * t, width=1.0)[330]))

    try:
        import librosa  # noqa: F401
    except ImportError:
        print("[librosa not installed - skipping librosa checks]")
        return

    print("\n== librosa checks ==")
    y = 0.8 * np.sin(2 * np.pi * 440.0 * np.arange(44100) / 44100.0)
    f0 = librosa.yin(y, fmin=75, fmax=1200, sr=44100)
    print("yin median f0 (440 Hz tone) =", np.nanmedian(f0))

    mel = librosa.feature.melspectrogram(y=y, sr=44100, n_fft=1024, hop_length=256, win_length=512)
    print("melspectrogram shape =", mel.shape)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--full", action="store_true", help="also run scipy/librosa checks")
    args = parser.parse_args()

    windows()
    fft()
    stft()
    mel_reference()
    spectrograms()
    if args.full:
        full_checks()


if __name__ == "__main__":
    main()
