"""Exercise the actual DOS image with synthetic IRQ0 timing, never score the host."""
import pathlib
import struct
import tempfile

from unicorn import Uc, UC_ARCH_X86, UC_MODE_32, UC_HOOK_INTR, UC_HOOK_INSN, UC_HOOK_MEM_READ
from unicorn import x86_const as X
from build import build, expected


def verify(image, seg, fault=''):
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
        body = body.replace(target, bytes((0x3d, target[1]^1)) + target[2:], 1)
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

    def intr(cpu, n, data):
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
