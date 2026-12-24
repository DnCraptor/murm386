"""ARM instructions per guest instruction of fast16_test --bench, by function."""
import bisect, collections, re, subprocess, sys
elf, which = sys.argv[1:3]
syms = []
for line in subprocess.run(['arm-linux-gnueabihf-nm', '-S', '--defined-only', elf],
                           capture_output=True, text=True).stdout.splitlines():
    q = line.split()
    if len(q) == 4 and q[2] in 'tTwW':
        syms.append((int(q[0], 16) & ~1, int(q[1], 16), q[3]))
syms.sort()
starts = [s[0] for s in syms]
run = subprocess.Popen(['qemu-arm', '-one-insn-per-tb', '-d', 'exec,nochain', elf, '--bench=' + which],
                       stderr=subprocess.PIPE, stdout=subprocess.PIPE)
pcs = collections.Counter()
for line in run.stderr:
    i = line.find(b'[')
    if i > 0:
        pcs[line[i + 10:i + 26]] += 1
text = run.stdout.read().decode().strip()
guest = int(re.search(r'(\d+) guest', text)[1])
by_name = collections.Counter()
for k, v in pcs.items():
    pc = int(k, 16)
    j = bisect.bisect_right(starts, pc) - 1
    by_name[syms[j][2] if j >= 0 and pc < syms[j][0] + syms[j][1] else '?'] += v
print(text)
libc = re.compile(r'^(_|mem|str|getenv|main|ptmalloc|malloc|calloc|free|bench|cpu_new|setvbuf|IO|xrip_bind)')
total = sum(v for k, v in by_name.items() if not libc.match(k))
print('%.1f ARM instructions per guest instruction' % (total / guest))
for k, v in by_name.most_common(8):
    if not libc.match(k):
        print('  %6.1f %s' % (v / guest, k))
