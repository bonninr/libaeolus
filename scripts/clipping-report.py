#!/usr/bin/env python3
"""Report where a render exceeds full scale.

    python3 scripts/clipping-report.py out/note_60.wav

The WAV writer clamps to int16, so this counts samples pinned at full scale and
groups them into bursts. Used to characterise the master limiter's overshoot:
it is a feed-forward gain follower with no lookahead, so the first few hundred
microseconds of a transient get through before the gain has moved.
"""

import struct
import sys


def read_wav(path):
    with open(path, 'rb') as f:
        data = f.read()

    if data[:4] != b'RIFF' or data[8:12] != b'WAVE':
        raise SystemExit(f'{path}: not a RIFF/WAVE file')

    pos, fmt, pcm = 12, None, None
    while pos + 8 <= len(data):
        cid = data[pos:pos + 4]
        size = struct.unpack('<I', data[pos + 4:pos + 8])[0]
        body = data[pos + 8:pos + 8 + size]
        if cid == b'fmt ':
            fmt = struct.unpack('<HHIIHH', body[:16])
        elif cid == b'data':
            pcm = body
        pos += 8 + size + (size & 1)

    return fmt, pcm


def main(path):
    fmt, pcm = read_wav(path)
    _, channels, rate, _, _, bits = fmt

    if bits != 16:
        raise SystemExit(f'{path}: expected 16-bit PCM, got {bits}')

    frames = len(pcm) // (2 * channels)
    samples = struct.unpack(f'<{frames * channels}h', pcm[:frames * channels * 2])

    clipped = [i for i in range(frames)
               if any(abs(samples[i * channels + c]) >= 32767 for c in range(channels))]

    print(f'{path}: {frames} frames ({frames / rate:.2f} s)')
    print(f'  clipped frames: {len(clipped)} ({100.0 * len(clipped) / frames:.4f}%)')

    if not clipped:
        return

    gap = rate // 100        # bursts closer than 10 ms count as one
    runs, start, prev = [], clipped[0], clipped[0]

    for i in clipped[1:]:
        if i - prev > gap:
            runs.append((start, prev))
            start = i
        prev = i
    runs.append((start, prev))

    print(f'  {len(runs)} burst(s):')
    for a, b in runs[:12]:
        print(f'    t={a / rate:.4f}s .. {b / rate:.4f}s  ({b - a + 1} frames,'
              f' {1000.0 * (b - a + 1) / rate:.2f} ms)')


if __name__ == '__main__':
    if len(sys.argv) < 2:
        raise SystemExit(__doc__)
    main(sys.argv[1])
