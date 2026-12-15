"""Exercise the actual DOS image with synthetic IRQ0 timing, never score the host."""
import pathlib
import struct
import tempfile

from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_INTR, UC_HOOK_INSN, UC_HOOK_MEM_READ
from unicorn import x86_const as X
from build import build, expected


def verify(image, seg, fault='', diagnostic=False):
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

    def jitmem(cpu):
        nonlocal config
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
        assert config == original and configs[-1] == original, configs
        if fault:
            assert exit_code == [2 if fault == 'alloc' else 1] and 'FAIL' in text, text
        else:
            assert exit_code == [0] and not state[0], (text, state)
            assert configs == [(512, 384), (512, 0), (512, 64), (1280, 1024), (512, 384), original]
            for row, (size, cap) in zip(text.splitlines()[2:-1], configs[:-1], strict=True):
                assert list(map(int, row.split())) == [
                    size, cap, min(cap, size-180), 84, 84, 84, 252, 7*1193182//65536], text
            assert text.strip().endswith('OK  JITMEM restored')
        print(hex(seg), 'JITPM', fault or 'all five rows', 'restored OK')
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
