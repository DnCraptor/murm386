#!/usr/bin/env python3
"""Decoder for murm386 XLAT_STREAM_TRACE files (SD: 386/TRACEnn.BIN).

  st_decode.py TRACE00.BIN summary            whole file
  st_decode.py TRACE00.BIN inputs             per user action (click/key)
  st_decode.py TRACE00.BIN dump [--from S] [--to S]   record listing

Times are seconds since the first record. A record's t is the time of the
LAST occurrence merged into it; c/d/e of merged records are summed as the
firmware documents (src/fdos/xlat/stream_trace.h).
"""
import argparse
import collections
import signal
import struct
import sys

REC = struct.Struct('<BBBBIIIIIII')
MAGIC = 0x4352544d

T = ['HEADER', 'BURST', 'XRIP', 'PM32', 'PM32_SKIP', 'RM16', 'PM32_COMPILE',
     'PM32_EVICT', 'PM32_EVENT', 'RM16_COMPILE', 'RM16_EVICT', 'INT', 'NATIVE',
     'ESC', 'IRQ', 'CR0', 'INPUT', 'EXEC', 'SVC', 'FLUSH', 'DROP', 'PM32X', 'PM32H',
     'PM32F', 'IRQX']
TI = {n: i for i, n in enumerate(T)}
MODES = ['RM', 'V86', 'PM16', 'PM32']
PM32_EXIT = ['branch', 'budget', 'side', 'stop', '#DE', '#BR', 'CR0', 'transfer']
SIDE = ['', 'other', 'memory', 'code']
SKIP = {1: 'mode', 2: 'moment', 3: 'gate', 4: 'stack', 5: 'begin',
        16: 'precond', 17: 'wait', 18: 'cold', 19: 'compile-not-allowed', 20: 'IF=0',
        21: 'no-credit', 22: 'reject', 23: 'pass-wrap', 24: 'runtime', 25: 'lookup',
        26: 'range', 27: 'busy', 28: 'covered', 0: 'ok'}
PM32_RJ = ['ok', 'not-direct', 'decode', 'unsupported-insn', 'discover', 'emit', 'changed']
RM16_RJ = {0: 'ok', 1: 'covered', 2: 'start', 3: 'overlap', 4: 'interp', 5: 'noloop',
           6: 'emit', 7: 'full', 0xfc: 'nothing', 0xfd: 'unknown', 0xfe: 'deferred'}
SPACE = ['free', 'arena-full', 'no-descriptor', 'fragmented', 'slot-evict']
EVENTS = {1: 'cache-clear', 2: 'mpu-fault-epoch', 3: 'segment-model', 4: 'rebind',
          5: 'flush-request'}


class Rec:
    __slots__ = ('type', 'sub', 'nest', 'mode', 't', 'count', 'a', 'b', 'c', 'd', 'e', 'ts', 'lvl')

    def __init__(self, raw):
        (self.type, self.sub, self.nest, self.mode, self.t, self.count,
         self.a, self.b, self.c, self.d, self.e) = REC.unpack(raw)
        self.ts = 0.0
        self.lvl = 0


def load(path):
    data = open(path, 'rb').read()
    n = len(data) // REC.size
    recs = [Rec(data[i * REC.size:(i + 1) * REC.size]) for i in range(n)]
    if not recs or recs[0].type != 0 or recs[0].a != MAGIC:
        sys.exit('%s: not a murm386 stream trace' % path)
    # Unwrap the 32-bit microsecond clock. Merged records may be a little
    # out of order; a real wrap is a step back by more than half the range.
    # The header is written when the file opens, after the first records.
    first = recs[1].t if len(recs) > 1 else recs[0].t
    base, prev, t0 = 0, first, first
    for r in recs[1:]:
        if r.t < prev and prev - r.t > 0x80000000:
            base += 1 << 32
        elif r.t > prev and r.t - prev > 0x80000000:
            base -= 1 << 32
        prev = r.t
        r.ts = (r.t + base - t0) / 1e6
    # A DOS program runs inside the native INT 21h/4Bh handler of its
    # parent: its own code is at the native depth of its EXEC record.
    # lvl > 0: guest code run by a native handler that the program called.
    stack = []
    for r in recs[1:]:
        if r.type == T.index('EXEC'):
            if r.sub == 0:
                stack.append(r.nest & 15)
            elif stack:
                stack.pop()
        r.lvl = (r.nest & 15) - (stack[-1] if stack else 0)
    return recs[0], recs[1:]


