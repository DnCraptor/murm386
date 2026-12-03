#!/usr/bin/env python3
"""Validate PWB1/PWB2 workload captures; print a PWB2 summary, emit JSONL.

PWB1 (pm32-profile.bin): PM32-only windows. PWB2 (workload.bin): all guest
modes, counters, IRQ traces (docs/PM32-workload-profile.md). For PWB2,
frame['windows'] is the PM32 view the PMBENCH generator expects (runs of
flat-CS 32-bit protected-mode steps with readable bytes); the full data is
in frame['pwb2']."""
import argparse
import collections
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


MODES = ('RM', 'V86', 'PM16', 'PM32')
W2_HEADER = struct.Struct('<20I96s')
W2_STEP = struct.Struct('<HBBI')
W2_CODE = struct.Struct('<IIHBB15sB')
W2_WINDOW = struct.Struct('<IIII')
W2_TRACE = struct.Struct('<8I')
W2_STRIDE, W2_STEPS, W2_WINDOWS, W2_TRACE_STEPS, W2_INPUTS, W2_HIST = 65536, 128, 48, 6144, 1024, 20
W2_DICT = 8192  # older captures used 4096
# wl_counts_t, field by field (name, struct format, shape)
W2_COUNTS = (('dispatch', 'Q', (4, 2)), ('rep_n', 'Q', (4, 2, W2_HIST)),
             ('rep_sum', 'Q', (4, 2, W2_HIST)), ('ints', 'I', (256, 4)),
             ('irq_n', 'I', (256,)), ('irq_native', 'I', (256,)), ('irq_lost', 'I', (256,)),
             ('irq_insns', 'Q', (256,)), ('irq_us', 'Q', (256,)),
             ('irq_hist', 'I', (256, W2_HIST)), ('cr0_pe', 'I', (2, 2)), ('cr0_other', 'I', (2,)),
             ('io', 'I', (1024, 2)), ('io_far', 'I', (2,)), ('dict_used', 'I', ()),
             ('dict_full', 'I', ()))
W2_T_TRUNCATED, W2_T_LOST, W2_T_DONE = 1, 2, 4


def shape(values, dims):
    if not dims:
        return values[0]
    if len(dims) == 1:
        return list(values)
    n = len(values) // dims[0]
    return [shape(values[i * n:(i + 1) * n], dims[1:]) for i in range(dims[0])]


def counts(raw):
    out = {}
    off = 0
    for name, fmt, dims in W2_COUNTS:
        n = 1
        for d in dims:
            n *= d
        size = struct.calcsize('<' + fmt) * n
        al = struct.calcsize('<' + fmt)
        off = (off + al - 1) // al * al
        out[name] = shape(struct.unpack_from(f'<{n}{fmt}', raw, off), dims)
        off += size
    if (off + 7) // 8 * 8 != len(raw):
        raise ValueError(f'PWB2 counts layout {off} != {len(raw)}')
    return out


def w2_step(raw, codes):
    code, mode, depth, retired = raw
    if code != 0xffff and code >= len(codes):
        raise ValueError('step code index out of range')
    return dict(code=code, mode=mode, depth=depth, retired=retired)


def w2_frame(f, raw):
    (magic, hs, cs, codes_size, ws, ts, ss, ins, stride, slots, dlo, dhi, seen, kept,
     irqs, tkept, ncodes, inputs, lost, psp, name) = W2_HEADER.unpack(raw)
    if (hs, codes_size, ws, ss, ins, stride) != (
            W2_HEADER.size, W2_CODE.size, W2_WINDOW.size + W2_STEPS * W2_STEP.size,
            W2_STEP.size, INPUT.size, W2_STRIDE) or ts != W2_TRACE.size + W2_TRACE_STEPS * W2_STEP.size:
        raise ValueError('unsupported or corrupt PWB2 header')
    dispatches = dlo | dhi << 32
    if (kept != min(seen, W2_WINDOWS) or tkept != min(irqs, slots) or slots > 4 or
            ncodes > W2_DICT or inputs > W2_INPUTS or not dispatches):
        raise ValueError('invalid PWB2 frame counts')
    n = counts(exact(f, cs))
    codes = []
    for _ in range(ncodes):
        linear, eip, csel, mode, ln, b, _pad = W2_CODE.unpack(exact(f, W2_CODE.size))
        if ln > 15:
            raise ValueError('invalid code length')
        codes.append(dict(linear=linear, eip=eip, cs=csel, mode=mode, code=b[:ln].hex()))
    windows = []
    for _ in range(kept):
        first, us, count, _pad = W2_WINDOW.unpack(exact(f, W2_WINDOW.size))
        if count > W2_STEPS:
            raise ValueError('invalid window')
        steps = [w2_step(W2_STEP.unpack_from(exact(f, W2_STEP.size)), codes)
                 for _ in range(W2_STEPS)][:count]
        windows.append(dict(first=first, us=us, steps=steps))
    windows.sort(key=lambda w: w['first'])
    traces = []
    for _ in range(tkept):
        seq, us, end_us, count, insns, vector, flags, _pad = W2_TRACE.unpack(exact(f, W2_TRACE.size))
        if count > W2_TRACE_STEPS or vector > 255:
            raise ValueError('invalid trace')
        steps = [w2_step(W2_STEP.unpack(exact(f, W2_STEP.size)), codes) for _ in range(count)]
        traces.append(dict(seq=seq, us=us, end_us=end_us, insns=insns, vector=vector,
                           flags=flags, steps=steps))
    events = []
    for _ in range(inputs):
        seq, us, kind, a, b, c, d = INPUT.unpack(exact(f, INPUT.size))
        if kind not in (1, 2):
            raise ValueError('invalid input record')
        events.append(dict(seq=seq, us=us, kind=kind, a=a, b=b, c=c, d=d))
    # PM32 view for PMBENCH: flat-CS 32-bit protected mode, bytes known.
    view = []
    for w in windows:
        run = []
        for s in w['steps'] + [None]:
            c = codes[s['code']] if s and s['code'] != 0xffff else None
            ok = (c is not None and s['mode'] & 3 == 3 and not s['mode'] & 0x30 and c['code'])
            if ok:
                run.append(dict(ip=c['linear'], retired=s['retired'],
                                segmented=1 if s['mode'] & 4 else 0, code=c['code']))
            elif run:
                view.append(dict(first=w['first'], us=w['us'], steps=run))
                run = []
    return dict(psp=psp, name=name.split(b'\0', 1)[0].decode('ascii', 'replace'),
                dispatches=dispatches, windows_seen=seen, input_lost=lost,
                windows=view, input=events,
                pwb2=dict(counts=n, codes=codes, windows=windows, traces=traces,
                          irqs_seen=irqs, trace_slots=slots))


