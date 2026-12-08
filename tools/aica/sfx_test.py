#!/usr/bin/env python3
"""The sound test (tools/aica/sfx_test/): scripts from a game log, and the comparison of recordings.

  # 1. Log a TAS run's sound calls (native host build, sound in game time):
  SM64_HEADLESS=1 SM64_AFX_WAV=x.wav SM64_SFX_LOG=game.log SM64_TAS=.../tas.m64 ./sm64
  # 2. A script that plays each sound once, as the game first played it, alone:
  tools/aica/sfx_test.py script game.log build/sfxtest/sfx_test.txt
  # 3. Play it: build/sfxtest/sfx_test script.txt host.wav; on the console with the script in
  #    the stage's afx/ (tools/dc_hw_run.zsh --audio).
  # 4. Compare, sound by sound:
  tools/aica/sfx_test.py compare build/sfxtest/sfx_test.json host.wav console.wav

A sound's play runs from its start to the stop, or the next start on its channel, that ended it in
the game (at most --longest ticks), with every volume, pan, pitch and send change and fade the game
gave it; then --gap ticks of silence for the release and the echo. Plays are grouped by scene (the
scene's pack loads in the silence before them) under the reverb preset they had in the game.
"""
import argparse
import json
import struct
import sys

TICK_SAMPLES = 1470  # 44100 / 30


def fhex(text):
    """A log float (%a) as its single-precision bits in hex."""
    return '%08X' % struct.unpack('<I', struct.pack('<f', float.fromhex(text)))[0]


def convert(fields):
    """A log line's op and arguments as a script line's (floats as bits)."""
    op, args = fields[1], fields[2:]
    if op == 'P':
        args = args[:2] + [fhex(a) for a in args[2:5]] + args[5:]
    elif op == 'G':
        args = args[:1] + [fhex(args[1])]
    elif op == 'C':
        args = args[:2] + [fhex(a) for a in args[2:]]
    elif op in 'SY':
        args = args[:2]   # the logged scene is for this tool
    return op, args


def plays_from_log(path, longest):
    plays = []
    open_play = {}
    reverb = None
    muted = 0
    level = 1

    def close(ch, tick, how):
        p = open_play.pop(ch, None)
        if p is None:
            return
        p['end'] = min(tick, p['start'] + longest)
        p['ended_by'] = how if tick <= p['start'] + longest else 'cut'
        p['events'] = [e for e in p['events'] if e[0] < p['end']]
        plays.append(p)

    for line in open(path):
        f = line.split()
        if len(f) < 2:
            continue
        tick, op = int(f[0]), f[1]
        if op == 'L':
            level = int(f[2])
        elif op == 'R':
            reverb = (int(f[2]), int(f[3]))
        elif op == 'M':
            muted = int(f[2])
        elif op == 'S':
            ch = int(f[2])
            close(ch, tick, 'start')
            open_play[ch] = dict(start=tick, ch=ch, bits=f[3], key='%08X' % (int(f[3], 16) & 0xF0FF0000),
                                 scene=int(f[4]), level=level, reverb=reverb, muted=muted, events=[])
        elif op == 'D':
            close(int(f[2]), tick, 'self')   # the game saw it end by itself
        elif op in 'XF':
            ch = int(f[2])
            if ch in open_play:
                if op == 'X':
                    close(ch, tick, 'stop')
                else:
                    open_play[ch]['events'].append((tick, convert(f)))
        elif op == 'P':
            ch = int(f[2])
            if ch in open_play:
                open_play[ch]['events'].append((tick, convert(f)))
        elif op == 'A':
            for ch in list(open_play):
                close(ch, tick, 'stop_all')
    return plays