def s32(v):
    return v - (1 << 32) if v & 0x80000000 else v


def name16(r):
    raw = struct.pack('<IIII', r.a, r.b, r.c, r.d)
    return raw.split(b'\0')[0].decode('latin-1')


def fmt(r):
    t, m = T[r.type] if r.type < len(T) else str(r.type), MODES[r.mode & 3]
    n = '' if r.count == 1 else ' x%d' % r.count
    irq = ' [irq]' if r.nest & 0x80 else ''
    nest = ' [native+%d]' % r.lvl if r.lvl > 0 else ''
    head = '%10.6f %-12s%s%s%s ' % (r.ts, t, n, irq, nest)
    if t == 'BURST':
        return head + '%s cs=%04x %08x insns=%d us=%d compile=%d%s%s' % (
            m, r.b, r.a, r.c, r.d, r.e, ' native' if r.sub & 1 else '',
            ' with-nested' if r.sub & 2 else '')
    if t == 'XRIP':
        return head + '%s cs=%04x %08x..%08x insns=%d us=%d%s%s' % (
            m, r.b, r.a, r.e, r.c, r.d, ' single' if r.sub & 1 else '',
            ' -handlers' if r.sub & 4 else '')
    if t == 'PM32':
        ex = r.sub & 15
        return head + '%08x -> %08x %s%s%s insns=%d us=%d%s' % (
            r.a, r.b, PM32_EXIT[ex] if ex < len(PM32_EXIT) else ex,
            (':' + SIDE[(r.sub >> 4) & 3]) if (r.sub >> 4) & 3 else '',
            ' newpass' if r.sub & 0x40 else '', r.c, r.d,
            (' side@%08x' % r.e) if r.e else '')
    if t == 'PM32_SKIP':
        why = SKIP.get(r.sub & 0x7f, r.sub)
        det = SKIP.get(r.b, r.b) if r.sub & 0x7f in (3, 5) else ''
        return head + '%s %08x %s %s%s' % (m, r.a, why, det, ' (continue)' if r.sub & 0x80 else '')
    if t == 'RM16':
        return head + '%04x:%04x -> %04x:%04x exit=%d insns=%d us=%d' % (
            r.a >> 16, r.a & 0xffff, r.b >> 16, r.b & 0xffff, r.sub, r.c, r.d)
    if t == 'PM32_COMPILE':
        e = r.e
        return head + '%08x %s arm=%d x86=%d us=%d victims=%d compact=%s space=%s live=%d' % (
            r.a, PM32_RJ[r.sub] if r.sub < len(PM32_RJ) else r.sub, r.b, r.d, r.c,
            e & 0xff, ['-', 'packed', 'refused'][(e >> 8) & 3], SPACE[(e >> 12) & 7]
            if ((e >> 12) & 7) < len(SPACE) else (e >> 12) & 15, e >> 16)
    if t == 'PM32_EVICT':
        return head + 'x86 %08x+%d pass=%d prev=%d arena=%d%s' % (
            r.a, r.b, r.c, r.d, r.e, ' (descriptor)' if r.sub else '')
    if t == 'PM32_EVENT':
        return head + '%s a=%08x b=%x' % (EVENTS.get(r.sub, r.sub), r.a, r.b)
    if t == 'RM16_COMPILE':
        return head + '%04x:%04x %s region=%d us=%d kind=%d' % (
            r.a >> 16, r.a & 0xffff, RM16_RJ.get(r.sub, r.sub), s32(r.b), r.c, r.d)
    if t == 'RM16_EVICT':
        return head + '%04x:%04x lo=%05x span=%d' % (r.a >> 16, r.a & 0xffff, r.b, r.c)
    if t == 'INT':
        return head + 'INT %02X %s ret=%08x eax=%08x ebx=%08x ecx=%08x edx=%08x' % (
            r.sub, m, r.a, r.b, r.c, r.d, r.e)
    if t == 'NATIVE':
        return head + 'INT %02X native ret=%08x eax=%08x->%08x us=%d%s' % (
            r.sub, r.a, r.b, r.e, r.c, (' unhandled=%d' % r.d) if r.d else '')
    if t == 'ESC':
        return head + 'BIOS stub %02X at %08x eax=%08x us=%d' % (r.sub, r.a, r.b, r.c)
    if t == 'IRQ':
        return head + 'vector %02X handler=%08x us=%d insns=%d suppressed=%d%s' % (
            r.sub, r.a, r.c, r.d, r.e & 0x7fffffff, ' LOST' if r.e & 0x80000000 else '')
    if t == 'CR0':
        return head + '%08x -> %08x at %04x:%08x' % (r.a, r.b, r.d, r.c)
    if t == 'INPUT':
        if r.sub == 1:
            return head + 'key %d %s' % (r.a, 'down' if r.b else 'up')
        return head + 'mouse dx=%d dy=%d dz=%d buttons=%d' % (s32(r.a), s32(r.b), s32(r.c), r.d)
    if t == 'EXEC':
        return head + '%s %s psp=%04x' % ('start' if r.sub == 0 else 'exit', name16(r), r.e)
    if t == 'SVC':
        return head + '%s us=%d (+%d us short ones)' % ('full' if r.sub else 'device', r.c, r.e)
    if t == 'FLUSH':
        return head + 'SD write %d bytes %d us, sync %d us, backlog %d, dropped %d' % (
            r.a, r.c, r.d, r.b, r.e)
    if t == 'PM32X':
        return head + '%08x -> %08x xip acc=%d miss=%d refill_us=%d' % (r.a, r.b, r.c, r.d, r.e)
    if t == 'PM32H':
        return head + '%08x -> %08x refills=%d vga=%d' % (r.a, r.b, r.c, r.d)
    if t == 'PM32F':
        return head + '%08x -> %08x io=%d fpu=%d system=%d' % (r.a, r.b, r.c, r.d, r.e)
    if t == 'IRQX':
        return head + 'handler=%08x cr0=%d xip acc=%d miss=%d ints=%d' % (r.a, r.b, r.c, r.d, r.e)
    if t == 'DROP':
        return head + '%d records lost (ring full)' % r.a
    return head + 'sub=%d a=%x b=%x c=%x d=%x e=%x' % (r.sub, r.a, r.b, r.c, r.d, r.e)


