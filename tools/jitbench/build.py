#!/usr/bin/env python3
"""Assemble JITBENCH.EXE with the PMBENCH MZ builder and DOS bootstrap."""
import argparse
import pathlib
import sys
import tempfile

HERE = pathlib.Path(__file__).resolve().parent
PM = HERE.parent / 'pmbench'
sys.path.insert(0, str(PM))
from generate_pmbench import assemble


def expected(bits):
    mask = (1 << bits) - 1
    a, b, x = 0x321, 0x4567, 7
    for count in range(32, 0, -1):
        a = (a + b) & mask
        a ^= count
        a = ((a << 3) | (a >> (bits - 3))) & mask
        x = (x + a) & mask
        b ^= x
        if b & 4:
            a = (a - x) & mask
        else:
            b = (b + count) & mask
        a = (a ^ b) + 17
        a &= mask
    return a, b, x


def build(out, pm=False, warm=False, ab=False, pre=False, sp=False, ret=False, clk=False):
    pre = pre or sp or ret or clk
    ab = ab or pre
    warm = warm or ab
    pm = pm or warm
    src = '.intel_syntax noprefix\n.section .text\n.code16\n.equ JITBENCH,1\n'
    # The shared loader reserves PASSES * 8 bytes. Four rows of four dwords.
    src += '.equ PASSES,8\n'
    for width in (16, 32):
        for key, val in zip('ABX', expected(width)):
            src += f'.equ {key}{width},{val}\n'
    if clk:
        src += '.equ JITCLK,1\n'
    if ab:
        signature = 0x434b if clk else 0x5254 if ret else 0x5350 if sp else 0x4142
        src += f'.equ ab_signature,{signature}\n'
    if pre:
        src += '.equ JITPRE,1\n'
    if ab:
        src += '.equ JITAB,1\n'
    if warm:
        src += '.equ JITWARM,1\n'
    if pm:
        src += '.equ JITPM,1\n'
    src += (PM / 'dos_start.s').read_text() + '\n'
    src += (HERE / 'bench.s').read_text() + '\n'
    if pm:
        src += (HERE / 'pm.s').read_text() + '\n'
    if warm:
        src += (HERE / 'warm.s').read_text() + '\n'
    if pre:
        src += '.subsection 1\npre_end:\n'
    src += 'image_end:\n'
    with tempfile.TemporaryDirectory() as d:
        assemble(src, out, False, pathlib.Path(d))
    if out.stat().st_size > 65536 + 32:
        raise ValueError('image exceeds one DOS segment')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    modes = parser.add_mutually_exclusive_group()
    modes.add_argument('--warm', action='store_true', help='repeat PM32 x64 without resetting each cache')
    modes.add_argument('--pm', action='store_true', help='run PM32 x64 with several JITMEM caps')
    modes.add_argument('--ab', action='store_true', help='compare PM32 poll templates in ABBA order')
    modes.add_argument('--pre', action='store_true', help='ABBA with fixed PM32 roots and no runtime compilation')
    modes.add_argument('--sp', action='store_true', help='fixed-root ABBA for local CALL/RET stack updates')
    modes.add_argument('--clk', action='store_true', help='compare clock and IRQ polls at local returns')
    modes.add_argument('--ret', action='store_true', help='fixed-root ABBA for short return-site polling')
    parser.add_argument('--out', type=pathlib.Path)
    args = parser.parse_args()
    name = 'JITWARM.EXE' if args.warm else 'JITPM.EXE' if args.pm else 'JITBENCH.EXE'
    if args.ab:
        name = 'JITAB.EXE'
    if args.pre:
        name = 'JITPRE.EXE'
    if args.sp:
        name = 'JITSP.EXE'
    if args.ret:
        name = 'JITRET.EXE'
    if args.clk:
        name = 'JITCLK.EXE'
    build(args.out or pathlib.Path(name), args.pm, args.warm, args.ab, args.pre, args.sp, args.ret, args.clk)
