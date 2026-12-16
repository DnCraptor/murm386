"""Exercise the actual DOS image with synthetic IRQ0 timing, never score the host."""
import pathlib
import struct
import tempfile

from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_INTR, UC_HOOK_INSN, UC_HOOK_MEM_READ
from unicorn import x86_const as X
from build import build, expected


def verify(image, seg, fault='', diagnostic=False, warm=False, stats=True, ab=False, pre=False, sp_test=False, ret=False, clk=False):
    pre = pre or sp_test or ret or clk
    signature = 0x434b if clk else 0x5254 if ret else 0x5350 if sp_test else 0x4142
    name = 'JITCLK' if clk else 'JITRET' if ret else 'JITSP' if sp_test else 'JITPRE' if pre else 'JITAB' if ab else 'JITWARM' if warm else 'JITPM'
    ab = ab or pre
    warm = warm or ab
    diagnostic = diagnostic or warm
    base = seg << 4
    u = Uc(UC_ARCH_X86, UC_MODE_32)
    u.mem_map(0, 0x200000)
    sig, tail, pages, rel, hdr, _, _, ss, sp, _, ip, cs = struct.unpack_from('<12H', image)
    assert sig == 0x5a4d and not any((rel, ss, ip, cs)) and pages*512-(-tail % 512) == len(image)
    body = image[hdr*16:]
    if fault in ('rm', 'pm'):
        bits = 16 if fault == 'rm' else 32
        # Flip the low bit of the first expected accumulator.
        target = b'\x3d' + expected(bits)[0].to_bytes(bits//8, 'little')
        assert body.count(target) == 65
        at = body.index(target, body.index(target)+1 if diagnostic else 0)
        body = body[:at+1] + bytes([target[1]^1]) + body[at+2:]
    u.mem_write(base, body)
    for reg, value in [(X.UC_X86_REG_CR0, 0x10), (X.UC_X86_REG_CS, seg), (X.UC_X86_REG_SS, seg),
                       (X.UC_X86_REG_ESP, sp), (X.UC_X86_REG_DS, seg-16), (X.UC_X86_REG_ES, seg-16)]:
        u.reg_write(reg, value)
    output, exit_code = [], []
    state = [0, 0]
    # Start near a 16-bit wrap. Advance after a known number of reads
    # so each sample must contain exactly 12 * stride chunks.
    ticks = 0xffe0

    def tick(cpu, access, address, size, value, data):
        nonlocal ticks
        pm = cpu.reg_read(X.UC_X86_REG_CR0) & 1
        stride = 7 if pm else 9
        state[pm] += 1
        if state[pm] % stride == 0:
            ticks += 2 if fault == 'skip' and state[pm] == 3*stride and pm else 1
        cpu.mem_write(0x46c, struct.pack('<I', ticks))

    original = (768, 192)
    config = original
    configs = []
    reads = []
    labels = ('A1', 'B1', 'C1', 'C2', 'B2', 'A2') if clk else ('A1', 'B1', 'B2', 'A2')
    modes = []
    roots = []
    if pre:
        marker = bytes.fromhex('55 89 e5 6a 07 b8 21 03 00 00')
        banks = [i for i in range(len(body)) if body.startswith(marker, i)][1:]
        assert len(banks) == 64
        expected_roots = [i+offset for i in banks for offset in (0, 57)]
        assert all(body[i+57:i+59] == b'\x5a\x5d' for i in banks)
    samples = []
    passes = 0
    # Model cumulative counters near wrap, sampled before and after PE.
    step = (0, 0, 0, 0, 294*409) if pre else (12, 3, 2, 208765, 294*409)

    def jitmem(cpu):
        nonlocal config, passes
        assert not cpu.reg_read(X.UC_X86_REG_CR0) & 1
        ax = cpu.reg_read(X.UC_X86_REG_AX)
        cpu.reg_write(X.UC_X86_REG_EFLAGS, cpu.reg_read(X.UC_X86_REG_EFLAGS) & ~1)
        if ax == 0xe300:
            cpu.reg_write(X.UC_X86_REG_AX, 0xe3ff)
            cpu.reg_write(X.UC_X86_REG_BX, 0x4a54)
        elif ax == 0xe301:
            cpu.reg_write(X.UC_X86_REG_AX, 0xe300)
            cpu.reg_write(X.UC_X86_REG_BX, config[0])
            cpu.reg_write(X.UC_X86_REG_CX, config[1])
            actual = 0 if fault == 'alloc' else min(config[1], config[0]-180)
            cpu.reg_write(X.UC_X86_REG_SI, actual)
            if configs and config != original:
                samples.append((config, state[1]))
        elif ax == 0xe305:
            assert ab and cpu.reg_read(X.UC_X86_REG_DX) == signature
            if fault == 'unsupported' or (fault == 'late_select' and len(modes) == 3):
                cpu.reg_write(X.UC_X86_REG_EFLAGS, cpu.reg_read(X.UC_X86_REG_EFLAGS) | 1)
                return
            modes.append(cpu.reg_read(X.UC_X86_REG_DI))
            config = (cpu.reg_read(X.UC_X86_REG_BX), cpu.reg_read(X.UC_X86_REG_CX))
            configs.append(config)
            cpu.reg_write(X.UC_X86_REG_AX, signature)
        elif ax in (0xe306, 0xe307):
            assert pre and cpu.reg_read(X.UC_X86_REG_DX) == 0x5052
            if ax == 0xe306:
                assert cpu.reg_read(X.UC_X86_REG_DS) == seg
                assert len(samples) == (len(modes)-1)*3
                roots.append(cpu.reg_read(X.UC_X86_REG_SI))
            else:
                assert roots == expected_roots*len(modes)
                cpu.reg_write(X.UC_X86_REG_BX, 65)
            if (fault == 'preset' and len(roots) == 7) or (fault == 'lost' and ax == 0xe307):
                cpu.reg_write(X.UC_X86_REG_EFLAGS, cpu.reg_read(X.UC_X86_REG_EFLAGS) | 1)
                return
            cpu.reg_write(X.UC_X86_REG_AX, 0 if fault == 'signature' else 0x5052)
        elif ax == 0xe304:
            assert warm
            k = cpu.reg_read(X.UC_X86_REG_BX)
            assert 0 <= k < len(step)
            reads.append(k)
            if (not stats or (fault == 'counter' and len(reads) == 8) or
                    (fault == 'last_counter' and len(reads) == 1 + (3*len(labels) if pre else 20 if ab else 11)*2*len(step))):
                cpu.reg_write(X.UC_X86_REG_EFLAGS, cpu.reg_read(X.UC_X86_REG_EFLAGS) | 1)
                return
            if k == 0 and len(reads) > 1 and (len(reads)-2)//5 % 2:
                passes += int(config[1] != 0)
            value = (0xfffffff0 + step[k]*passes) & 0xffffffff
            cpu.reg_write(X.UC_X86_REG_AX, value & 65535)
            cpu.reg_write(X.UC_X86_REG_DX, value >> 16)
        else:
            assert ax == 0xe302
            config = (cpu.reg_read(X.UC_X86_REG_BX), cpu.reg_read(X.UC_X86_REG_CX))
            configs.append(config)

    def intr(cpu, n, data):
        if diagnostic and n == 0x2f:
            return jitmem(cpu)
        assert n == 0x21, (n, hex(cpu.reg_read(X.UC_X86_REG_EIP)))
        ah = cpu.reg_read(X.UC_X86_REG_AH)
        if ah == 9:
            ptr = cpu.reg_read(X.UC_X86_REG_DS)*16 + cpu.reg_read(X.UC_X86_REG_DX)
            output.append(bytes(cpu.mem_read(ptr, 256)).split(b'$', 1)[0].decode())
        elif ah == 0x4c:
            exit_code.append(cpu.reg_read(X.UC_X86_REG_AL))
            cpu.emu_stop()
        else:
            raise AssertionError(ah)

    u.hook_add(UC_HOOK_MEM_READ, tick, None, 0x46c, 0x46c)
    u.hook_add(UC_HOOK_INTR, intr)
    u.hook_add(UC_HOOK_INSN, lambda *args: 0, None, 1, 0, X.UC_X86_INS_IN)
    u.hook_add(UC_HOOK_INSN, lambda *args: None, None, 1, 0, X.UC_X86_INS_OUT)
    u.emu_start(0, 0, count=5000000)
    text = ''.join(output)
    if diagnostic:
        if ab and (fault == 'unsupported' or not stats):
            assert not configs and config == original and exit_code == [2]
            assert 'requires XLAT_PM32_POLL_AB' in text
            return
        assert config == original and configs[-1] == original, configs
        if fault:
            assert exit_code == [2 if fault in ('alloc', 'counter', 'last_counter', 'late_select', 'preset', 'lost', 'signature') else 1] and 'FAIL' in text, text
        elif warm:
            assert exit_code == [0] and not state[0], (text, state)
            a, off, b = (512, 384), (512, 0), (1280, 1024)
            group = [1, 2, 3] if pre else [1, 2, 3, 4, 5]
            if ab:
                assert modes == [ord(label[0])-ord('A') for label in labels]
                assert configs == [a]*len(labels) + [original]
                assert len(text.splitlines()) <= 23 and len(text.splitlines()[0]) <= 79
                assert text.startswith(name + ' 1.0 ') and int(text.splitlines()[0].split()[-1]) == seg
                expected_configs, order = [a]*(len(labels)*len(group)), group*len(labels)
            else:
                assert configs == [a, off, b, original], configs
                assert text.startswith('JITWARM 1.1 ')
                expected_configs = [a]*len(group) + [off] + [b]*len(group)
                order = group + [1] + group
            assert [c for c, _ in samples] == expected_configs
            assert [t for _, t in samples] == [43*7*i for i in range(1, len(expected_configs)+1)]
            assert reads == [0] + (list(range(5))*2*len(expected_configs) if stats else []), reads
            extra = [12, 3, 2, 208, 409] if stats else []
            if pre:
                extra = [0, 0, 0, 65, 409]
            for index, (row, (size, cap), num) in enumerate(zip(
                    text.splitlines()[2:-1], expected_configs, order, strict=True)):
                assert len(row) <= 79
                if ab:
                    assert row[:2] == labels[index//len(group)]
                    row = row[2:]
                assert list(map(int, row.split())) == [
                    min(cap, size-180), num, 84, 84, 84, 7*1193182//65536] + (extra if cap else [0]*len(extra)), text
            assert text.strip().endswith('OK  JITMEM restored')
            print(hex(seg), name, len(order), 'passes, stats', stats, 'restored OK')
            return
        else:
            assert exit_code == [0] and not state[0], (text, state)
            assert configs == [(512, 384), (512, 0), (512, 64), (1280, 1024), (512, 384), original]
            for row, (size, cap) in zip(text.splitlines()[2:-1], configs[:-1], strict=True):
                assert list(map(int, row.split())) == [
                    size, cap, min(cap, size-180), 84, 84, 84, 252, 7*1193182//65536], text
            assert text.strip().endswith('OK  JITMEM restored')
        print(hex(seg), name, fault or 'all five rows', 'restored OK')
        return
    assert exit_code == [int(bool(fault))], (text, exit_code, state)
    if fault:
        assert 'FAIL' in text and 'Chunks/s' not in text
    else:
        for line, mode, copies, stride in zip(text.splitlines()[2:6], ('RM16', 'RM16', 'PM32', 'PM32'),
                                              ('x1', 'x64')*2, (9, 9, 7, 7), strict=True):
            assert line.split() == [mode, copies] + [str(12*stride)]*3 + [
                str(36*stride), str(stride*1193182//65536)], text
        assert text.strip().endswith('OK')
    print(hex(seg), fault or 'all four rows', 'OK')


if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as tmp:
        path = pathlib.Path(tmp)/'JITBENCH.EXE'
        build(path)
        binary = path.read_bytes()
    verify(binary, 0xd74)
    verify(binary, 0x2345)
    for failure in ('rm', 'pm', 'skip'):
        verify(binary, 0x1234, failure)

    with tempfile.TemporaryDirectory() as tmp:
        path = pathlib.Path(tmp)/'JITPM.EXE'
        build(path, pm=True)
        diag = path.read_bytes()
    # Compare every PM32 x64 bank at its original image offset.
    marker = bytes.fromhex('55 89 e5 6a 07 b8 21 03 00 00')
    lo = binary.index(marker, binary.index(marker)+1)
    hi = binary.index(bytes.fromhex('c7 07 00 00 00 00 c3'), binary.rindex(marker))+7
    assert binary[lo:hi] == diag[lo:hi]
    for addr in (0xd74, 0x2345):
        verify(diag, addr, diagnostic=True)
    for failure in ('pm', 'skip', 'alloc'):
        verify(diag, 0x1234, failure, diagnostic=True)

    with tempfile.TemporaryDirectory() as tmp:
        path = pathlib.Path(tmp)/'JITWARM.EXE'
        build(path, warm=True)
        warm = path.read_bytes()
    assert warm[lo:hi] == diag[lo:hi]
    for addr in (0xd74, 0x2345):
        for stats in (False, True):
            verify(warm, addr, warm=True, stats=stats)
    for failure in ('pm', 'skip', 'alloc', 'counter', 'last_counter'):
        verify(warm, 0x1234, failure, warm=True)

    with tempfile.TemporaryDirectory() as tmp:
        path = pathlib.Path(tmp)/'JITAB.EXE'
        build(path, ab=True)
        ab = path.read_bytes()
    assert ab[lo:hi] == warm[lo:hi]
    for addr in (0xd74, 0x2345):
        verify(ab, addr, ab=True)
    verify(ab, 0x1234, ab=True, stats=False)
    for failure in ('unsupported', 'late_select', 'pm', 'skip', 'alloc', 'counter', 'last_counter'):
        verify(ab, 0x1234, failure, ab=True)

    with tempfile.TemporaryDirectory() as tmp:
        path = pathlib.Path(tmp)/'JITPRE.EXE'
        build(path, pre=True)
        pre = path.read_bytes()
    assert pre[lo:hi] == ab[lo:hi]
    for addr in (0x6dc, 0xd74, 0x2345):
        verify(pre, addr, pre=True)
    for failure in ('preset', 'lost', 'signature', 'unsupported', 'late_select', 'pm', 'skip', 'alloc',
                    'counter', 'last_counter'):
        verify(pre, 0x1234, failure, pre=True)

    with tempfile.TemporaryDirectory() as tmp:
        path = pathlib.Path(tmp)/'JITSP.EXE'
        build(path, sp=True)
        sp_image = path.read_bytes()
    assert sp_image[lo:hi] == pre[lo:hi] and sp_image[-256:] == pre[-256:]
    for addr in (0x6dc, 0x2345):
        verify(sp_image, addr, sp_test=True)
    for failure in ('unsupported', 'preset', 'lost', 'late_select', 'pm', 'skip'):
        verify(sp_image, 0x1234, failure, sp_test=True)

    with tempfile.TemporaryDirectory() as tmp:
        path = pathlib.Path(tmp)/'JITRET.EXE'
        build(path, ret=True)
        ret_image = path.read_bytes()
    assert ret_image[lo:hi] == pre[lo:hi] and ret_image[-256:] == pre[-256:]
    for addr in (0x6dc, 0x2345):
        verify(ret_image, addr, ret=True)
    for failure in ('unsupported', 'preset', 'lost', 'late_select', 'pm', 'skip', 'last_counter'):
        verify(ret_image, 0x1234, failure, ret=True)

    with tempfile.TemporaryDirectory() as tmp:
        path = pathlib.Path(tmp)/'JITCLK.EXE'
        build(path, clk=True)
        clk_image = path.read_bytes()
    assert clk_image[lo:hi] == pre[lo:hi] and clk_image[-256:] == pre[-256:]
    for addr in (0x6dc, 0x2345):
        verify(clk_image, addr, clk=True)
    for failure in ('unsupported', 'counter', 'signature', 'alloc', 'preset', 'lost', 'late_select', 'pm', 'skip', 'last_counter'):
        verify(clk_image, 0x1234, failure, clk=True)
