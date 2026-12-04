#!/usr/bin/env python3
"""Build MODEBENCH: a fixed-work RM16/PM16/PM32 + IRQ-path surrogate from
a PWB2 workload capture (GEOSCAPE frame). GNU x86 as/ld/objcopy/objdump/nm,
Python 3 and the unicorn module (host verification). No original game code
is executed; see README.md."""
import argparse
import collections
import hashlib
import importlib.util
import json
import math
import pathlib
import re
import struct
import subprocess
import tempfile

HERE = pathlib.Path(__file__).resolve().parent
PARSER = HERE.parent / 'xlat_test' / 'read_pm32_workload.py'
PHASES = ('RM16 ', 'PM16 ', 'PM32 ', 'IRQ  ', 'MIX  ')
KIND = (0, 0, 0, 1, 2)
OUTER = 8              # passes over all graphs of a main phase
CYCLE = 32             # IRQ chain types are scheduled in a fixed cycle
IRQ_TIMEOUT = 1092     # BIOS ticks (60 s) without the IRQ phase completing
SCRATCH = {'main': 4096, 'irq': 1024}
MARGIN = {'main': 64, 'irq': 16}   # interrupt frame + handler pushes below SP
PREFIXES = {'addr32', 'addr16', 'data32', 'data16', 'lock', 'cs', 'ds', 'es', 'ss',
            'fs', 'gs', 'notrack', 'bnd', 'rex'}
SREGS = ('ds', 'es', 'fs', 'gs', 'ss', 'cs')


def run(*args, **kw):
    return subprocess.run(args, check=True, **kw)


def load_parser():
    spec = importlib.util.spec_from_file_location('pwb', PARSER)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def read_frame(path, name):
    mod = load_parser()
    with open(path, 'rb') as f:
        fs = [x for x in mod.frames(f)
              if x['name'].upper().split('\\')[-1] == name and 'pwb2' in x]
    if len(fs) != 1:
        raise ValueError(f'need exactly one PWB2 {name} frame, found {len(fs)}')
    return fs[0]


def mode_class(mode):
    m = mode & 3
    return 'pm32' if m == 3 else 'pm16' if m == 2 else 'rm'


def decode(codes, tmp):
    """First instruction of each dictionary entry, 16- or 32-bit."""
    result = {}
    for bits in (16, 32):
        keys = sorted({c['code'] for c in codes if c['code'] and
                       (mode_class(c['mode']) == 'pm32') == (bits == 32)})
        if not keys:
            continue
        src = tmp / f'decode{bits}.s'
        src.write_text('\n'.join(f'.section .text.s{i},"ax"\n.byte ' + ','.join(
            '0x' + k[j:j + 2] for j in range(0, len(k), 2)) for i, k in enumerate(keys)) + '\n')
        obj = tmp / f'decode{bits}.o'
        run('as', '--32', str(src), '-o', str(obj))
        out = run('objdump', '-d', '-Mintel' + (',i8086' if bits == 16 else ''),
                  '--insn-width=16', str(obj), capture_output=True, text=True).stdout
        idx = None
        for line in out.splitlines():
            m = re.fullmatch(r'Disassembly of section .text.s(\d+):', line)
            if m:
                idx = int(m[1])
                continue
            if idx is not None:
                m = re.match(r'\s*0:\s*((?:[a-f0-9]{2} )+)\s*(.*)', line)
                if m:
                    asm = m[2].strip()
                    if not asm or '(bad)' in asm or asm.startswith('.byte'):
                        asm = 'generic'
                    result[(bits, keys[idx])] = (len(m[1].split()), asm)
                    idx = None
    return result


def split_asm(asm):
    """Mnemonic without prefixes, operand text."""
    words = asm.split()
    while len(words) > 1 and words[0] in PREFIXES:
        words = words[1:]
    m = words[0] if words else 'generic'
    if m in PREFIXES:
        m = 'generic'
    # Segment overrides in memory operands are not segment-register operands.
    return m, re.sub(r'\b[cdefgs]s:', '', ' '.join(words[1:]))


def control(m):
    return m.startswith(('j', 'loop', 'call', 'ret', 'int', 'iret', 'lcall', 'ljmp')) or m == 'hlt'


def steps_of(raw, codes, decoded):
    """PWB2 steps -> (ip, seg, n, asm, retired, mode). Steps without
    dictionary bytes get pseudo addresses: sequential within the unknown
    run, keyed by the preceding known instruction, so that a loop through
    the same unknown code maps to the same fragments."""
    out = []
    pseudo = 0xf0000000
    for s in raw:
        if out and out[-1][3] != 'generic':
            pseudo = 0xf0000000 | (out[-1][0] * 2654435761 & 0x0fff0000)
        mode = mode_class(s['mode'])
        bits = 32 if mode == 'pm32' else 16
        c = codes[s['code']] if s['code'] != 0xffff else None
        seg = 1 if mode == 'pm32' and s['mode'] & 4 else 0
        if c and c['code'] and mode_class(c['mode']) == mode:
            n, asm = decoded[(bits, c['code'])]
            out.append((c['linear'], seg, n, asm, s['retired'], mode))
        else:
            out.append((pseudo, seg, 16, 'generic', s['retired'], mode))
            pseudo += 16
    return collapse_rep(out)


def collapse_rep(steps):
    """XRIP dispatches a REP string instruction once per element: the
    capture shows a run of steps at the same address. Replay such a run
    as one REP with the captured element count ('#n' after the text);
    a single dispatch that retired several elements (bulk path) gets the
    retired distance to the next step."""
    out = []
    i = 0
    while i < len(steps):
        s = steps[i]
        if not split_asm(s[3])[0].startswith('rep'):
            out.append(s)
            i += 1
            continue
        j = i
        while j + 1 < len(steps) and steps[j + 1][0] == s[0] and steps[j + 1][5] == s[5]:
            j += 1
        n = j - i + 1
        if j + 1 < len(steps):
            n = max(n, (steps[j + 1][4] - s[4]) % 2 ** 32)
        out.append(s[:3] + (f'{s[3]}#{n}',) + s[4:])
        i = j + 1
    return out


def graph(steps):
    """PMBENCH fragment graph: split at observed entries, control transfers,
    retired-counter discontinuities and segment-model changes."""
    def brk(a, b):
        return (control(split_asm(a[3])[0]) or a[0] + a[2] != b[0] or a[1] != b[1] or
                (b[4] - a[4]) % 2 ** 32 != 1)
    leaders = {(steps[0][0], steps[0][1])}
    for a, b in zip(steps, steps[1:]):
        if brk(a, b):
            leaders.add((b[0], b[1]))
    parts = []
    start = 0
    for i in range(1, len(steps)):
        a, b = steps[i - 1:i + 1]
        if (b[0], b[1]) in leaders or brk(a, b):
            parts.append(steps[start:i])
            start = i
    parts.append(steps[start:])
    nodes, ids, path = [], {}, []
    for part in parts:
        key = tuple(t[:4] for t in part)
        if key not in ids:
            ids[key] = len(nodes)
            nodes.append(key)
        path.append(ids[key])
    edges = [[] for _ in nodes]
    for a, b in zip(path, path[1:] + [-1]):
        if b not in edges[a]:
            edges[a].append(b)
    if max(len(e) for e in edges) > 256:
        raise ValueError('fragment with more than 256 successors')
    routes = [edges[a].index(b) for a, b in zip(path, path[1:] + [-1]) if len(edges[a]) > 1]
    route = iter(routes)
    node = path[0]
    actual = []
    while node != -1:
        actual.append(node)
        if len(actual) > len(path):
            raise ValueError('graph does not terminate')
        e = edges[node]
        node = e[next(route) if len(e) > 1 else 0]
    assert actual == path and next(route, None) is None
    return nodes, edges, path, routes


