#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Levels of a stereo WAV written by disc_audio (S32_LE or S16_LE), window by window.

    scripts/wavstat.py work/smoke/doom.wav [--window 0.5]

Prints, per window, the RMS of each channel in dBFS (-inf for silence) and, at the end, the
peak and how much of the file is not silent. Standard library only.
"""
import argparse
import array
import math
import sys
import wave


def db(value):
    return f'{20 * math.log10(value):6.1f}' if value > 0 else '  -inf'


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('wav')
    parser.add_argument('--window', type=float, default=0.5, help='seconds')
    args = parser.parse_args()
    with wave.open(args.wav) as w:
        channels, width, rate, frames = w.getnchannels(), w.getsampwidth(), w.getframerate(), w.getnframes()
        if channels != 2 or width not in (2, 4):
            sys.exit(f'{args.wav}: {channels} channels of {8 * width} bits; expected 2 of 16 or 32')
        data = array.array('i' if width == 4 else 'h', w.readframes(frames))
    if sys.byteorder != 'little':
        data.byteswap()
    full = float(2 ** (8 * width - 1))
    step = max(1, int(rate * args.window))
    print(f'{args.wav}: {rate} Hz, {8 * width}-bit stereo, {frames / rate:.2f} s')
    peak, loud = 0, 0
    for start in range(0, frames, step):
        part = data[2 * start:2 * min(frames, start + step)]
        n = len(part) // 2
        rms = [math.sqrt(sum(v * v for v in part[c::2]) / n) / full for c in (0, 1)]
        peak = max(peak, max((abs(v) for v in part), default=0))
        loud += n if max(rms) > 10 ** (-60 / 20) else 0
        print(f'  {start / rate:7.2f} s  L {db(rms[0])} dB  R {db(rms[1])} dB')
    print(f'peak {db(peak / full)} dBFS; above -60 dBFS: {loud / max(frames, 1):.0%} of the time')


if __name__ == '__main__':
    main()
