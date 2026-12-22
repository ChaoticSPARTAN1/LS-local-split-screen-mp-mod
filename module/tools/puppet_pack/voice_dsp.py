"""Sound files of the game and the voice editing that makes the Saria puppet's voice (saria_voice.py).

Numpy only (the kit's builder Python has numpy and zstandard, nothing else), so every player's pack
tool makes the same clips from their own game files.

Containers:
  BARS v1.2   'BARS', size, BOM, 0x0102, count; count CRC32s of the names (sorted); count pairs
              (AMTA offset, BWAV offset); u32 0; the AMTAs (4-aligned); the BWAVs (0x40-aligned).
  AMTA v5     0x4C bytes then the name: +0x28 CRC32 of the name, +0x2C kind (2 in the file, 3 a
              stream with a prefetch), +0x38 four floats: peak, RMS, loudness, loudness.
  BWAV        'BWAV', BOM, 1, CRC32 of the samples, prefetch flag, channels; per channel 0x4C bytes
              (codec 1 = DSP-ADPCM, pan, rate, samples, prefetch samples, 16 coefficients, sample
              offsets, 1, -1, 0, predictor/scale, history); the samples at 0x80.
Every sound of the game is DSP-ADPCM; the clips made here are too (mono, 48 kHz, in the BARS).

Voice editing: F0 (YIN), pitch marks, TD-PSOLA (time and pitch, formants kept), envelope transfer,
FFT equaliser, fades, loudness.
"""
import struct
import zlib

import numpy as np

RATE = 48000

# ============================================================================ containers


class SoundFormatError(ValueError):
    pass


def bars_entries(d):
    """[(name, amta bytes, bwav bytes)] of a BARS file."""
    if d[:4] != b"BARS":
        raise SoundFormatError("not a BARS file")
    cnt = struct.unpack_from("<I", d, 12)[0]
    pairs = struct.unpack_from(f"<{2 * cnt}I", d, 16 + 4 * cnt)
    out = []
    for i in range(cnt):
        a, b = pairs[2 * i], pairs[2 * i + 1]
        asz = struct.unpack_from("<I", d, a + 8)[0]
        amta = bytes(d[a:a + asz])
        out.append((amta_name(amta), amta, bytes(d[b:b + bwav_size(d, b)])))
    return out


def amta_name(amta):
    return bytes(amta[0x4C:]).split(b"\0")[0].decode("utf-8", "replace")


def _align(n, a):
    return (n + a - 1) // a * a


def amta_build(name, peak, rms, loudness):
    """An AMTA v5 block for a sound kept whole in the BARS (kind 2), as the game's own inline voice
    clips have it (Vo_PlChild_WakeUp_01)."""
    nb = name.encode() + b"\0"
    size = _align(0x4C + len(nb), 4)
    b = bytearray(size)
    b[0:8] = b"AMTA\xff\xfe\x00\x05"
    struct.pack_into("<IIII", b, 8, size, 0, 0x34, 0)
    struct.pack_into("<II", b, 0x24, 0x28, zlib.crc32(name.encode()))
    struct.pack_into("<I", b, 0x2C, 2)
    b[0x30:0x34] = b"\x01\x01\x00\x04"
    struct.pack_into("<I", b, 0x34, 0x4F)
    struct.pack_into("<4f", b, 0x38, peak, rms, loudness, loudness)
    b[0x4C:0x4C + len(nb)] = nb
    return bytes(b)


def bars_build(entries):
    """BARS bytes of [(name, amta bytes, bwav bytes)], ordered by the CRC32 of the names."""
    ents = sorted(entries, key=lambda e: zlib.crc32(e[0].encode()))
    hashes = [zlib.crc32(e[0].encode()) for e in ents]
    if len(set(hashes)) != len(hashes):
        raise SoundFormatError("two names with the same CRC32")
    cnt = len(ents)
    pos = 16 + 12 * cnt + 4
    amta_offs = []
    for _, amta, _ in ents:
        amta_offs.append(pos)
        pos = _align(pos + len(amta), 4)
    pos = _align(pos, 0x40)
    bwav_offs = []
    for _, _, bw in ents:
        bwav_offs.append(pos)
        pos = _align(pos + len(bw), 0x40)
    end = bwav_offs[-1] + len(ents[-1][2]) if ents else pos
    out = bytearray(end)
    struct.pack_into("<4sIHHI", out, 0, b"BARS", end, 0xFEFF, 0x0102, cnt)
    struct.pack_into(f"<{cnt}I", out, 16, *hashes)
    for i in range(cnt):
        struct.pack_into("<II", out, 16 + 4 * cnt + 8 * i, amta_offs[i], bwav_offs[i])
    for i, (_, amta, bw) in enumerate(ents):
        out[amta_offs[i]:amta_offs[i] + len(amta)] = amta
        out[bwav_offs[i]:bwav_offs[i] + len(bw)] = bw
    return bytes(out)