def width(asm, operand, default):
    if 'BYTE PTR' in asm or re.search(r'\b[abcd][lh]\b', operand):
        return 8
    if 'DWORD PTR' in asm or re.search(r'\be(ax|bx|cx|dx|si|di|sp|bp)\b', operand):
        return 32
    if 'WORD PTR' in asm or re.search(r'\b(ax|bx|cx|dx|si|di|sp|bp)\b', operand):
        return 16
    return default


def stack_delta(m, asm, operand, bits):
    """Bytes popped (+) or pushed (-) by the synthetic stack operation."""
    w = width(asm, operand, bits)
    if m in ('push', 'pop'):
        if w == 8 or any(re.search(rf'\b{s}\b', operand) for s in SREGS):
            w = bits
        return -w // 8 if m == 'push' else w // 8
    if m in ('pushf', 'pushfd', 'pushfw', 'popf', 'popfd', 'popfw', 'enter', 'leave'):
        w = 32 if m.endswith('d') else 16 if m.endswith('w') else bits
        return -w // 8 if m in ('pushf', 'pushfd', 'pushfw', 'enter') else w // 8
    if m in ('pusha', 'pushad', 'pushaw', 'popa', 'popad', 'popaw'):
        w = 32 if m.endswith('d') else 16 if m.endswith('w') else bits
        return -w if m.startswith('push') else w
    return 0