def make_script(args):
    plays = plays_from_log(args.log, args.longest)
    chosen = {}
    for p in plays:
        if p['muted'] and p['ch'] != 7:
            continue   # under the pause menu: silent but for the menu's own sounds
        if not any(e[1][0] == 'P' for e in p['events']):
            continue   # never placed: never heard
        if p['key'] not in chosen:
            chosen[p['key']] = p
    order = sorted(chosen.values(), key=lambda p: (p['scene'], p['reverb'] or (0, 0), p['start']))
    lines, slots = [], []
    t = 1
    scene = reverb = None
    lines.append((t, 'E', ['1']))
    for p in order:
        if p['scene'] != scene:
            t += 2
            # gCurrLevelNum is the scene's, so the starts' own scene_prepare keep it (no menu-over).
            lines.append((t, 'L', [str(p['scene'])]))
            lines.append((t, 'Q', [str(p['scene'])]))
            scene = p['scene']
            t += args.load_gap
        if p['reverb'] and p['reverb'] != reverb:
            lines.append((t, 'R', [str(p['reverb'][0]), str(p['reverb'][1])]))
            reverb = p['reverb']
            t += 10
        start = t
        lines.append((t, 'T', ['%s_%d' % (p['key'], p['start'])]))
        lines.append((t, 'S', [str(p['ch']), p['bits']]))
        for tick, (op, a) in p['events']:
            lines.append((start + tick - p['start'], op, a))
        end = start + p['end'] - p['start']
        lines.append((end, 'X', [str(p['ch'])]))
        if any(e[1][0] == 'F' for e in p['events']):
            # A level's end fades the channel to 0, and only sound_reset (stop_all) sets it back.
            lines.append((end, 'A', []))
        slots.append(dict(key=p['key'], bits=p['bits'], ch=p['ch'], scene=p['scene'], game_tick=p['start'],
                          ticks=p['end'] - p['start'], ended_by=p['ended_by'], start=start, end=end,
                          reverb=p['reverb']))
        t = end + args.gap
    lines.append((t, 'T', ['end']))
    with open(args.out, 'w') as out:
        for tick, op, a in lines:
            out.write(' '.join([str(tick), op] + a) + '\n')
    info = dict(log=args.log, tick_samples=TICK_SAMPLES, ticks=t, slots=slots)
    json.dump(info, open(args.out.rsplit('.', 1)[0] + '.json', 'w'), indent=1)
    print('%d sounds, %d ticks (%.1f min), %d lines -> %s' % (len(slots), t, t / 1800.0, len(lines), args.out))


def whole_script(args):
    """The log as it is, as a script: the game's sound, replayed."""
    with open(args.out, 'w') as out:
        for line in open(args.log):
            f = line.split()
            if len(f) < 2 or (args.until and int(f[0]) >= args.until):
                continue
            op, a = convert(f)
            out.write(' '.join([f[0], op] + a) + '\n')