def _bwav_channels(d, off):
    mag, _bom, _ver, _crc, prefetch, nch = struct.unpack_from("<4sHHIHH", d, off)
    if mag != b"BWAV":
        raise SoundFormatError("not a BWAV")
    chans = []
    for c in range(nch):
        p = off + 0x10 + 0x4C * c
        codec, _pan, rate, n_full, n_pre = struct.unpack_from("<HHIII", d, p)
        coefs = struct.unpack_from("<16h", d, p + 0x10)
        s_off, s_off_pre = struct.unpack_from("<II", d, p + 0x30)
        _ps, h1, h2 = struct.unpack_from("<Hhh", d, p + 0x44)
        n = n_pre if prefetch else n_full
        chans.append(dict(codec=codec, rate=rate, n=n, coefs=coefs, off=s_off_pre if prefetch else s_off,
                          h1=h1, h2=h2))
    return prefetch, chans


def bwav_size(d, off=0):
    _, chans = _bwav_channels(d, off)
    return max(c["off"] + ((c["n"] + 13) // 14 * 8 if c["codec"] == 1 else 2 * c["n"]) for c in chans)


def bwav_decode(d, off=0):
    """(rate, float32 [n]) of the first channel of a BWAV (the prefetch part if it has one)."""
    _, chans = _bwav_channels(d, off)
    c = chans[0]
    so = off + c["off"]
    if c["codec"] == 1:
        pcm = dsp_decode(bytes(d[so:so + (c["n"] + 13) // 14 * 8]), c["n"], c["coefs"], c["h1"], c["h2"])
    elif c["codec"] == 0:
        pcm = np.frombuffer(bytes(d[so:so + 2 * c["n"]]), "<i2")
    else:
        raise SoundFormatError(f"codec {c['codec']} is not read here")
    return c["rate"], pcm.astype(np.float32) / 32768.0


def bwav_build(pcm16, coefs, adpcm, rate=RATE):
    """A whole (non-prefetch) mono DSP-ADPCM BWAV."""
    n = len(pcm16)
    hdr = bytearray(0x80)
    struct.pack_into("<4sHHIHH", hdr, 0, b"BWAV", 0xFEFF, 1, zlib.crc32(adpcm), 0, 1)
    p = 0x10
    struct.pack_into("<HHIII", hdr, p, 1, 2, rate, n, n)
    struct.pack_into("<16h", hdr, p + 0x10, *coefs)
    struct.pack_into("<IIIiI", hdr, p + 0x30, 0x80, 0x80, 1, -1, 0)
    struct.pack_into("<Hhh", hdr, p + 0x44, adpcm[0] if adpcm else 0, 0, 0)
    return bytes(hdr) + adpcm


# ============================================================================ DSP-ADPCM


def dsp_decode(buf, n, coefs, h1=0, h2=0):
    c = [(coefs[2 * i], coefs[2 * i + 1]) for i in range(8)]
    out = np.empty(n, np.int16)
    i = 0
    for f in range((n + 13) // 14):
        hdr = buf[f * 8]
        scale = 1 << (hdr & 0xF)
        c1, c2 = c[hdr >> 4]
        for k in range(14):
            if i >= n:
                break
            byte = buf[f * 8 + 1 + (k >> 1)]
            nib = (byte >> 4) if k % 2 == 0 else (byte & 0xF)
            if nib >= 8:
                nib -= 16
            s = (((nib * scale) << 11) + 1024 + c1 * h1 + c2 * h2) >> 11
            s = -32768 if s < -32768 else (32767 if s > 32767 else s)
            out[i] = s
            h2, h1 = h1, s
            i += 1
    return out


def dsp_coefs(x):
    """Eight 2nd-order predictors (s16, 11 fractional bits) for the int16 signal x: the per-frame
    least-squares predictors of the louder frames, clustered (k-means) to eight."""
    x = x.astype(np.float64)
    nf = len(x) // 14
    vecs, wts = [], []
    for f in range(nf):
        s = f * 14
        if s < 2:
            continue
        y = x[s:s + 14]
        a = np.stack([x[s - 1:s + 13], x[s - 2:s + 12]], 1)
        e = float((y * y).sum())
        if e < 14 * 64.0:
            continue
        sol, *_ = np.linalg.lstsq(a, y, rcond=None)
        a1, a2 = float(np.clip(sol[0], -1.99, 1.99)), float(np.clip(sol[1], -0.99, 0.99))
        vecs.append((a1, a2))
        wts.append(np.log1p(e))
    base = [(0.0, 0.0), (1.0, 0.0), (1.8, -0.82), (1.95, -0.96), (1.5, -0.6), (0.9, -0.3), (1.2, -0.4), (0.5, 0.0)]
    if len(vecs) >= 8:
        v = np.array(vecs)
        w = np.array(wts)
        cent = np.array(base)
        for _ in range(25):
            d = ((v[:, None, :] - cent[None]) ** 2).sum(2)
            lab = d.argmin(1)
            for k in range(8):
                m = lab == k
                if m.any():
                    cent[k] = (v[m] * w[m, None]).sum(0) / w[m].sum()
        pairs = [tuple(c) for c in cent]
    else:
        pairs = base
    out = []
    for a1, a2 in pairs:
        out += [int(np.clip(round(a1 * 2048), -32768, 32767)), int(np.clip(round(a2 * 2048), -32768, 32767))]
    return out


def dsp_encode(pcm16, coefs):
    """DSP-ADPCM bytes of int16 samples: for each 14-sample frame every predictor and scale is tried
    on the decoder's own history, the least squared error wins."""
    x = np.asarray(pcm16, np.int64)
    n = len(x)
    nf = (n + 13) // 14
    xp = np.zeros(nf * 14, np.int64)
    xp[:n] = x
    c = np.array(coefs, np.int64).reshape(8, 2)
    scales = np.arange(13)
    C1 = np.repeat(c[:, 0], 13)
    C2 = np.repeat(c[:, 1], 13)
    SC = np.tile(scales, 8)
    MUL = (1 << SC).astype(np.int64)
    idx_ps = (np.repeat(np.arange(8), 13) << 4) | SC
    out = bytearray(nf * 8)
    h1 = h2 = 0
    for f in range(nf):
        y = xp[f * 14:f * 14 + 14]
        H1 = np.full(104, h1, np.int64)
        H2 = np.full(104, h2, np.int64)
        err = np.zeros(104, np.int64)
        nibs = np.zeros((104, 14), np.int64)
        for k in range(14):
            pred = C1 * H1 + C2 * H2
            # nib = round((y*2048 - pred - 1024) / (scale*2048)) with the decoder's own rounding
            num = (y[k] << 11) - pred - 1024
            den = MUL << 11
            nib = np.floor_divide(num + (den >> 1), den)
            nib = np.clip(nib, -8, 7)
            s = ((nib * MUL << 11) + 1024 + pred) >> 11
            s = np.clip(s, -32768, 32767)
            d = s - y[k]
            err += d * d
            nibs[:, k] = nib
            H2, H1 = H1, s
        best = int(err.argmin())
        out[f * 8] = int(idx_ps[best])
        nb = nibs[best] & 0xF
        for k in range(7):
            out[f * 8 + 1 + k] = int((nb[2 * k] << 4) | nb[2 * k + 1])
        h1, h2 = int(H1[best]), int(H2[best])
    return bytes(out)


def dsp_encode_fast(pcm16, coefs):
    """DSP-ADPCM bytes, quicker: per frame the two predictors with the least error on the clean signal
    and the two smallest scales that hold it are tried on the decoder's own history (pure integer
    loop), the least squared error wins. About ten times faster than dsp_encode, near its quality."""
    x = np.asarray(pcm16, np.int64)
    n = len(x)
    nf = (n + 13) // 14
    xp = np.zeros(nf * 14 + 2, np.int64)
    xp[2:n + 2] = x
    c = np.array(coefs, np.int64).reshape(8, 2)
    cur = xp[2:].reshape(nf, 14)
    p1 = xp[1:-1].reshape(nf, 14)
    p2 = xp[:-2].reshape(nf, 14)
    res = cur[None] * 2048 - (c[:, 0, None, None] * p1[None] + c[:, 1, None, None] * p2[None])
    err = (res.astype(np.float64) ** 2).sum(2)          # [8, nf]
    order = np.argsort(err, 0)[:2].T                      # two best predictors per frame
    peak = np.abs(res).max(2) / 2048.0                    # [8, nf]
    xs = [int(v) for v in xp[2:]]
    cl = [(int(a), int(b)) for a, b in c]
    out = bytearray(nf * 8)
    h1 = h2 = 0
    for f in range(nf):
        y = xs[f * 14:f * 14 + 14]
        best = None
        for ci in order[f]:
            ci = int(ci)
            c1, c2 = cl[ci]
            s0 = 0
            pk = float(peak[ci, f])
            while s0 < 12 and pk > 7 * (1 << s0):
                s0 += 1
            for sc in (s0, s0 + 1) if s0 < 12 else (s0,):
                mul = 1 << sc
                den = mul << 11
                a1, a2 = h1, h2
                e = 0
                nb = []
                for v in y:
                    pred = c1 * a1 + c2 * a2
                    q = ((v << 11) - pred - 1024 + (den >> 1)) // den
                    q = -8 if q < -8 else (7 if q > 7 else q)
                    sv = (((q * mul) << 11) + 1024 + pred) >> 11
                    sv = -32768 if sv < -32768 else (32767 if sv > 32767 else sv)
                    e += (sv - v) * (sv - v)
                    nb.append(q & 0xF)
                    a2, a1 = a1, sv
                if best is None or e < best[0]:
                    best = (e, (ci << 4) | sc, nb, a1, a2)
        _, ps, nb, h1, h2 = best
        out[f * 8] = ps
        for k in range(7):
            out[f * 8 + 1 + k] = (nb[2 * k] << 4) | nb[2 * k + 1]
    return bytes(out)


def make_bwav(x):
    """(BWAV bytes, decoded float32) of a float signal at RATE."""
    pcm = np.clip(np.round(np.asarray(x, np.float64) * 32767), -32768, 32767).astype(np.int16)
    coefs = dsp_coefs(pcm)
    adpcm = dsp_encode_fast(pcm, coefs)
    dec = dsp_decode(adpcm, len(pcm), coefs).astype(np.float32) / 32768.0
    return bwav_build(pcm, coefs, adpcm), dec


# ============================================================================ analysis


def frames(x, win, hop):
    n = 1 + max(0, (len(x) - win)) // hop
    idx = np.arange(win)[None, :] + hop * np.arange(n)[:, None]
    return x[idx]


def rms_env(x, sr=RATE, win_s=0.010):
    """Smoothed RMS envelope, one value per sample."""
    w = max(1, int(win_s * sr))
    k = np.hanning(2 * w + 1)
    k /= k.sum()
    return np.sqrt(np.convolve(np.asarray(x, np.float64) ** 2, k, "same") + 1e-12)


def yin(x, sr=RATE, fmin=140.0, fmax=1100.0, hop=120, win=None, thresh=0.15, max_dip=0.45):
    """(frame centres in samples, f0 Hz (0 unvoiced), periodicity 0..1) by YIN."""
    x = np.asarray(x, np.float64)
    tmax = int(sr / fmin)
    tmin = int(sr / fmax)
    win = win or tmax + 32
    L = win + tmax
    pad = np.concatenate([np.zeros(L // 2), x, np.zeros(L)])
    F = frames(pad, L, hop)
    nfft = 1 << int(np.ceil(np.log2(2 * L)))
    A = np.fft.irfft(np.fft.rfft(F, nfft) * np.conj(np.fft.rfft(F[:, :win], nfft)), nfft)[:, :tmax + 1]
    # A[t, tau] = sum_j F[j] F[j+tau] for j < win
    cs = np.cumsum(np.concatenate([np.zeros((len(F), 1)), F * F], 1), 1)
    e0 = cs[:, win][:, None]
    taus = np.arange(tmax + 1)
    etau = cs[:, taus + win] - cs[:, taus]
    d = e0 + etau - 2 * A
    d[:, 0] = 0
    cm = np.cumsum(d[:, 1:], 1) / np.arange(1, tmax + 1)
    dn = np.ones_like(d)
    dn[:, 1:] = d[:, 1:] / np.maximum(cm, 1e-12)
    f0 = np.zeros(len(F))
    per = np.zeros(len(F))
    energy = np.sqrt(e0[:, 0] / win)
    gate = energy.max() * 10 ** (-40 / 20) if len(energy) else 0
    for i in range(len(F)):
        row = dn[i]
        cand = np.where(row[tmin:tmax] < thresh)[0]
        if len(cand):
            t = cand[0] + tmin
        else:  # breathy voice: the deepest dip, if it is deep enough
            g = float(row[tmin:tmax].min())
            if g >= max_dip:
                t = -1
            else:  # the shortest period whose dip is close to the deepest (no octave drop)
                t = tmin + int(np.where(row[tmin:tmax] < g + 0.08)[0][0])
        if t >= 0 and energy[i] > gate:
            while t + 1 < tmax and row[t + 1] < row[t]:
                t += 1
            # parabolic refinement
            if 1 <= t < tmax:
                a, b, c = row[t - 1], row[t], row[t + 1]
                den = a - 2 * b + c
                tt = t + (0.5 * (a - c) / den if den > 1e-12 else 0.0)
            else:
                tt = t
            f0[i] = sr / tt
            per[i] = 1 - row[t]
    centres = np.arange(len(F)) * hop
    # median smoothing of voiced runs, drop isolated single voiced frames
    v = f0 > 0
    for i in range(1, len(f0) - 1):
        if v[i] and not v[i - 1] and not v[i + 1]:
            f0[i] = 0
    out = f0.copy()
    for i in range(len(f0)):
        if f0[i] > 0:
            seg = f0[max(0, i - 2):i + 3]
            seg = seg[seg > 0]
            out[i] = np.median(seg)
    return centres, out, per


def f0_track(x, sr=RATE, hop=120, **kw):
    """f0 per sample (0 where unvoiced), from yin."""
    c, f0, _ = yin(x, sr, hop=hop, **kw)
    idx = np.clip(np.arange(len(x)) // hop, 0, len(f0) - 1)
    return f0[idx]


def smooth_f0(f0s, sr=RATE, gap=0.040, min_run=0.020):
    """Voiced runs shorter than min_run dropped, unvoiced gaps shorter than `gap` inside voice filled
    (log-linear), and the track smoothed over 15 ms: steady marks and no voicing flicker."""
    f = np.array(f0s, np.float64)
    v = f > 0
    n = len(f)
    i = 0
    while i < n:  # short voiced runs out
        if v[i]:
            j = i
            while j < n and v[j]:
                j += 1
            if j - i < min_run * sr:
                f[i:j] = 0
                v[i:j] = False
            i = j
        else:
            i += 1
    i = 0
    while i < n:  # short gaps filled
        if not v[i]:
            j = i
            while j < n and not v[j]:
                j += 1
            if 0 < i and j < n and j - i < gap * sr:
                a, b = np.log(f[i - 1]), np.log(f[j])
                f[i:j] = np.exp(np.linspace(a, b, j - i + 2)[1:-1])
                v[i:j] = True
            i = j
        else:
            i += 1
    if v.any():
        lf = np.where(v, np.log(np.maximum(f, 1.0)), 0.0)
        w = int(0.015 * sr)
        k = np.hanning(2 * w + 1)
        num = np.convolve(lf, k, "same")
        den = np.convolve(v.astype(float), k, "same")
        f = np.where(v, np.exp(num / np.maximum(den, 1e-9)), 0.0)
    return f


def pitch_marks(x, f0s, sr=RATE, unvoiced_period=0.005):
    """Analysis marks (sample positions), their periods and voicing. In a voiced run the marks are
    one period apart by the integrated F0, each nudged (within 12% of a period) to the offset that
    best matches the grain before it, so the grains line up; elsewhere every `unvoiced_period`."""
    x = np.asarray(x, np.float64)
    n = len(x)
    f0s = smooth_f0(f0s, sr)
    voiced = f0s > 0
    marks, periods, vflag = [], [], []
    pu = int(unvoiced_period * sr)
    i = 0
    while i < n:
        j = i
        while j < n and voiced[j] == voiced[i]:
            j += 1
        if not voiced[i]:
            t = i + pu // 2
            while t < j:
                marks.append(t); periods.append(pu); vflag.append(False)
                t += pu
            i = j
            continue
        # anchor on the largest peak near the run's loudest part, then walk both ways
        env = np.abs(x[i:j])
        a = i + int(np.argmax(env))
        run = [a]
        for direction in (1, -1):
            t = a
            while True:
                P = sr / f0s[min(max(t, i), j - 1)]
                guess = t + direction * P
                if guess < i or guess >= j:
                    break
                Pi = int(P)
                r = max(1, int(0.12 * P))
                best, bt = -np.inf, int(round(guess))
                ref0, ref1 = t - Pi // 2, t + Pi // 2
                if ref0 < 0 or ref1 > n:
                    break
                ref = x[ref0:ref1]
                for c in range(int(round(guess)) - r, int(round(guess)) + r + 1):
                    c0, c1 = c - Pi // 2, c + Pi // 2
                    if c0 < 0 or c1 > n:
                        continue
                    seg = x[c0:c1]
                    sc = float(np.dot(ref, seg)) / (np.sqrt(np.dot(seg, seg) * np.dot(ref, ref)) + 1e-12)
                    if sc > best:
                        best, bt = sc, c
                if bt == t:
                    break
                t = bt
                run.append(t)
        run = sorted(set(run))
        for q, m in enumerate(run):
            if len(run) > 1:
                gap = run[q + 1] - m if q + 1 < len(run) else m - run[q - 1]
            else:
                gap = int(sr / f0s[m])
            marks.append(m); periods.append(int(gap)); vflag.append(True)
        i = j
    order = np.argsort(marks)
    return (np.array(marks, np.int64)[order], np.array(periods, np.int64)[order],
            np.array(vflag, bool)[order])


def psola(x, marks, periods, voiced, out_len, time_map, pitch_ratio, formant=1.0):
    """TD-PSOLA. `time_map(t_out) -> t_in` (samples), `pitch_ratio(t_out)` (>1 higher).
    Windows of two local periods around analysis marks are overlap-added at synthesis marks spaced by
    the target period; the summed window is divided out, so the level holds. `formant` < 1 moves the
    formants down (a longer vocal tract): each grain is resampled 1/formant times longer before it is
    laid down, the spacing (the pitch) staying as asked."""
    x = np.asarray(x, np.float64)
    y = np.zeros(out_len + 4096)
    wsum = np.zeros(out_len + 4096)
    if len(marks) == 0:
        return y[:out_len]
    t = 0.0   # output time; the grain at each synthesis mark is the analysis mark nearest its mapped time
    rng = np.random.default_rng(len(x) * 7919 + out_len)
    while t < out_len:
        tin = time_map(t)
        k = int(np.searchsorted(marks, tin))
        if k >= len(marks):
            k = len(marks) - 1
        elif k > 0 and abs(marks[k - 1] - tin) < abs(marks[k] - tin):
            k -= 1
        P = int(periods[k])
        r = pitch_ratio(t) if voiced[k] else 1.0
        step = max(16.0, P / r)
        L = P
        if voiced[k]:
            c = int(marks[k])
        else:
            # noise: a grain from around the mapped time at a varying offset (no grain repeats exactly,
            # so stretched breath stays breath, without buzz or clicks)
            c = int(tin + rng.uniform(-0.5, 0.5) * L)
        a0, a1 = c - L, c + L
        seg = np.zeros(2 * L)
        s0, s1 = max(0, a0), min(len(x), a1)
        if s1 > s0:
            seg[s0 - a0:s1 - a0] = x[s0:s1]
        if formant != 1.0:
            M = max(4, int(round(2 * L / formant)))
            seg = np.interp(np.linspace(0, 2 * L - 1, M), np.arange(2 * L), seg)
            half = M // 2
        else:
            M, half = 2 * L, L
        w = np.hanning(M + 2)[1:-1]
        o = int(round(t)) - half
        lo, hi = max(0, o), min(len(y), o + M)
        if hi > lo:
            y[lo:hi] += (seg * w)[lo - o:hi - o]
            wsum[lo:hi] += w[lo - o:hi - o]
        t += step
    norm = np.maximum(wsum, 0.5)
    # where the windows overlap thinly (edges), leave the level as it is
    return (y / norm)[:out_len]


# ============================================================================ shaping


def fft_eq(x, bands, sr=RATE):
    """Zero-phase EQ: `bands` [(kind, f, gain_db, width_oct)], kind 'peak', 'hp' (12 dB/oct below f),
    'lp', 'lowshelf', 'highshelf' (smooth 1-octave transition)."""
    x = np.asarray(x, np.float64)
    n = 1 << int(np.ceil(np.log2(len(x) + 4096)))
    X = np.fft.rfft(np.concatenate([x, np.zeros(n - len(x))]))
    f = np.fft.rfftfreq(n, 1 / sr)
    g = np.zeros_like(f)
    lf = np.log2(np.maximum(f, 1.0))
    for kind, fc, gain, width in bands:
        o = lf - np.log2(fc)
        if kind == "peak":
            g += gain * np.exp(-0.5 * (o / max(width, 1e-3) * 2.355) ** 2)
        elif kind == "hp":
            g += np.where(o < 0, 12 * o, 0.0)
        elif kind == "lp":
            g += np.where(o > 0, -12 * o, 0.0)
        elif kind == "highshelf":
            g += gain / (1 + np.exp(-o / max(width, 1e-3) * 4))
        elif kind == "lowshelf":
            g += gain / (1 + np.exp(o / max(width, 1e-3) * 4))
    X *= 10 ** (np.maximum(g, -80) / 20)
    return np.fft.irfft(X, n)[:len(x)]


def fade(x, fin=0.004, fout=0.015, sr=RATE):
    x = np.array(x, np.float64)
    a, b = int(fin * sr), int(fout * sr)
    if a:
        x[:a] *= np.sin(np.linspace(0, np.pi / 2, a)) ** 2
    if b:
        x[-b:] *= np.cos(np.linspace(0, np.pi / 2, b)) ** 2
    return x


def active_span(x, sr=RATE, rel_db=-30.0, pad=0.010):
    """(start, end) samples where the envelope is within rel_db of its peak, padded."""
    e = rms_env(x, sr, 0.008)
    on = np.where(e > e.max() * 10 ** (rel_db / 20))[0]
    if not len(on):
        return 0, len(x)
    p = int(pad * sr)
    return max(0, on[0] - p), min(len(x), on[-1] + p)


def env_transfer(y, target_env, amount, max_boost_db=6.0, max_cut_db=30.0, smooth=0.006, sr=RATE, floor_db=-45.0):
    """Moves y's envelope toward target_env (same length; both normalised to their peaks) by `amount`
    (0 none, 1 full); the gain is limited and smoothed, and never lifts y's quiet floor."""
    ey = rms_env(y, sr, smooth)
    et = np.asarray(target_env, np.float64)
    ey_n = ey / ey.max()
    et_n = et / max(et.max(), 1e-12)
    g = (np.maximum(et_n, 1e-4) / np.maximum(ey_n, 1e-4)) ** amount
    g = np.clip(g, 10 ** (-max_cut_db / 20), 10 ** (max_boost_db / 20))
    quiet = ey_n < 10 ** (floor_db / 20)
    g[quiet] = np.minimum(g[quiet], 1.0)
    k = np.hanning(2 * int(smooth * sr) + 1)
    k /= k.sum()
    g = np.convolve(g, k, "same")
    return y * g


def loudness_stats(x):
    """(peak, rms, loudness dB) as the AMTA keeps them."""
    x = np.asarray(x, np.float64)
    peak = float(np.abs(x).max()) if len(x) else 0.0
    rms = float(np.sqrt((x * x).mean())) if len(x) else 0.0
    # K-weighting (BS.1770 shelf and high-pass) by FFT, then mean square over 400 ms blocks above -70
    k = fft_eq(x, [("highshelf", 1500.0, 4.0, 1.0), ("hp", 60.0, 0, 0)])
    blk = int(0.4 * RATE)
    if len(k) < blk:
        ms = float((k * k).mean())
    else:
        hop = blk // 4
        b = frames(k, blk, hop)
        m = (b * b).mean(1)
        m = m[10 * np.log10(m + 1e-20) - 0.691 > -70]
        ms = float(m.mean()) if len(m) else float((k * k).mean())
    return peak, rms, float(-0.691 + 10 * np.log10(ms + 1e-20))
