#!/usr/bin/env python3
"""Model the r13 forward receive phase; no analog GPIO model.

The clock domains have equal nominal frequency, independently phased
8-bit fractional dividers and at most one sysclk of START-detection
quantization. Common input synchronizer latency is cancelled. Relative
clock drift, unequal pad delays, ringing and metastability are not modeled.
"""
from pathlib import Path
import re

root = Path(__file__).resolve().parents[1]
source = (root / 'ext_uart.pio').read_text()
transport = (root / 'ext_sio.c').read_text()


def program(name):
    body = source.split('.program ' + name + '\n', 1)[1].split('.wrap\n', 1)[0]
    return [line.split(';', 1)[0].strip() for line in body.splitlines()
            if line.strip() and not line.strip().startswith((';', '.'))
            and not line.strip().endswith(':')]


def cycles(line):
    delay = re.search(r'\[(\d+)\]', line)
    return 1 + (int(delay[1]) if delay else 0)


tx, rx = program('ext_group_tx'), program('ext_group_rx')
assert tx[2] == 'set pins, 15 [7]'
assert rx[:4] == ['wait 1 pin 0', 'mov x, y [10]', 'in pins, 8',
                  'jmp x-- bitloop [6]']
assert cycles(tx[3]) + cycles(tx[4]) == cycles(rx[2]) + cycles(rx[3]) == 8
assert len(tx) == 7 and len(rx) == 9
assert 'pio0->instr_mem[group_offset+1]=pio_encode_mov(pio_x,pio_y)|' in transport
assert 'pio_encode_delay(baud==60000000u && lanes==15u ? 9u : 10u);' in transport
# From divider() at 504 MHz and 60 MBd.
divider = (504000000 * 256 + 4 * 60000000) // (8 * 60000000)
assert divider == 269


def margins(delay):
    early = late = 1000
    for tx_phase in range(256):
        bounds = [(tx_phase + 8 * n * divider) // 256 for n in range(1, 7)]
        for rx_phase in range(256):
            for wait in (0, 1):
                # Four data symbols and the stop check, one symbol apart.
                for n in range(5):
                    sample = wait + (rx_phase + (2 + delay + 8*n)*divider) // 256
                    early = min(early, sample - bounds[n])
                    late = min(late, bounds[n+1] - sample)
                # JMP PIN, PUSH and JMP START complete before next START.
                next_wait = wait + (rx_phase + (2+delay+32+3)*divider) // 256
                next_start = (tx_phase + 64*divider) // 256
                assert next_wait < next_start
    return early, late


assert margins(10) == (3, 2)
assert margins(9) == (2, 3)
print('RX phase: 131072 combinations per delay; min margins 3/2 -> 2/3 sysclk: PASS')