def page(lin):
    return lin & ~0xff


class Stats:
    def __init__(self):
        self.time = collections.Counter()       # category -> us
        self.insns = collections.Counter()
        self.count = collections.Counter()
        self.xrip_pc = collections.Counter()    # (mode, cs, page) -> us
        self.xrip_pc_n = collections.Counter()
        self.pm32_pc = collections.Counter()    # entry -> us
        self.pm32_exit = collections.Counter()  # (entry, exit, kind) -> count
        self.skip = collections.Counter()
        self.compile = collections.Counter()
        self.compile_us = collections.Counter()
        self.evict = 0
        self.evict_bytes = 0
        self.ints = collections.Counter()
        self.native = collections.Counter()
        self.native_n = collections.Counter()
        self.irq = collections.Counter()
        self.irq_n = collections.Counter()
        self.events = collections.Counter()
        self.cr0 = 0
        self.pm32x = collections.defaultdict(lambda: [0, 0, 0, 0, 0, 0, 0, 0])  # entry -> acc miss refill_us refills vga io fpu sys
        self.irqx = collections.defaultdict(lambda: [0, 0, 0, 0])  # handler -> cr0 acc miss ints
        self.first = self.last = None
        self.lost = 0

    def add(self, r):
        if self.first is None:
            self.first = r.ts
        self.last = r.ts
        t = T[r.type] if r.type < len(T) else '?'
        m = MODES[r.mode & 3]
        nested = r.lvl > 0
        if t in ('XRIP', 'PM32', 'RM16', 'NATIVE', 'ESC', 'BURST') and nested:
            # Guest code run by a native handler: inside that handler's time.
            return
        if t == 'BURST':
            self.time['burst ' + m] += r.d
            self.time['  of it compile'] += r.e
            self.insns['burst ' + m] += r.c
            self.count['burst'] += r.count
        elif t == 'XRIP':
            self.time['xrip ' + m] += r.d
            self.insns['xrip ' + m] += r.c
            self.count['xrip chunks'] += r.count
            k = (m, r.b, page(r.a))
            self.xrip_pc[k] += r.d
            self.xrip_pc_n[k] += r.c
        elif t == 'PM32':
            self.time['pm32 native'] += r.d
            self.insns['pm32 native'] += r.c
            self.count['pm32 runs'] += r.count
            self.pm32_pc[r.a] += r.d
            ex = r.sub & 15
            kind = PM32_EXIT[ex] if ex < len(PM32_EXIT) else str(ex)
            if (r.sub >> 4) & 3:
                kind += ':' + SIDE[(r.sub >> 4) & 3]
            self.pm32_exit[(r.a, r.b, kind)] += r.count
        elif t == 'PM32_SKIP':
            why = SKIP.get(r.sub & 0x7f, str(r.sub))
            if r.sub & 0x7f in (3, 5):
                why += '/' + SKIP.get(r.b, str(r.b))
            self.skip[(m, why)] += r.count
        elif t == 'RM16':
            self.time['rm16 native'] += r.d
            self.insns['rm16 native'] += r.c
        elif t == 'PM32_COMPILE':
            k = 'pm32 ' + (PM32_RJ[r.sub] if r.sub < len(PM32_RJ) else str(r.sub))
            self.compile[k] += r.count
            self.compile_us[k] += r.c
        elif t == 'RM16_COMPILE':
            k = 'rm16 ' + RM16_RJ.get(r.sub, str(r.sub))
            self.compile[k] += r.count
            self.compile_us[k] += r.c
        elif t == 'PM32_EVICT':
            self.evict += r.count
            self.evict_bytes += r.e
        elif t == 'PM32_EVENT':
            self.events[EVENTS.get(r.sub, str(r.sub))] += r.count
        elif t == 'INT':
            ah = (r.b >> 8) & 0xff
            self.ints[(r.sub, ah, m)] += r.count
        elif t == 'NATIVE':
            ah = (r.b >> 8) & 0xff
            self.native[(r.sub, ah)] += r.c
            self.native_n[(r.sub, ah)] += r.count
            self.time['native INT handlers'] += r.c
        elif t == 'ESC':
            self.native[('esc', r.sub)] += r.c
            self.native_n[('esc', r.sub)] += r.count
            self.time['native BIOS stubs'] += r.c
        elif t == 'IRQ':
            self.irq[r.sub] += r.c
            self.irq_n[r.sub] += r.count
            self.time['irq handlers (guest)'] += r.c
            self.insns['irq handlers (guest)'] += r.d
            self.lost += 1 if r.e & 0x80000000 else 0
        elif t == 'CR0':
            self.cr0 += r.count
        elif t == 'PM32X':
            v = self.pm32x[r.a]; v[0] += s32(r.c); v[1] += s32(r.d); v[2] += r.e
        elif t == 'PM32H':
            v = self.pm32x[r.a]; v[3] += r.c; v[4] += r.d
        elif t == 'PM32F':
            v = self.pm32x[r.a]; v[5] += r.c; v[6] += r.d; v[7] += r.e
        elif t == 'IRQX':
            v = self.irqx[r.a]; v[0] += r.b; v[1] += s32(r.c); v[2] += s32(r.d); v[3] += r.e
        elif t == 'SVC':
            self.time['device service' + (' full' if r.sub else '')] += r.c
            self.time['device service'] += r.e
            self.count['service'] += r.count
        elif t == 'FLUSH':
            self.time['trace SD write (artificial)'] += r.c + r.d

    def report(self, out, top=15):
        span = (self.last - self.first) if self.first is not None else 0
        out.write('  wall %.3f s\n' % span)
        out.write('  time (us, insns):\n')
        for k, v in sorted(self.time.items(), key=lambda kv: -kv[1]):
            ins = self.insns.get(k, 0)
            extra = ('  %10d insns  %.3f us/insn' % (ins, v / ins)) if ins else ''
            out.write('    %-30s %10d us  %5.1f%%%s\n' % (k, v, 100.0 * v / 1e6 / span if span else 0, extra))
        if self.compile:
            out.write('  compilations:\n')
            for k, v in self.compile.most_common():
                out.write('    %-30s %6d  %8d us\n' % (k, v, self.compile_us[k]))
        if self.evict or self.events:
            out.write('  pm32 evictions %d (%d arena bytes); events %s\n' % (
                self.evict, self.evict_bytes, dict(self.events)))
        if self.skip:
            out.write('  pm32 admission refusals:\n')
            for (m, why), v in self.skip.most_common(top):
                out.write('    %-5s %-34s %8d\n' % (m, why, v))
        if self.xrip_pc:
            out.write('  XRIP time by 256-byte page:\n')
            for (m, cs, pg), v in self.xrip_pc.most_common(top):
                out.write('    %-5s cs=%04x %08x %10d us %10d insns\n' % (m, cs, pg, v, self.xrip_pc_n[(m, cs, pg)]))
        if self.pm32_pc:
            out.write('  PM32 native time by entry (XIP cache, helpers):\n')
            for a, v in self.pm32_pc.most_common(top):
                x = self.pm32x.get(a)
                extra = ''
                if x:
                    extra = '  xip acc=%d miss=%d (%.1f%%) refill=%d/%dus vga=%d io=%d fpu=%d sys=%d' % (
                        x[0], x[1], 100.0 * x[1] / x[0] if x[0] else 0, x[3], x[2], x[4], x[5], x[6], x[7])
                out.write('    %08x %10d us%s\n' % (a, v, extra))
            tot = [sum(x[i] for x in self.pm32x.values()) for i in range(8)]
            if tot[0]:
                out.write('    all: xip acc=%d miss=%d (%.1f%%) refill=%d/%dus vga=%d io=%d fpu=%d sys=%d\n' % (
                    tot[0], tot[1], 100.0 * tot[1] / tot[0], tot[3], tot[2], tot[4], tot[5], tot[6], tot[7]))
            out.write('  PM32 exits:\n')
            for (a, b, k), v in self.pm32_exit.most_common(top):
                out.write('    %08x -> %08x %-14s %8d\n' % (a, b, k, v))
        if self.native:
            out.write('  native handlers (vector, AH):\n')
            for k, v in self.native.most_common(top):
                out.write('    %-12s %10d us %8d calls\n' % (k, v, self.native_n[k]))
        if self.ints:
            out.write('  software INTs (vector, AH, mode):\n')
            for (vec, ah, m), v in self.ints.most_common(top):
                out.write('    %02X AH=%02X %-5s %8d\n' % (vec, ah, m, v))
        if self.irq:
            out.write('  IRQ handlers:\n')
            for k, v in self.irq.most_common(top):
                out.write('    vector %02X %10d us %8d\n' % (k, v, self.irq_n[k]))
            for h, v in sorted(self.irqx.items(), key=lambda kv: -kv[1][1]):
                out.write('    handler %08x: CR0 writes %d, INTs %d, xip acc=%d miss=%d (%.1f%%)\n' % (
                    h, v[0], v[3], v[1], v[2], 100.0 * v[2] / v[1] if v[1] else 0))
            if self.lost:
                out.write('    (%d IRQs whose IRET was not seen)\n' % self.lost)
        if self.cr0:
            out.write('  CR0 writes (mode switches): %d\n' % self.cr0)