class Emit:
    """Synthetic equivalents on bounded scratch memory. 16-bit code uses
    [bx+ofs] (BX = scratch offset, DS = image data); 32-bit code uses
    [ebx+label+ofs] (EBX = linear base, flat DS; or 0 with SEL_REL)."""

    def __init__(self, bits, mode, ctx, repc):
        self.bits, self.mode, self.ctx, self.repc = bits, mode, ctx, repc
        self.lines = []
        self.stats = collections.Counter()
        self.scratch = f'scratch_{ctx}'
        self.size = SCRATCH[ctx]

    def add(self, *ls):
        self.lines.extend(ls)

    def regs(self, w):
        return {8: ('al', 'dl', 'BYTE'), 16: ('ax', 'dx', 'WORD'), 32: ('eax', 'edx', 'DWORD')}[w]

    def mem(self, typ, ofs):
        if self.bits == 16:
            return f'{typ} PTR [bx+{ofs}]'
        return f'{typ} PTR [ebx+{self.scratch}+{ofs}]'

    def addr(self, reg, extra):
        if self.bits == 16:
            self.add(f'    mov {reg[1:] if reg.startswith("e") else reg},OFFSET FLAT:{self.scratch}+{extra}')
        else:
            self.add(f'    lea {reg},[ebx+{self.scratch}+{extra}]')

    def string(self, m, operand, rep, count=None):
        w = width(operand, '', 0) or 8
        suffix = {8: 'b', 16: 'w', 32: 'd'}[w]
        base = {'ins': 'stos', 'outs': 'lods'}.get(m, m)
        half = self.size // 2
        self.addr('esi', 0)
        self.addr('edi', half)
        if rep:
            n = max(1, min(count or self.repc, half // (w // 8)))
            pre = 'repz ' if base in ('cmps', 'scas') else 'rep '
            self.add(f'    mov {"cx" if self.bits == 16 else "ecx"},{n}', f'    {pre}{base}{suffix}')
        else:
            self.add(f'    {base}{suffix}')

    def op(self, ip, asm):
        bits = self.bits
        asm, _, count = asm.partition('#')
        count = int(count) if count else None
        m, operand = split_asm(asm)
        if control(m):
            # Destinations are replayed by graph edges, not guest addresses.
            return
        self.stats[m] += 1
        w = width(asm, operand, bits)
        ra, rd, typ = self.regs(w)
        ofs = (ip * 2654435761 & 0xffffffff) % (self.size - 16)
        p = self.mem(typ, ofs)
        memop = 'PTR' in operand
        dst = memop and 'PTR' in operand.split(',', 1)[0]
        first = operand.split(',', 1)[0].strip()
        pm = self.mode != 'rm'
        dflt = self.regs(bits)
        sreg_dst = first in SREGS

        def generic():
            self.stats['~generic'] += 1
            g = (ip >> 4) % 4
            a, d, t = dflt
            q = self.mem(t, ofs)
            self.add((f'    mov {a},{q}', f'    add {a},{d}', f'    mov {q},{a}', f'    cmp {a},{d}')[g])

        def reload(s):
            if s in ('ds', 'es', 'fs', 'gs'):
                self.add(f'    push {s}', f'    pop {s}')

        if m == 'generic':
            generic()
        elif m in ('mov', 'add', 'sub', 'cmp', 'test', 'and', 'or', 'xor', 'adc', 'sbb', 'xchg'):
            if m == 'mov' and sreg_dst:
                reload(first)
            elif m == 'mov' and re.search(r'\b(cr\d|dr\d|tr\d)\b', operand):
                if re.match(r'(cr|dr|tr)\d', first):
                    generic()
                elif 'cr' in operand:
                    self.add('    push eax', '    mov eax,cr0', '    pop eax')
                else:
                    generic()
            elif m == 'mov' and any(re.search(rf'\b{s}\b', operand) for s in SREGS):
                a, d, t = self.regs(16)
                self.add(f'    mov {self.mem("WORD", ofs)},{a}' if dst else f'    mov {a},{d}')
            else:
                if m in ('adc', 'sbb'):
                    self.add('    clc')
                if memop:
                    self.add(f'    {m} {p},{ra}' if dst else f'    {m} {ra},{p}')
                else:
                    self.add(f'    {m} {ra},{rd}')
        elif m in ('inc', 'dec', 'neg', 'not'):
            self.add(f'    {m} ' + (p if memop else ra))
        elif m in ('movsx', 'movzx'):
            src = 8 if 'BYTE PTR' in asm or re.search(r',\s*[abcd][lh]\b', operand) else 16
            dreg = 'eax' if re.match(r'e', first) or bits == 32 and not re.match(r'[abcd]x|[sd]i|[sb]p', first) else 'ax'
            if dreg == 'ax' and src == 16:
                src = 8
            s = self.mem('BYTE' if src == 8 else 'WORD', ofs) if memop else ('dl' if src == 8 else 'dx')
            self.add(f'    {m} {dreg},{s}')
        elif m in ('push', 'pushf', 'pushfd', 'pushfw', 'enter'):
            d = stack_delta(m, asm, operand, bits)
            self.add(f'    push {"eax" if d == -4 else "ax"}')
        elif m in ('pop', 'popf', 'popfd', 'popfw', 'leave'):
            d = stack_delta(m, asm, operand, bits)
            self.add(f'    pop {"eax" if d == 4 else "ax"}')
            if m == 'pop' and first in SREGS:
                reload(first)
        elif m in ('pusha', 'pushad', 'pushaw'):
            d = stack_delta(m, asm, operand, bits)
            self.add(*[f'    push {"eax" if d == -32 else "ax"}'] * 8)
        elif m in ('popa', 'popad', 'popaw'):
            d = stack_delta(m, asm, operand, bits)
            if bits == 16:
                self.add('    mov si,sp', f'    mov {"eax" if d == 32 else "ax"},[si+{d - d // 8}]', f'    add sp,{d}')
            else:
                self.add(f'    mov {"eax" if d == 32 else "ax"},[esp+{d - d // 8}]', f'    add esp,{d}')
        elif m == 'lea':
            self.add('    lea ax,[bx+si+17]' if bits == 16 and w != 32 else '    lea eax,[eax+edx*4+17]')
        elif m in ('les', 'lds', 'lfs', 'lgs', 'lss'):
            a, d, t = self.regs(16)
            self.add(f'    mov {a},{self.mem("WORD", ofs)}')
            reload({'les': 'es', 'lds': 'ds', 'lfs': 'fs', 'lgs': 'gs'}.get(m, ''))
        elif m == 'imul':
            self.add('    imul dl' if w == 8 else f'    imul {ra},{rd}')
        elif m == 'mul':
            self.add(f'    mul {rd}')
        elif m == 'idiv':
            self.add(*(('    cdq', '    mov ecx,7', '    idiv ecx') if w == 32 else
                       ('    cwd', '    mov cx,7', '    idiv cx')))
        elif m == 'div':
            self.add(*(('    xor edx,edx', '    mov ecx,7', '    div ecx') if w == 32 else
                       ('    xor dx,dx', '    mov cx,7', '    div cx')))
        elif m in ('shl', 'shr', 'sar', 'sal', 'rol', 'ror', 'rcl', 'rcr'):
            if m in ('rcl', 'rcr'):
                self.add('    clc')
            self.add(f'    {"shl" if m == "sal" else m} {ra},1')
        elif m in ('shld', 'shrd'):
            self.add(f'    {m} {"eax,edx" if w == 32 else "ax,dx"},3')
        elif m in ('cbw', 'cwde', 'cwd', 'cdq', 'aam', 'aad', 'daa', 'das', 'aaa', 'aas',
                   'lahf', 'sahf', 'clc', 'stc', 'cmc', 'cld', 'xlat'):
            self.add(f'    {m}')
        elif m in ('cli', 'sti', 'std'):
            self.add('    cmc')
        elif m in ('nop', 'fwait', 'wait'):
            self.add('    nop')
        elif m in ('rep', 'repz', 'repe', 'repnz', 'repne'):
            sm, so = split_asm(operand) if operand else ('generic', '')
            if sm in ('movs', 'stos', 'lods', 'scas', 'cmps', 'ins', 'outs'):
                self.string(sm, so, True, count)
            else:
                generic()
        elif m in ('movs', 'stos', 'lods', 'scas', 'cmps', 'ins', 'outs'):
            self.string(m, operand, False)
        elif m == 'in':
            # A real port read (I/O exit cost), result replaced from RAM.
            port = re.search(r',\s*0x([0-9a-f]+)$', operand)
            port = int(port[1], 16) if port else (0x388 if (ip >> 3) % 8 < 3 else 0x3da)
            if port not in (0x3da, 0x388, 0x201, 0x61):
                port = 0x3da
            self.add('    push edx', f'    mov dx,{port}', '    in al,dx', '    pop edx',
                     f'    mov al,{self.mem("BYTE", ofs)}')
        elif m == 'out':
            self.add(f'    mov {self.mem("BYTE", ofs)},al')
        elif m in ('lar', 'lsl', 'verr', 'verw'):
            if pm:
                self.add('    push eax', '    mov ax,ds',
                         '    verr ax' if m.startswith('ver') else f'    {m} eax,eax', '    pop eax')
            else:
                generic()
        elif m == 'smsw':
            self.add('    push eax', '    smsw ax', '    pop eax')
        elif m.startswith('set'):
            self.add(f'    {m} al')
        elif m.startswith('cmov'):
            self.add(f'    {m} eax,edx')
        elif m in ('bt', 'bts', 'btr', 'btc'):
            self.add(f'    {m} {"eax" if w == 32 else "ax"},3')
        elif m in ('bsf', 'bsr'):
            self.add(f'    {m} {"eax,edx" if w == 32 else "ax,dx"}')
        elif m in ('xadd', 'cmpxchg'):
            self.add(f'    {m} {ra},{rd}')
        elif m == 'bswap':
            self.add('    bswap eax')
        elif m.startswith('f'):
            self.add('    fld1', '    fstp st(0)')
        else:
            generic()


class Segment:
    def __init__(self, name, mode, ctx, steps, g, repc):
        self.name, self.mode, self.ctx, self.steps = name, mode, ctx, steps
        self.bits = 32 if mode == 'pm32' else 16
        self.nodes, self.edges, self.path, self.routes = g
        self.repc = repc
        # Captured dispatches replayed per call (a collapsed REP counts n).
        self.weight = sum(int(t[3].partition('#')[2] or 1) for t in steps)
        depth = low = high = 0
        for t in steps:
            m, operand = split_asm(t[3])
            if not control(m):
                depth += stack_delta(m, t[3], operand, self.bits)
                high = max(high, depth)
                low = min(low, depth)
        self.high, self.low = high, -low


def runs(steps, ctx):
    """Split into same-mode runs (main: IRQ depth 0 only)."""
    out = []
    cur = []
    for s, raw in steps:
        ok = (raw['depth'] == 0) if ctx == 'main' else True
        if cur and (not ok or s[5] != cur[-1][5]):
            out.append(cur)
            cur = []
        if ok:
            cur.append(s)
    if cur:
        out.append(cur)
    return out


def rep_counts(counts):
    """Mean REP iterations per (mode, ctx) from the retired-gap histograms."""
    out = {}
    for mi, mode in ((0, 'rm'), (2, 'pm16'), (3, 'pm32')):
        for ctx in range(2):
            n = sum(counts['rep_n'][mi][ctx]) + (sum(counts['rep_n'][1][ctx]) if mi == 0 else 0)
            s = sum(counts['rep_sum'][mi][ctx]) + (sum(counts['rep_sum'][1][ctx]) if mi == 0 else 0)
            out[(mode, 'irq' if ctx else 'main')] = max(4, min(512, round(s / n))) if n else 16
    return out


def build_model(frame, decoded, args):
    w = frame['pwb2']
    codes = w['codes']
    counts = w['counts']
    repc = rep_counts(counts)
    segs = {}
    keys = {}

    def segment(mode, ctx, steps):
        g = graph(steps)
        key = (mode, ctx, tuple(g[0]), tuple(g[2]), tuple(g[3]))
        if key not in keys:
            name = f's_{mode}_{ctx}_{len(segs)}'
            keys[key] = name
            segs[name] = Segment(name, mode, ctx, steps, g, repc[(mode, ctx)])
        return segs[keys[key]]

    main = collections.defaultdict(list)
    for win in w['windows']:
        st = list(zip(steps_of(win['steps'], codes, decoded), win['steps']))
        for r in runs(st, 'main'):
            main[r[0][5]].append(segment(r[0][5], 'main', r))
    timer = [t for t in w['traces'] if t['vector'] == args.irq_vector and t['steps']]
    if not timer:
        raise ValueError(f'no IRQ traces for vector {args.irq_vector:02X}')
    chains = []
    for t in timer:
        st = list(zip(steps_of(t['steps'], codes, decoded), t['steps']))
        rs = runs(st, 'irq')
        chains.append(dict(segs=[segment(r[0][5], 'irq', r) for r in rs],
                           insns=t['insns'] if t['flags'] & 4 else len(t['steps']),
                           steps=len(t['steps'])))
        # The RM16 phase also runs the reflected real-mode IRQ code (BIOS,
        # DOS extender stubs) with IF=1: GEOSCAPE executes about twice as
        # many RM instructions inside IRQs as in its main context.
        for r in rs:
            if r[0][5] == 'rm':
                s = segment('rm', 'main', r)
                if s not in main['rm']:
                    main['rm'].append(s)
    for mode in ('rm', 'pm16', 'pm32'):
        if not main[mode]:
            raise ValueError(f'no main {mode} samples in the capture')
    # Weight each trace by the handler-length histogram (nearest in log2).
    hist = counts['irq_hist'][args.irq_vector]
    weight = [0.0] * len(chains)
    for b, n in enumerate(hist):
        if n:
            d = [abs(math.log2(max(c['insns'], 1)) - (b + 0.5)) for c in chains]
            weight[d.index(min(d))] += n
    total = sum(weight) or 1
    quota = [max(1, x * CYCLE / total) for x in weight]
    alloc = [int(q) for q in quota]
    for i in sorted(range(len(quota)), key=lambda i: alloc[i] - quota[i]):
        if sum(alloc) >= CYCLE:
            break
        alloc[i] += 1
    while sum(alloc) > CYCLE:
        alloc[alloc.index(max(alloc))] -= 1
    # Spread the types evenly over the cycle (deterministic).
    cycle = sorted((((k + 0.5) / a, i) for i, a in enumerate(alloc) for k in range(a)))
    cycle = [i for _, i in cycle]
    for c, a in zip(chains, alloc):
        c['per_cycle'] = a
    # Main work rounds.
    phases = {}
    for mode, target in (('rm', args.rm), ('pm16', args.pm16), ('pm32', args.pm32)):
        unit = sum(s.weight for s in main[mode])
        r = max(1, round(target / (OUTER * unit)))
        phases[mode] = dict(rounds=r, calls=OUTER * r * len(main[mode]), steps=OUTER * r * unit)
    share = {m: counts['dispatch'][i][0] for i, m in ((0, 'rm'), (2, 'pm16'), (3, 'pm32'))}
    share['rm'] += counts['dispatch'][1][0]
    tot = sum(share.values())
    mix = {}
    for mode in ('rm', 'pm16', 'pm32'):
        unit = sum(s.weight for s in main[mode])
        r = max(1, round(args.mix * share[mode] / tot / (args.mix_chunks * unit)))
        mix[mode] = dict(rounds=r, calls=args.mix_chunks * r * len(main[mode]),
                         steps=args.mix_chunks * r * unit)
    chain_steps = sum(sum(s.weight for s in chains[i]['segs']) for i in cycle) / CYCLE
    return dict(segs=segs, main=main, chains=chains, cycle=cycle, phases=phases, mix=mix,
                repc=repc, chain_steps=chain_steps, share=share)


def emit_segment(seg, out16, out32, stats):
    bits = seg.bits
    e = Emit(bits, seg.mode, seg.ctx, seg.repc)
    ctx = seg.ctx
    pref = seg.name
    stk = f'stack{bits}_{ctx}'
    if bits == 16:
        e.add(f'{pref}:', '    push bx', '    push bp', '    push si', '    push di',
              f'    mov word ptr [saved_sp16_{ctx}],sp')
        for i in range(0, seg.high, 4):
            e.add(f'    mov dword ptr [{stk}_start+{i}],0x{(0x12345678 + i) & 0xffffffff:08x}')
        e.add(f'    mov sp,OFFSET FLAT:{stk}_start', f'    mov bx,OFFSET FLAT:scratch_{ctx}',
              f'    mov bp,OFFSET FLAT:route_{pref}')
    else:
        e.add(f'{pref}:', '    push ebx', '    push ebp', '    push esi', '    push edi',
              f'    mov dword ptr [ebx+saved_sp32_{ctx}],esp')
        for i in range(0, seg.high, 4):
            e.add(f'    mov dword ptr [ebx+{stk}_start+{i}],0x{(0x12345678 + i) & 0xffffffff:08x}')
        e.add(f'    lea esp,[ebx+{stk}_start]', f'    lea ebp,[ebx+route_{pref}]')
    e.add('    mov eax,0x31415926', '    mov edx,0x27182818', '    mov ecx,0x10203040',
          '    mov esi,0x0f1e2d3c', '    mov edi,0x4b5a6978', '    cmp eax,edx')

    def model(old, new):
        if bits == 16 or old == new:
            return
        e.add('    push eax')
        if new:
            e.add('    mov ax,SEL_REL', '    mov ds,ax', '    mov es,ax', '    mov ebx,0')
        else:
            e.add('    mov ebx,dword ptr [linear_base]', '    mov ax,SEL_DATA', '    mov ds,ax', '    mov es,ax')
        e.add('    pop eax')
    model(0, seg.nodes[seg.path[0]][0][1])
    e.add(f'    jmp {pref}_n{seg.path[0]}')
    bp = 'bp' if bits == 16 else 'ebp'
    cx = 'cx' if bits == 16 else 'ecx'
    for ni, node in enumerate(seg.nodes):
        e.add(f'{pref}_n{ni}:')
        for ip, _, _, asm in node:
            e.op(ip, asm)
        ed = seg.edges[ni]
        # Direct jumps; a stub only where the segment model changes. A
        # two-way node tests its route byte like one conditional branch.
        stubs = []
        labels = []
        for k, target in enumerate(ed):
            tm = seg.nodes[target][0][1] if target != -1 else 0
            if bits == 32 and tm != node[0][1]:
                stubs.append((k, target))
                labels.append(f'{pref}_e{ni}_{k}')
            else:
                labels.append(f'{pref}_n{target}' if target != -1 else f'{pref}_end')
        if len(ed) == 2:
            e.add(f'    inc {bp}', f'    cmp byte ptr [{bp}-1],0', f'    je {labels[0]}')
        elif len(ed) > 2:
            e.add(f'    movzx {cx},byte ptr [{bp}]', f'    inc {bp}')
            for k in range(len(ed) - 1):
                e.add(f'    cmp {cx},{k}', f'    je {labels[k]}')
        if labels[-1] != f'{pref}_n{ni + 1}' or stubs:
            e.add(f'    jmp {labels[-1]}')
        for k, target in stubs:
            e.add(f'{pref}_e{ni}_{k}:')
            model(node[0][1], seg.nodes[target][0][1] if target != -1 else 0)
            e.add(f'    jmp {pref}_n{target}' if target != -1 else f'    jmp {pref}_end')
    m = '' if bits == 16 else 'ebx+'
    e.add(f'{pref}_end:')
    if bits == 16:
        e.add(f'    cmp bp,OFFSET FLAT:route_{pref}+{len(seg.routes)}')
    else:
        e.add(f'    lea edx,[ebx+route_{pref}+{len(seg.routes)}]', '    cmp ebp,edx')
    e.add(f'    je {pref}_route_ok', f'    inc dword ptr [{m}route_err_{ctx}]', f'{pref}_route_ok:',
          f'    rol dword ptr [{m}ck_{ctx}],7', f'    xor dword ptr [{m}ck_{ctx}],eax',
          f'    add dword ptr [{m}ck_{ctx}],ecx', f'    inc dword ptr [{m}calls_{ctx}]')
    if bits == 16:
        e.add(f'    mov sp,word ptr [saved_sp16_{ctx}]', '    pop di', '    pop si', '    pop bp', '    pop bx', '    ret')
        out16.extend(e.lines)
    else:
        e.add(f'    mov esp,dword ptr [ebx+saved_sp32_{ctx}]', '    pop edi', '    pop esi', '    pop ebp', '    pop ebx', '    ret')
        out32.extend(e.lines)
    stats.update(e.stats)


def emit_driver(name, segs, rounds, outer, bits):
    lines = [f'{name}:']
    cx = 'cx' if bits == 16 else 'ecx'
    for o in range(outer):
        for s in segs:
            lab = f'{name}_{o}_{s.name}'
            lines += [f'    mov {cx},{rounds}', f'{lab}:', f'    push {cx}', f'    call {s.name}',
                      f'    pop {cx}', f'    dec {cx}', f'    jnz {lab}']
    lines.append('    ret')
    return lines


def make_source(model, args, expect, irq_expect):
    segs, main, chains = model['segs'], model['main'], model['chains']
    c16, c32, stats = [], [], collections.Counter()
    for s in segs.values():
        emit_segment(s, c16, c32, stats)
    ph, mx = model['phases'], model['mix']
    c16 += emit_driver('drv_rm_main', main['rm'], ph['rm']['rounds'], OUTER, 16)
    c16 += emit_driver('drv_pm16_main', main['pm16'], ph['pm16']['rounds'], OUTER, 16)
    c16 += emit_driver('drv_rm_mix', main['rm'], mx['rm']['rounds'], 1, 16)
    c16 += emit_driver('drv_pm16_mix', main['pm16'], mx['pm16']['rounds'], 1, 16)
    c32 += emit_driver('drv_pm32_main', main['pm32'], ph['pm32']['rounds'], OUTER, 32)
    c32 += emit_driver('drv_pm32_mix', main['pm32'], mx['pm32']['rounds'], 1, 32)
    # IRQ chain: fixed cycle of trace types, mode switches as captured.
    c32 += ['irq_chain:', '    mov eax,dword ptr [ebx+irq_runs]', '    inc dword ptr [ebx+irq_runs]',
            '    xor edx,edx', f'    mov ecx,{CYCLE}', '    div ecx',
            '    movzx eax,byte ptr [ebx+irq_cycle+edx]', '    mov dword ptr [ebx+irq_type],eax',
            '    lea edi,[ebx+scratch_irq]', f'    mov ecx,{SCRATCH["irq"] // 4}',
            '    mov eax,0x2468ace0', '    rep stosd', '    mov dword ptr [ebx+ck_irq],0',
            '    mov eax,dword ptr [ebx+irq_type]']
    for i in range(len(chains)):
        c32 += [f'    cmp eax,{i}', f'    je chain_{i}']
    c32.append('    jmp chain_done')
    for i, ch in enumerate(chains):
        c32.append(f'chain_{i}:')
        for s in ch['segs']:
            if s.mode == 'pm32':
                c32.append(f'    call {s.name}')
            elif s.mode == 'pm16':
                c32 += [f'    mov si,OFFSET FLAT:{s.name}', '    mov di,OFFSET FLAT:glue16_irq_top',
                        '    call pm16_call']
            else:
                c32 += [f'    mov si,OFFSET FLAT:{s.name}', '    xor edx,edx', '    call rm_call']
        c32.append('    jmp chain_done')
    c32 += ['chain_done:', '    mov eax,dword ptr [ebx+ck_irq]', '    mov edx,dword ptr [ebx+irq_type]',
            '    mov dword ptr [ebx+irq_last+edx*4],eax', '    cmp eax,dword ptr [ebx+irq_expect+edx*4]',
            '    je chain_ok', '    inc dword ptr [ebx+irq_bad]', 'chain_ok:',
            '    add dword ptr [ebx+irq_sum],eax', '    ret']
    # Pass and phase sequencing.
    c32 += ['prep_main:', '    lea edi,[ebx+scratch_main]', f'    mov ecx,{SCRATCH["main"] // 4}',
            '    mov eax,0x13579bdf', '    rep stosd', '    xor eax,eax',
            '    mov dword ptr [ebx+ck_main],eax', '    mov dword ptr [ebx+calls_main],eax',
            '    mov dword ptr [ebx+route_err_main],eax', '    ret',
            'prep_irq:', '    xor eax,eax', '    mov dword ptr [ebx+irq_runs],eax',
            '    mov dword ptr [ebx+irq_bad],eax', '    mov dword ptr [ebx+irq_sum],eax',
            '    mov dword ptr [ebx+route_err_irq],eax', '    mov dword ptr [ebx+calls_irq],eax', '    ret',
            # EAX = ck_main ^ hash(scratch_main); ESI = errors given EDX = expected calls.
            'hash_main:', '    push edx', '    mov eax,dword ptr [ebx+ck_main]', '    lea esi,[ebx+scratch_main]',
            f'    mov ecx,{SCRATCH["main"] // 4}', 'hash_main_loop:', '    rol eax,5', '    xor eax,dword ptr [esi]',
            '    add esi,4', '    loop hash_main_loop', '    pop edx', '    mov esi,dword ptr [ebx+route_err_main]',
            '    cmp dword ptr [ebx+calls_main],edx', '    je hash_main_ok', '    inc esi', 'hash_main_ok:', '    ret',
            'mix_run:', f'    mov dword ptr [ebx+mix_k],{args.mix_chunks}', 'mix_loop:', '    call drv_pm32_mix',
            '    mov si,OFFSET FLAT:drv_pm16_mix', '    mov di,OFFSET FLAT:glue16_main_top', '    call pm16_call',
            '    mov si,OFFSET FLAT:drv_rm_mix', '    xor edx,edx', '    call rm_call',
            '    dec dword ptr [ebx+mix_k]', '    jnz mix_loop', '    ret',
            'run_all:', '    mov dword ptr [ebx+pass_index],0', 'pass_loop:']

    def main_phase(idx, body, calls):
        return ['    call prep_main', '    call tick_start', *body, '    call tick_stop',
                '    mov dword ptr [ebx+cur_ticks],eax', f'    mov edx,{calls}', '    call hash_main',
                '    xor edx,edx', f'    mov ecx,{idx}', '    call store_result']
    c32 += main_phase(0, ['    mov si,OFFSET FLAT:drv_rm_main', '    mov dl,1', '    call rm_call'], ph['rm']['calls'])
    c32 += main_phase(1, ['    mov si,OFFSET FLAT:drv_pm16_main', '    mov di,OFFSET FLAT:glue16_main_top',
                          '    call pm16_call'], ph['pm16']['calls'])
    c32 += main_phase(2, ['    call drv_pm32_main'], ph['pm32']['calls'])
    c32 += ['    call prep_irq', '    mov dword ptr [ebx+irq_mode],1', '    call tick_start',
            f'    mov al,{args.irq_rate}', '    call rtc_start', 'irq_wait:', '    hlt',
            f'    cmp dword ptr [ebx+irq_runs],{args.irq}', '    jae irq_done',
            # No RTC interrupts: give up after IRQ_TIMEOUT ticks (reported as errors).
            '    mov eax,dword ptr [0x46c]', '    sub eax,dword ptr [ebx+start_tick]',
            f'    cmp eax,{IRQ_TIMEOUT}', '    jle irq_wait', '    or dword ptr [ebx+irq_bad],0x40000000',
            'irq_done:', '    call rtc_stop',
            '    mov dword ptr [ebx+irq_mode],0', '    call tick_stop', '    mov dword ptr [ebx+cur_ticks],eax',
            '    mov eax,dword ptr [ebx+irq_sum]', '    mov edx,dword ptr [ebx+irq_runs]',
            '    mov esi,dword ptr [ebx+irq_bad]', '    add esi,dword ptr [ebx+route_err_irq]',
            '    mov ecx,3', '    call store_result',
            '    call prep_main', '    call prep_irq', '    mov dword ptr [ebx+irq_mode],2', '    call tick_start',
            f'    mov al,{args.mix_rate}', '    call rtc_start', '    call mix_run', '    call rtc_stop',
            '    mov dword ptr [ebx+irq_mode],0', '    call tick_stop', '    mov dword ptr [ebx+cur_ticks],eax',
            f'    mov edx,{mx["rm"]["calls"] + mx["pm16"]["calls"] + mx["pm32"]["calls"]}',
            '    call hash_main', '    add esi,dword ptr [ebx+irq_bad]', '    add esi,dword ptr [ebx+route_err_irq]',
            '    mov edx,dword ptr [ebx+irq_runs]', '    mov ecx,4', '    call store_result',
            '    inc dword ptr [ebx+pass_index]', f'    cmp dword ptr [ebx+pass_index],{args.passes}',
            '    jb pass_loop', '    ret']
    # Stack regions per (bits, ctx).
    stacks = []
    for bits in (16, 32):
        for ctx in ('main', 'irq'):
            ss = [s for s in segs.values() if s.bits == bits and s.ctx == ctx]
            lo = max([s.low for s in ss] + [0])
            hi = max([s.high for s in ss] + [0])
            pad = (lo + MARGIN[ctx] + 15) // 16 * 16
            stacks.append((bits, ctx, pad, (hi + 15) // 16 * 16 + 16))
    steps = [ph['rm']['steps'], ph['pm16']['steps'], ph['pm32']['steps'],
             round(args.irq * model['chain_steps']), mx['rm']['steps'] + mx['pm16']['steps'] + mx['pm32']['steps']]
    L = ['.intel_syntax noprefix', '.section .text', f'.equ PASSES,{args.passes}',
         f'.equ PHASES,{len(PHASES)}', f'.equ IRQ_N,{args.irq}', '.code16',
         (HERE / 'modebench_start.s').read_text(), '.code16', '# ---- generated 16-bit code (RM, PM16)']
    L += c16
    L += ['host_stop16:', '    hlt', '.zero 4096', '.balign 16', '# ---- 16-bit image data (offsets < 64 KiB)',
          'gdt:', '    .quad 0', '    .quad 0x00cf9a000000ffff', '    .quad 0x00cf92000000ffff',
          'gdt_code16: .quad 0x00009a000000ffff', 'gdt_data16: .quad 0x000092000000ffff',
          'gdt_relative: .quad 0x00cf92000000ffff', 'gdt_end:', 'gdtr: .word gdt_end-gdt-1', '    .long 0',
          'idtr: .word 256*8-1', '    .long 0', 'rm_idtr: .word 256*4-1', '    .long 0',
          'old_gdtr: .zero 6', 'old_idtr: .zero 6', 'protected_pointer: .long 0', '    .word SEL_CODE',
          'pp_rm_back: .long 0', '    .word SEL_CODE', 'real_pointer: .word real_return,0',
          'rp_rm_call: .word rm_call_real,0', 'old_a20: .byte 0', 'old_pic_master: .byte 0',
          'old_pic_slave: .byte 0', 'old_rtc_a: .byte 0', 'old_rtc_b: .byte 0', 'failed: .byte 0',
          'decimal_buffer: .zero 11', '.balign 4', 'irq_esp: .long 0', 'irq_ss: .word 0', '.balign 4',
          'fault_vec: .long 0', 'fault_cr2: .long 0', 'fault_frame: .zero 20', 'fault_regs: .zero 32',
          'fault_ss: .word 0', '.balign 4']
    for lbl in ('linear_base', 'irq_stack_lin', 'rm_saved_esp', 'start_tick', 'cur_ticks', 'pass_index',
                'irq_mode', 'irq_runs', 'irq_bad', 'irq_sum', 'irq_type', 'mix_k', 'rep_pass', 'rep_phase',
                'ck_main', 'ck_irq', 'calls_main', 'calls_irq', 'route_err_main', 'route_err_irq',
                'irq8_count', 'spurious_count'):
        L.append(f'{lbl}: .long 0')
    L += ['saved_sp16_main: .long 0', 'saved_sp16_irq: .long 0', 'saved_sp32_main: .long 0', 'saved_sp32_irq: .long 0']
    L += ['phase_name: .word ' + ','.join(f'name_{i}' for i in range(len(PHASES))),
          'phase_kind: .word ' + ','.join(map(str, KIND)),
          'phase_ksteps: .long ' + ','.join(str(max(1, round(s / 1000))) for s in steps),
          'phase_expect: .long ' + ','.join(f'0x{x:08x}' for x in expect),
          'irq_expect: .long ' + ','.join(f'0x{x:08x}' for x in irq_expect),
          'irq_last: .zero ' + str(4 * len(chains)),
          'irq_cycle: .byte ' + ','.join(map(str, model['cycle']))]
    L += [f'name_{i}: .ascii " {n}$"' for i, n in enumerate(PHASES)]
    L += ['.balign 4', f'results: .zero {args.passes * len(PHASES) * 16}', '.balign 16',
          f'scratch_main: .zero {SCRATCH["main"]}', f'scratch_irq: .zero {SCRATCH["irq"]}']
    for bits, ctx, pad, hi in stacks:
        if bits == 16:
            L += [f'stack16_{ctx}: .zero {pad}', f'stack16_{ctx}_start: .zero {hi}']
    L += ['glue16_main: .zero 512', 'glue16_main_top:', 'glue16_irq: .zero 512', 'glue16_irq_top:',
          'rm_stack: .zero 2048', 'rm_stack_end:']
    for s in segs.values():
        if s.bits == 16:
            L.append(f'route_{s.name}: .byte ' + (','.join(map(str, s.routes)) if s.routes else '0'))
    L += ['image16_end:', '.zero 4096', '.code32', '# ---- generated 32-bit code (PM32)']
    L += c32
    L += ['host_stop32:', '    hlt']
    for s in segs.values():
        if s.bits == 32:
            L.append(f'route_{s.name}: .byte ' + (','.join(map(str, s.routes)) if s.routes else '0'))
    L += ['.zero 4096', '.balign 16', '# ---- 32-bit data', 'idt: .zero 256*8', 'rm_ivt: .zero 256*4']
    for bits, ctx, pad, hi in stacks:
        if bits == 32:
            L += [f'stack32_{ctx}: .zero {pad}', f'stack32_{ctx}_start: .zero {hi}']
    L += ['irq_stack: .zero 4096', 'irq_stack_end:', 'pm_stack: .zero 8192', 'pm_stack_end:', 'image_end:']
    info = dict(steps=steps, stats=stats)
    return '\n'.join(L) + '\n', info


def assemble(src, out, tmp):
    asm = tmp / 'bench.s'
    obj = tmp / 'bench.o'
    elf = tmp / 'bench.elf'
    asm.write_text(src)
    run('as', '--32', str(asm), '-o', str(obj))
    script = tmp / 'layout.ld'
    script.write_text('ENTRY(image_start)\nPHDRS { bench PT_LOAD FLAGS(5); }\n'
                      'SECTIONS { . = 0; .text : { *(.text) } :bench }\n')
    run('ld', '-m', 'elf_i386', '-T', str(script), str(obj), '-o', str(elf))
    syms = {x[2]: int(x[0], 16) for line in run('nm', '-n', str(elf), capture_output=True, text=True).stdout.splitlines()
            if len(x := line.split()) == 3}
    raw = tmp / 'image.bin'
    run('objcopy', '-O', 'binary', str(elf), str(raw))
    body = raw.read_bytes()
    if syms['image_start'] != 0 or syms['image16_end'] > 0x10000 or syms['image_end'] != len(body):
        raise ValueError(f'layout: 16-bit part ends at {syms["image16_end"]:#x} (limit 0x10000)')
    size = len(body) + 32
    header = struct.pack('<14H', 0x5a4d, size % 512, (size + 511) // 512, 0, 2, 0, 0xffff, 0,
                         syms['rm_stack_end'], 0, 0, 0, 0x1c, 0) + b'\0' * 4
    out.write_bytes(header + body)
    return body, syms


class Host:
    """Runs the complete EXE in unicorn: DOS INT 21h (print/exit), port
    stubs, BDA ticks, and IRQ8 injected through the IDT gate at HLT (IRQ
    phase) or at basic-block boundaries (MIX phase, period `inject`)."""

    def __init__(self, body, syms, inject, segment=0x1000):
        from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_INTR, UC_HOOK_INSN, UC_HOOK_BLOCK, UC_HOOK_CODE
        from unicorn import x86_const as X
        self.X = X
        self.syms = syms
        self.P = segment
        self.B = self.P * 16
        # UC_MODE_32 sets EIP = begin on every start; real mode via CR0.PE=0.
        self.u = u = Uc(UC_ARCH_X86, UC_MODE_32)
        u.mem_map(0, 0x200000)
        u.reg_write(X.UC_X86_REG_CR0, u.reg_read(X.UC_X86_REG_CR0) & ~1)
        u.mem_write(self.B, body)
        for r, v in ((X.UC_X86_REG_CS, self.P), (X.UC_X86_REG_SS, self.P), (X.UC_X86_REG_DS, self.P - 0x10),
                     (X.UC_X86_REG_ES, self.P - 0x10), (X.UC_X86_REG_ESP, syms['rm_stack_end'])):
            u.reg_write(r, v)
        self.out = []
        self.exit = None
        self.stop_reason = None
        self.blocks = 0
        self.inject = inject
        self.injected = 0
        u.hook_add(UC_HOOK_INTR, self.intr)
        u.hook_add(UC_HOOK_INSN, self.port_in, None, 1, 0, X.UC_X86_INS_IN)
        u.hook_add(UC_HOOK_INSN, self.port_out, None, 1, 0, X.UC_X86_INS_OUT)
        self.UC_HOOK_BLOCK = UC_HOOK_BLOCK
        self.block_hook = None
        for name, fn in (('rtc_start', self.rtc_start), ('rtc_stop', self.rtc_stop), ('tick_stop', self.tick)):
            a = self.B + syms[name]
            u.hook_add(UC_HOOK_CODE, fn, None, a, a)

    def rd(self, name, n=4):
        return int.from_bytes(self.u.mem_read(self.B + self.syms[name], n), 'little')

    def intr(self, uc, n, _):
        X = self.X
        if n != 0x21:
            self.stop_reason = f'interrupt {n:#x}'
            uc.emu_stop()
            return
        ah = uc.reg_read(X.UC_X86_REG_AH)
        if ah == 9:
            a = uc.reg_read(X.UC_X86_REG_DS) * 16 + uc.reg_read(X.UC_X86_REG_DX)
            s = bytes(uc.mem_read(a, 4096)).split(b'$', 1)[0]
            self.out.append(s.decode('latin1'))
        elif ah == 2:
            self.out.append(chr(uc.reg_read(X.UC_X86_REG_DL)))
        elif ah == 0x4c:
            self.exit = uc.reg_read(X.UC_X86_REG_AL)
            uc.emu_stop()
        else:
            self.stop_reason = f'DOS function {ah:#x}'
            uc.emu_stop()

    def port_in(self, uc, port, size, _):
        return 0

    def port_out(self, uc, port, size, value, _):
        pass

    def pe(self):
        return self.u.reg_read(self.X.UC_X86_REG_CR0) & 1

    def tick(self, uc, address, size, _):
        # A nonzero, fixed elapsed time for the report.
        a = 0x46c
        uc.mem_write(a, ((int.from_bytes(uc.mem_read(a, 4), 'little') + 5) & 0xffffffff).to_bytes(4, 'little'))

    def rtc_start(self, uc, address, size, _):
        if self.inject and self.rd('irq_mode') == 2 and self.block_hook is None:
            self.block_hook = uc.hook_add(self.UC_HOOK_BLOCK, self.block)

    def rtc_stop(self, uc, address, size, _):
        if self.block_hook is not None:
            uc.hook_del(self.block_hook)
            self.block_hook = None

    def block(self, uc, address, size, _):
        self.blocks += 1
        if (self.blocks % self.inject == 0 and self.pe() and
                uc.reg_read(self.X.UC_X86_REG_EFLAGS) & 0x200 and self.rd('irq_mode') == 2):
            self.stop_reason = 'inject'
            uc.emu_stop()

    def irq(self):
        X, u = self.X, self.u
        ss = u.reg_read(X.UC_X86_REG_SS)
        base = {0x10: 0, 0x20: self.B}[ss]
        esp = u.reg_read(X.UC_X86_REG_ESP)
        frame = struct.pack('<III', u.reg_read(X.UC_X86_REG_EIP), u.reg_read(X.UC_X86_REG_CS),
                            u.reg_read(X.UC_X86_REG_EFLAGS))
        if ss == 0x20:
            sp = (esp - 12) & 0xffff
            esp = (esp & 0xffff0000) | sp
            u.mem_write(base + sp, frame)
        else:
            esp -= 12
            u.mem_write(esp, frame)
        u.reg_write(X.UC_X86_REG_ESP, esp)
        u.reg_write(X.UC_X86_REG_EFLAGS, u.reg_read(X.UC_X86_REG_EFLAGS) & ~0x300)
        u.reg_write(X.UC_X86_REG_CS, 0x08)
        self.injected += 1
        return self.B + self.syms['irq8']

    def run(self):
        X, u = self.X, self.u
        eip = 0
        while self.exit is None:
            self.stop_reason = None
            u.emu_start(eip, 0)
            eip = u.reg_read(X.UC_X86_REG_EIP)
            if self.exit is not None:
                break
            if self.stop_reason == 'inject':
                eip = self.irq()
                continue
            if self.stop_reason:
                raise RuntimeError(f'host stop: {self.stop_reason} at {eip:#x}')
            # HLT: in the IRQ phase deliver IRQ8, otherwise it is an error.
            if self.pe() and self.rd('irq_mode') == 1:
                eip = self.irq()
                continue
            raise RuntimeError(f'unexpected HLT at {eip:#x}')
        return self

    def results(self, passes):
        out = []
        for p in range(passes):
            row = []
            for i in range(len(PHASES)):
                a = self.B + self.syms['results'] + (p * len(PHASES) + i) * 16
                row.append(struct.unpack('<IIII', self.u.mem_read(a, 16)))
            out.append(row)
        return out


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('capture', type=pathlib.Path)
    ap.add_argument('--out', type=pathlib.Path, default=pathlib.Path('.'))
    ap.add_argument('--frame', default='GEOSCAPE')
    ap.add_argument('--rm', type=float, default=6e6, help='RM16 phase sample steps per pass')
    ap.add_argument('--pm16', type=float, default=4e6)
    ap.add_argument('--pm32', type=float, default=8e6)
    ap.add_argument('--irq', type=int, default=1024, help='IRQ phase handler invocations')
    ap.add_argument('--mix', type=float, default=8e6, help='MIX phase main sample steps')
    ap.add_argument('--mix-chunks', type=int, default=64)
    ap.add_argument('--irq-rate', type=int, default=3, help='RTC rate code, IRQ phase (8192 Hz)')
    ap.add_argument('--mix-rate', type=int, default=9, help='RTC rate code, MIX phase (128 Hz)')
    ap.add_argument('--irq-vector', type=lambda x: int(x, 0), default=8)
    ap.add_argument('--passes', type=int, default=3)
    args = ap.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    frame = read_frame(args.capture, args.frame)
    with tempfile.TemporaryDirectory() as d:
        tmp = pathlib.Path(d)
        decoded = decode(frame['pwb2']['codes'], tmp)
        model = build_model(frame, decoded, args)
        nch = len(model['chains'])
        exe = args.out / 'MODEB.EXE'
        # Pass 1: zero expectations; collect checksums from the host run.
        src, info = make_source(model, args, [0] * len(PHASES), [0] * nch)
        body, syms = assemble(src, exe, tmp)
        h = Host(body, syms, 20011).run()
        res = h.results(args.passes)
        irq_last = [h.rd('irq_last') if i == 0 else
                    int.from_bytes(h.u.mem_read(h.B + syms['irq_last'] + 4 * i, 4), 'little') for i in range(nch)]
        expect = []
        for i in range(len(PHASES)):
            v = {r[i][1] for r in res}
            if len(v) != 1:
                raise ValueError(f'phase {PHASES[i]} checksum differs between passes: {v}')
            expect.append(v.pop())
        if any(r[i][3] for r in res for i in range(3)):
            raise ValueError(f'host errors in main phases: {res}')
        # Pass 2: final image; verify with two different IRQ injection periods.
        src, info = make_source(model, args, expect, irq_last)
        body, syms = assemble(src, exe, tmp)
        runs_info = []
        # Different load segments check that no result depends on the
        # linear base; different injection periods, that MIX does not
        # depend on where IRQ8 interrupts the main work.
        for inject, segment in ((2003, 0x1000), (30011, 0x2345)):
            h = Host(body, syms, inject, segment).run()
            res = h.results(args.passes)
            for r in res:
                for i in range(len(PHASES)):
                    if r[i][1] != expect[i] or r[i][3]:
                        raise ValueError(f'host verification failed (inject {inject}, segment {segment:04X}): phase {PHASES[i]} {r[i]}')
                if r[3][2] != args.irq:
                    raise ValueError('IRQ phase count mismatch')
            if h.exit != 0:
                raise ValueError(f'host exit code {h.exit}: {"".join(h.out)}')
            runs_info.append(dict(inject=inject, segment=f'{segment:04X}', mix_irqs=[r[4][2] for r in res], injected=h.injected))
        report = ''.join(h.out)
        (args.out / 'modeb.s').write_text(src)
        seg_stats = collections.Counter()
        for s in model['segs'].values():
            seg_stats[(s.mode, s.ctx)] += s.weight
        manifest = dict(
            benchmark_version=3, capture_sha256=hashlib.sha256(args.capture.read_bytes()).hexdigest(),
            exe_sha256=hashlib.sha256(exe.read_bytes()).hexdigest(), exe_bytes=exe.stat().st_size,
            passes=args.passes, phases=[p.strip() for p in PHASES],
            expected=[f'{x:08X}' for x in expect], irq_expected=[f'{x:08X}' for x in irq_last],
            steps_per_pass=dict(zip([p.strip() for p in PHASES], info['steps'])),
            main_rounds={m: v for m, v in model['phases'].items()}, mix=model['mix'],
            mix_share={k: v for k, v in model['share'].items()},
            rep_iterations={f'{k[0]}/{k[1]}': v for k, v in model['repc'].items()},
            irq=dict(invocations=args.irq, rtc_rate=args.irq_rate, mix_rtc_rate=args.mix_rate,
                     cycle=model['cycle'], chain_steps_mean=round(model['chain_steps']),
                     chains=[dict(steps=c['steps'], insns=c['insns'], per_cycle=c['per_cycle'],
                                  segments=[f'{s.mode}:{len(s.steps)}' for s in c['segs']]) for c in model['chains']]),
            segments={f'{k[0]}/{k[1]}': v for k, v in sorted(seg_stats.items())},
            unknown_steps=sum(1 for s in model['segs'].values() for t in s.steps if t[3] == 'generic'),
            sample_steps=sum(s.weight for s in model['segs'].values()),
            substitutions=dict(sorted(info['stats'].items())), host_runs=runs_info, host_report=report,
            layout=dict(image16_end=syms['image16_end'], image_end=syms['image_end']))
        (args.out / 'modeb.json').write_text(json.dumps(manifest, indent=2) + '\n')
        print(report)
        print(json.dumps({k: manifest[k] for k in ('expected', 'steps_per_pass', 'unknown_steps',
                                                   'sample_steps', 'exe_bytes', 'layout')}, indent=1))


if __name__ == '__main__':
    main()
