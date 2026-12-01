#!/usr/bin/env python3
"""Validate PWB1 captures and emit JSONL frames with chronological windows."""
import argparse
import json
import struct

HEADER = struct.Struct('<12I96s')
STEP = struct.Struct('<IIBB15s3x')
INPUT = struct.Struct('<IIIiiii')
WINDOW = struct.Struct('<III')
STRIDE = 65536
STEPS = 128
WINDOWS = 32
INPUTS = 2048


def exact(f, n):
    b = f.read(n)
    if len(b) != n:
        raise ValueError(f'truncated capture at file offset {f.tell()}')
    return b


def frames(f):
    while True:
        raw = f.read(HEADER.size)
        if not raw:
            return
        if len(raw) != HEADER.size:
            raise ValueError('truncated frame header')
        (magic, hs, ws, ss, ins, stride, dispatches, seen, kept, inputs,
         lost, psp, name) = HEADER.unpack(raw)
        if (magic, hs, ws, ss, ins, stride) != (
                0x31425750, HEADER.size, WINDOW.size + STEPS * STEP.size,
                STEP.size, INPUT.size, STRIDE):
            raise ValueError('unsupported or corrupt PWB1 header')
        if (not dispatches or not dispatches // stride <= seen <= (dispatches - 1) // stride + 1 or
                kept != min(seen, WINDOWS) or inputs > INPUTS):
            raise ValueError('invalid frame counts')
        windows = []
        for _ in range(kept):
            first, us, count = WINDOW.unpack(exact(f, WINDOW.size))
            if (first >= dispatches or first % stride > stride - STEPS or
                    count != min(STEPS, dispatches - first)):
                raise ValueError('invalid window bounds')
            steps = []
            for i in range(STEPS):
                ip, retired, avail, segmented, code = STEP.unpack(exact(f, STEP.size))
                if i < count:
                    if not 1 <= avail <= 15 or segmented > 1:
                        raise ValueError('invalid step')
                    steps.append(dict(ip=ip, retired=retired, segmented=segmented,
                                      code=code[:avail].hex()))
            windows.append(dict(first=first, us=us, steps=steps))
        windows.sort(key=lambda w: w['first'])
        if len({w['first'] // stride for w in windows}) != kept:
            raise ValueError('duplicate window')
        events = []
        for _ in range(inputs):
            seq, us, kind, a, b, c, d = INPUT.unpack(exact(f, INPUT.size))
            if seq > dispatches or kind not in (1, 2) or (events and seq < events[-1]['seq']):
                raise ValueError('invalid input record')
            events.append(dict(seq=seq, us=us, kind=kind, a=a, b=b, c=c, d=d))
        yield dict(psp=psp, name=name.split(b'\0', 1)[0].decode('ascii', 'replace'),
                   dispatches=dispatches, windows_seen=seen, input_lost=lost,
                   windows=windows, input=events)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('capture')
    ap.add_argument('--jsonl', help='optional output with full decoded records')
    args = ap.parse_args()
    out = open(args.jsonl, 'w', encoding='utf-8') if args.jsonl else None
    try:
        with open(args.capture, 'rb') as f:
            for frame in frames(f):
                windows = frame['windows']
                steps = sum(len(w['steps']) for w in windows)
                print(f"{frame['name']} PSP={frame['psp']:04X} "
                      f"dispatches={frame['dispatches']} windows={len(windows)}/{frame['windows_seen']} "
                      f"sampled_steps={steps} input={len(frame['input'])} lost={frame['input_lost']}")
                if out:
                    print(json.dumps(frame, separators=(',', ':')), file=out)
    finally:
        if out:
            out.close()


if __name__ == '__main__':
    main()
