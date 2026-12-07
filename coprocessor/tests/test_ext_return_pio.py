#!/usr/bin/env python3
"""Small instruction/timing model for the two new return TX programs.

Models PULL/OUT/MOV/JMP/NOP, not the RP2350 electrical behavior or pioasm.
Check that every data symbol has eight cycles and PULL cannot stall inside
an operational byte even when the next byte has not yet been queued.
"""
import re
from pathlib import Path

src = (Path(__file__).resolve().parents[1] / 'ext_uart.pio').read_text()

def program(name):
    block = src.split('.program ' + name + '\n', 1)[1].split('.wrap\n', 1)[0]
    return [line.split(';', 1)[0].strip() for line in block.splitlines()
            if line.strip() and not line.strip().startswith((';', '.'))
            and not line.strip().endswith(':')]

def execute(code, fifo, max_steps=100):
    pc = 0
    osr = isr = pins = 0
    waveform = []
    for _ in range(max_steps):
        line = code[pc]
        delay = re.search(r'\[(\d+)\]', line)
        cycles = 1 + (int(delay[1]) if delay else 0)
        op = line.split(' [')[0]
        next_pc = (pc + 1) % len(code)
        if op == 'pull block':
            if not fifo:
                break
            osr = fifo.pop(0)
        elif op == 'out pins, 16':
            pins = osr & 0xffff
            osr >>= 16
        elif op == 'mov isr, osr':
            isr = osr
        elif op == 'mov osr, isr':
            osr = isr
        elif op == 'mov pins, ~null':
            pins = 0xffff
        elif op == 'mov pins, null':
            pins = 0
        elif op.startswith('jmp '):
            next_pc = int(op[4:])
        else:
            assert op == 'nop', op
        waveform.extend([pins] * cycles)
        pc = next_pc
    return waveform

probe = program('ext_return_probe_tx')
wide = program('ext_return_tx')
assert len(probe) == 3 and len(wide) == 11
assert len(program('ext_group_rx')) + len(program('ext_uart_rx')) + len(program('ext_probe_rx')) + len(wide) == 32
assert len(program('ext_group_tx')) + len(program('ext_group_rx')) + len(program('ext_uart_rx')) + len(program('ext_probe_rx')) == 28
for value in range(256):
    symbols = [0x2007] + [0x2007 if (~value >> i) & 1 else 0 for i in range(8)] + [0, 0, 0]
    fifo = [symbols[i] | symbols[i+1] << 16 for i in range(0, 12, 2)]
    got = execute(probe, fifo)
    # First pull occupies one cycle. Last symbol ends at the stalled pull.
    assert got[1:] == [x for s in symbols for x in [s] * 8][:-1]
for n in (2, 3, 4):
    code = wide.copy()
    if n == 2:
        code[6] = 'jmp 9'
    if n == 3:
        code[7] = 'out pins, 16 [6]'
        code[8] = 'jmp 9'
    data = [0x2000, 2, 4, 1]
    fifo = [data[2] | (data[3] << 16), data[0] | (data[1] << 16)]
    got = execute(code, fifo)
    # 8-cycle first pull, MOV and second pull before START.
    expected = [0xffff] + data[:n] + [0, 0]
    assert got[10:] == [x for s in expected for x in [s] * 8]
print('Return PIO TX instruction budget, 256 probe waveforms, 2/3/4 symbol timing: PASS')