def frames(f):
    while True:
        raw = f.read(HEADER.size)
        if not raw:
            return
        if len(raw) != HEADER.size:
            raise ValueError('truncated frame header')
        if struct.unpack_from('<I', raw)[0] == 0x32425750:
            raw += exact(f, W2_HEADER.size - HEADER.size)
            yield w2_frame(f, raw)
            continue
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


def summary(fr):
    w = fr['pwb2']
    n = w['counts']
    total = fr['dispatches']
    print(f"  dispatches {total}")
    for m, name in enumerate(MODES):
        main, irq = n['dispatch'][m]
        if main or irq:
            print(f"    {name:4} main {main:12d} ({100*main/total:5.1f}%)  irq {irq:12d} ({100*irq/total:5.1f}%)")
    for m, name in enumerate(MODES):
        for ctx in range(2):
            rows = [(b, n['rep_n'][m][ctx][b], n['rep_sum'][m][ctx][b]) for b in range(W2_HIST)
                    if n['rep_n'][m][ctx][b]]
            if rows:
                txt = ' '.join(f"{1 << b}+:{c}/{s}" for b, c, s in rows)
                print(f"    retired gaps {name} {'irq' if ctx else 'main'}: {txt}")
    print('  hardware IRQs (vector: count native lost insns/handler us/handler; log2 histogram)')
    for v in range(256):
        if n['irq_n'][v]:
            guest = n['irq_n'][v] - n['irq_native'][v]
            done = max(1, guest - n['irq_lost'][v])
            hist = ' '.join(f"{1 << b}:{c}" for b, c in enumerate(n['irq_hist'][v]) if c)
            print(f"    {v:02X}: {n['irq_n'][v]} native={n['irq_native'][v]} lost={n['irq_lost'][v]} "
                  f"insns={n['irq_insns'][v] / done:.0f} us={n['irq_us'][v] / done:.0f}  [{hist}]")
    ints = sorted(((sum(n['ints'][v]), v) for v in range(256) if sum(n['ints'][v])), reverse=True)
    print('  software INTs: ' + ' '.join(
        f"{v:02X}:" + '/'.join(str(n['ints'][v][m]) for m in range(4)) for _, v in ints[:16]) +
        '  (RM/V86/PM16/PM32)')
    print(f"  CR0.PE main to-RM {n['cr0_pe'][0][0]} to-PM {n['cr0_pe'][0][1]}; "
          f"irq to-RM {n['cr0_pe'][1][0]} to-PM {n['cr0_pe'][1][1]}; other {n['cr0_other']}")
    ports = sorted(((a + b, p, a, b) for p, (a, b) in enumerate(n['io']) if a + b), reverse=True)
    print('  ports (in/out): ' + ' '.join(f"{p:03X}:{a}/{b}" for _, p, a, b in ports[:16]) +
          f"  far {n['io_far']}")
    print(f"  dictionary {n['dict_used']} codes, {n['dict_full']} misses")
    for i, t in enumerate(w['traces']):
        modes = collections.Counter(MODES[s['mode'] & 3] for s in t['steps'])
        flags = '|'.join(x for b, x in ((1, 'truncated'), (2, 'lost'), (4, 'done')) if t['flags'] & b)
        print(f"  trace {i}: vector {t['vector']:02X} insns={t['insns']} kept={len(t['steps'])} "
              f"us={(t['end_us'] - t['us']) % 2**32 if t['end_us'] else '-'} {flags} "
              f"modes={dict(modes)}")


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
                if 'pwb2' in frame:
                    w2 = frame['pwb2']['windows']
                    print(f"{frame['name']} PSP={frame['psp']:04X} dispatches={frame['dispatches']} "
                          f"windows={len(w2)}/{frame['windows_seen']} "
                          f"steps={sum(len(w['steps']) for w in w2)} "
                          f"(PM32 view: {len(windows)} runs, {steps} steps) "
                          f"input={len(frame['input'])} lost={frame['input_lost']}")
                else:
                    print(f"{frame['name']} PSP={frame['psp']:04X} "
                          f"dispatches={frame['dispatches']} windows={len(windows)}/{frame['windows_seen']} "
                          f"sampled_steps={steps} input={len(frame['input'])} lost={frame['input_lost']}")
                if 'pwb2' in frame:
                    summary(frame)
                if out:
                    print(json.dumps(frame, separators=(',', ':')), file=out)
    finally:
        if out:
            out.close()


if __name__ == '__main__':
    main()