def read_wav(path, channels=None):
    """Stereo float samples at 44.1 kHz (an HDMI capture's 48 kHz resampled); channels picks two of
    a capture's four."""
    import wave
    import numpy as np
    w = wave.open(path)
    n, rate, width = w.getnchannels(), w.getframerate(), w.getsampwidth()
    raw = w.readframes(w.getnframes())
    dtype = {2: '<i2', 4: '<i4'}[width]
    x = np.frombuffer(raw, dtype).astype(np.float64).reshape(-1, n)
    if width == 4:
        x /= 65536.0
    x = x[:, list(channels) if channels else [0, 1 if n > 1 else 0]]
    if rate != 44100:
        from math import gcd
        from scipy.signal import resample_poly
        g = gcd(44100, rate)
        x = resample_poly(x, 44100 // g, rate // g, axis=0)
    return x


def envelope_db(x, hop=441):
    """10 ms RMS of a mono signal, in dB re full scale (floor -90)."""
    import numpy as np
    n = len(x) // hop
    e = np.sqrt(np.mean(x[:n * hop].reshape(n, hop) ** 2, axis=1) + 1e-12)
    return 20 * np.log10(np.maximum(e / 32768.0, 10 ** -4.5))


def best_lag(a, b, lo, hi, guess=None, near=44100 * 25 // 1000):
    """The lag in [lo, hi] at which b[lag:] matches a, near guess, and the normalised correlation
    there. near: how far apart two peaks of one sound may be (25 ms, in a's steps). Without a guess
    (an envelope, which has no cycles): the earliest lag that matches about as well as the best,
    which is the sound's start: a later part of a decaying sound has the same shape."""
    import numpy as np
    from scipy.signal import fftconvolve
    if hi < lo:
        return 0, 0.0
    seg = b[max(lo, 0):max(lo, 0) + len(a) + (hi - lo)]
    if lo < 0:
        seg = np.concatenate([np.zeros(-lo), seg])
    if len(seg) < len(a) + (hi - lo):
        seg = np.concatenate([seg, np.zeros(len(a) + (hi - lo) - len(seg))])
    c = fftconvolve(seg, a[::-1], mode='valid')
    energy = np.convolve(seg ** 2, np.ones(len(a)), mode='valid')
    corr = c / np.sqrt(np.dot(a, a) * np.maximum(energy, 1e-9))
    # Not the least squared difference: when b is louder, that prefers a later, decayed part of the
    # sound whose level matches a's (a decaying tone 2 dB louder: 77 ms late). Not the earliest
    # near-best correlation either: a steady tone's earlier cycles match almost as well. The peaks
    # that come within 0.005 of the best are candidates; start at the one nearest the guess, then
    # climb along neighbouring peaks while the correlation rises: a steady tone's cycles rise towards
    # the true lag, while another play of the sound sits behind a dip. (As AICAflow's
    # tools/soundtest/soundtest.py.) The host renders the DSP too, so its echo is in both.
    if guess is None:
        k = int(np.argmax(corr >= corr.max() - 0.005))
        return lo + k, float(corr[k])
    peak = np.r_[False, (corr[1:-1] >= corr[:-2]) & (corr[1:-1] >= corr[2:]), False]
    cand = np.flatnonzero(peak & (corr >= corr.max() - 0.005))
    if len(cand) == 0:
        k = int(np.argmax(corr))
        return lo + k, float(corr[k])
    i = int(np.argmin(np.abs(cand - (guess - lo))))
    while True:
        best = i
        for j in (i - 1, i + 1):
            if 0 <= j < len(cand) and abs(int(cand[j]) - int(cand[i])) < near and corr[cand[j]] > corr[cand[best]]:
                best = j
        if best == i:
            break
        i = best
    # A decaying sound's later cycles match within noise of the true one (they only lose its quiet
    # end), its earlier ones do not (they lose its loud start): back to the earliest cycle that
    # matches within 0.0002. A steady tone's earlier cycle loses more than that up to 8 s long.
    top = corr[cand[i]]
    while i > 0 and int(cand[i]) - int(cand[i - 1]) < near and corr[cand[i - 1]] >= top - 0.0002:
        i -= 1
    k = int(cand[i])
    return lo + k, float(corr[k])


def band_db(x):
    """Third-octave band energies (dB) of a mono signal, 50 Hz to 20 kHz."""
    import numpy as np
    spec = np.abs(np.fft.rfft(x * np.hanning(len(x)))) ** 2
    freqs = np.fft.rfftfreq(len(x), 1 / 44100.0)
    edges = 50 * 2 ** (np.arange(0, 29) / 3.0)
    out = []
    for lo, hi in zip(edges[:-1], edges[1:]):
        m = (freqs >= lo) & (freqs < hi)
        out.append(10 * np.log10(spec[m].sum() + 1e-6) if m.any() else -60.0)
    return np.array(out)


def sound_names():
    """soundBits & 0xF0FF0000 -> the names include/audio_defines.h gives it."""
    import re
    names = {}
    try:
        text = open('include/audio_defines.h').read()
    except OSError:
        return names
    for m in re.finditer(r'#define\s+(SOUND_\w+)\s+SOUND_ARG_LOAD\(\s*(\w+)\s*,\s*\w+\s*,\s*(\w+)', text):
        try:
            key = '%08X' % ((int(m.group(2), 0) << 28) | (int(m.group(3), 0) << 16))
        except ValueError:
            continue
        names.setdefault(key, []).append(m.group(1)[6:])
    return {k: '/'.join(v) for k, v in names.items()}


def compare(args):
    """Each slot of recording b against recording a (the script's own timing): where it is, and how
    it differs in level, envelope, spectrum, balance and clipping."""
    import numpy as np
    info = json.load(open(args.slots))
    tick = info['tick_samples']
    a = read_wav(args.a)
    b = read_wav(args.b, [int(c) for c in args.b_channels.split(',')] if args.b_channels else None)
    am, bm = a.sum(axis=1), b.sum(axis=1)
    slots = info['slots']
    names = sound_names()

    def locate(offset, window, scale):
        found = []
        for i, s in enumerate(slots):
            # Matched on the play alone: with its tail, a shift would reach the next sound.
            s0, s1 = s['start'] * tick, (s['end'] + 2) * tick
            ref = am[s0:s1]
            if np.abs(am[s0:(s['end'] + args.tail) * tick]).max() < 33:   # -60 dB
                found.append(None)
                continue
            # Coarse: on the envelope. A scene load holds the console's script up for seconds (the
            # host's not at all): after one, look up to --load-search seconds later.
            late = int(args.load_search * 44100) if i > 0 and s['scene'] != slots[i - 1]['scene'] else window
            guess = int(s0 * scale) + offset
            hop = 64
            ea = np.abs(ref)[: len(ref) // hop * hop].reshape(-1, hop).mean(axis=1)
            eb_lo = max(guess - window, 0)
            eb = np.abs(bm[eb_lo: guess + late + len(ref)])
            eb = eb[: len(eb) // hop * hop].reshape(-1, hop).mean(axis=1)
            lag, _ = best_lag(ea, eb, 0, len(eb) - len(ea))
            coarse = eb_lo + lag * hop
            # Fine: on the samples, within 25 ms of the envelope's place (a steady tone's envelope
            # matches a few steps early about as well).
            fine, corr = best_lag(ref, bm, coarse - 1102, coarse + 1102, coarse)
            found.append((fine, corr))
            offset = fine - int(s0 * scale)
        return found

    window = int(args.search * 44100)
    if args.offset is None:
        # Where b starts: the whole recordings' envelopes (64-sample steps) matched, b up to 2 min late.
        from scipy.signal import fftconvolve
        hop = 64
        # a's first minute only: on the console each scene load holds the script up, so the two
        # drift apart by whole seconds over the run.
        head = am[: 60 * 44100]
        ea = np.abs(head)[: len(head) // hop * hop].reshape(-1, hop).mean(axis=1)
        tail = bm[: 180 * 44100]
        eb = np.abs(tail)[: len(tail) // hop * hop].reshape(-1, hop).mean(axis=1)
        ea, eb = ea - ea.mean(), eb - eb.mean()
        c = fftconvolve(eb, ea[::-1], mode='full')[len(ea) - 1:]
        span = min(len(c), int(120 * 44100 / hop))
        start = int(np.argmax(c[:span])) * hop
        print('b starts %.3f s after a' % (start / 44100.0))
    else:
        start = int(args.offset * 44100)
    found = locate(start, window, 1.0)
    # No clock fit: b's lateness grows in steps (the console's scene loads), each slot is found on
    # its own, and the clocks' own difference (the capture's 48 kHz against the AICA's) is a few
    # samples in a sound's length.
    scale = 1.0
    rows = []
    for s, f in zip(slots, found):
        s0, s1 = s['start'] * tick, (s['end'] + args.tail) * tick
        ra = a[s0:s1]
        row = dict(key=s['key'], name=names.get(s['key'], '?'), bits=s['bits'], scene=s['scene'], ticks=s['ticks'], ended=s['ended_by'],
                   at=s0 / 44100.0)
        if f is None:
            row.update(missing='silent in a')
            rows.append(row)
            continue
        if scale != 1.0:
            from scipy.signal import resample
            seg = b[f[0]: f[0] + int(len(ra) * scale) + 1]
            rb = resample(seg, len(ra), axis=0) if len(seg) > 8 else np.zeros_like(ra)
        else:
            rb = b[f[0]: f[0] + len(ra)]
        if len(rb) < len(ra):
            rb = np.concatenate([rb, np.zeros((len(ra) - len(rb), 2))])
        ma, mb = ra.sum(axis=1), rb.sum(axis=1)
        rms = lambda x: 20 * np.log10(np.sqrt(np.mean(x ** 2)) / 32768.0 + 1e-9)
        ea, eb = envelope_db(ma), envelope_db(mb)
        loud = (ea > ea.max() - 40) | (eb > eb.max() - 40)
        ba, bb = band_db(ma), band_db(mb)
        strong = ba > ba.max() - 40
        level = rms(mb) - rms(ma)
        bal = lambda x: 10 * np.log10((np.sum(x[:, 0] ** 2) + 1) / (np.sum(x[:, 1] ** 2) + 1))
        row.update(at_b=f[0] / 44100.0, corr=round(f[1], 3), level_db=round(level, 2),
                   env_db=round(float(np.mean(np.abs((eb - ea)[loud] - level))), 2) if loud.any() else 0.0,
                   spec_db=round(float(np.mean(np.abs((bb - ba)[strong] - level))), 2) if strong.any() else 0.0,
                   balance_db=round(bal(rb) - bal(ra), 2),
                   peak_a=round(20 * np.log10(np.abs(ra).max() / 32768.0 + 1e-9), 2),
                   peak_b=round(20 * np.log10(np.abs(rb).max() / 32768.0 + 1e-9), 2),
                   clip_a=int((np.abs(ra) >= 32767).sum()), clip_b=int((np.abs(rb) >= 32767).sum()))
        row['score'] = round(row['spec_db'] + row['env_db'] + abs(level) + abs(row['balance_db']) / 2
                             + 4 * (1 - max(f[1], 0)), 2)
        rows.append(row)
        if args.extract:
            row['_a'], row['_b'] = ra, rb
    good = [r for r in rows if 'score' in r]
    good.sort(key=lambda r: -r['score'])
    cols = ['score', 'corr', 'level_db', 'env_db', 'spec_db', 'balance_db', 'peak_a', 'peak_b', 'clip_a', 'clip_b']
    print('%-26s %-8s %5s %5s %8s' % ('sound', 'bits', 'scene', 'ticks', 'at(s)') + ''.join('%9s' % c for c in cols))
    for r in good[: args.top]:
        print('%-26s %-8s %5d %5d %8.1f' % (r['name'][:26], r['bits'], r['scene'], r['ticks'], r['at'])
              + ''.join('%9s' % r[c] for c in cols))
    med = lambda c: float(np.median([r[c] for r in good]))
    print('%d slots; median score %.2f corr %.3f level %+.2f dB env %.2f spec %.2f; clipped slots a %d b %d; '
          'silent in a: %d' % (len(good), med('score'), med('corr'), med('level_db'), med('env_db'), med('spec_db'),
                               sum(r['clip_a'] > 0 for r in good), sum(r['clip_b'] > 0 for r in good),
                               len(rows) - len(good)))
    if args.json:
        json.dump([{k: v for k, v in r.items() if not k.startswith('_')} for r in rows], open(args.json, 'w'),
                  indent=1)
    if args.extract:
        import os
        import wave
        os.makedirs(args.extract, exist_ok=True)
        for rank, r in enumerate(good[: args.top]):
            gap = np.zeros((22050, 2))
            pair = np.clip(np.concatenate([r['_a'], gap, r['_b']]), -32768, 32767).astype('<i2')
            w = wave.open(os.path.join(args.extract, '%02d_%s_%s.wav' % (rank, r['key'], r['bits'])), 'wb')
            w.setnchannels(2)
            w.setsampwidth(2)
            w.setframerate(44100)
            w.writeframes(pair.tobytes())
            w.close()
        print('the %d worst as a-then-b pairs in %s' % (min(args.top, len(good)), args.extract))


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest='cmd', required=True)
    s = sub.add_parser('script', help='each sound once, alone')
    s.add_argument('log')
    s.add_argument('out')
    s.add_argument('--longest', type=int, default=240, help='ticks a play may last (default 8 s)')
    s.add_argument('--gap', type=int, default=30, help='silent ticks after each play')
    s.add_argument('--load-gap', type=int, default=60, help='silent ticks after a scene load')
    w = sub.add_parser('whole', help='the whole log as a script')
    w.add_argument('log')
    w.add_argument('out')
    w.add_argument('--until', type=int, default=0)
    c = sub.add_parser('compare', help='two recordings of a script, sound by sound')
    c.add_argument('slots', help="the script's .json")
    c.add_argument('a', help='the reference: the host player\'s WAV (the script\'s own timing)')
    c.add_argument('b', help='the other: a second host WAV, or the console capture')
    c.add_argument('--b-channels', help='channels of b to use, e.g. 0,1')
    c.add_argument('--offset', type=float, help='b starts this many seconds after a (default: searched)')
    c.add_argument('--search', type=float, default=0.4, help='seconds either way to look for a sound in b')
    c.add_argument('--load-search', type=float, default=4.0, help='seconds later to look after a scene load')
    c.add_argument('--tail', type=int, default=24, help='ticks after the play that belong to it')
    c.add_argument('--top', type=int, default=40)
    c.add_argument('--json', help='every slot\'s numbers')
    c.add_argument('--extract', help='a directory for the worst slots as a-then-b WAVs')
    args = ap.parse_args()
    {'script': make_script, 'whole': whole_script, 'compare': compare}[args.cmd](args)


if __name__ == '__main__':
    main()