def main():
    signal.signal(signal.SIGPIPE, signal.SIG_DFL)
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('file')
    ap.add_argument('cmd', choices=['summary', 'inputs', 'dump'])
    ap.add_argument('--from', dest='t0', type=float, default=None)
    ap.add_argument('--to', dest='t1', type=float, default=None)
    ap.add_argument('--top', type=int, default=15)
    args = ap.parse_args()
    head, recs = load(args.file)
    out = sys.stdout
    sel = [r for r in recs if (args.t0 is None or r.ts >= args.t0) and (args.t1 is None or r.ts <= args.t1)]
    if args.cmd == 'dump':
        for r in sel:
            out.write(fmt(r) + '\n')
        return
    if args.cmd == 'summary':
        out.write('%d records, ring %d, %.3f s\n' % (len(recs), head.count, recs[-1].ts if recs else 0))
        for r in recs:
            if r.type in (TI['EXEC'], TI['DROP']):
                out.write(fmt(r) + '\n')
        st = Stats()
        for r in sel:
            st.add(r)
        st.report(out, args.top)
        return
    # inputs: a mouse button press or a key press starts an action; it lasts
    # until the next action (or the end of the selection).
    starts = []
    buttons = 0
    for i, r in enumerate(sel):
        if r.type == TI['INPUT']:
            if r.sub == 2:
                pressed = r.d & ~buttons
                buttons = r.d
                if pressed:
                    starts.append((i, 'mouse buttons %d' % r.d))
            elif r.b == 1:
                starts.append((i, 'key %d' % r.a))
    if not starts:
        out.write('no keyboard or mouse button input in the selection\n')
        return
    for n, (i, what) in enumerate(starts):
        j = starts[n + 1][0] if n + 1 < len(starts) else len(sel)
        st = Stats()
        for r in sel[i:j]:
            st.add(r)
        out.write('=== %.3f s: %s (until %.3f s)\n' % (sel[i].ts, what, sel[j - 1].ts))
        st.report(out, args.top)


if __name__ == '__main__':
    main()
