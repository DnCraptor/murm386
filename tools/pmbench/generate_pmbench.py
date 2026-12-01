#!/usr/bin/env python3
"""Build a fixed-work PM32 surrogate from a PWB1 GEOSCAPE capture.
GNU x86 as/ld/objcopy/objdump/nm, Python 3. No original game code is executed.
"""
import argparse
import collections
import importlib.util
import hashlib
import json
import pathlib
import re
import struct
import subprocess
import tempfile

HERE = pathlib.Path(__file__).resolve().parent
PARSER = HERE.parent / 'xlat_test' / 'read_pm32_workload.py'
ROUNDS = 4096  # synthetic window invocations per sampled phase, divisible by 4
PASSES = 5


def run(*args, **kw):
    return subprocess.run(args, check=True, **kw)


def read_frame(path):
    spec = importlib.util.spec_from_file_location('pwb', PARSER)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    with open(path, 'rb') as f:
        fs = [x for x in mod.frames(f) if x['name'].upper().split('\\')[-1] == 'GEOSCAPE']
    if len(fs) != 1:
        raise ValueError('need exactly one GEOSCAPE frame')
    frame = fs[0]
    if frame['input_lost'] or not frame['windows']:
        raise ValueError('input loss or empty capture')
    return frame


def decode(frame, tmp):
    keys = sorted({s['code'] for w in frame['windows'] for s in w['steps']})
    src = tmp / 'decode.s'
    src.write_text('\n'.join(f'.section .text.s{i},"ax"\n.byte ' + ','.join('0x'+k[j:j+2] for j in range(0,len(k),2)) for i,k in enumerate(keys))+'\n')
    obj = tmp / 'decode.o'
    run('as', '--32', str(src), '-o', str(obj))
    out = run('objdump', '-d', '-Mintel', '--insn-width=16', str(obj), capture_output=True, text=True).stdout
    result = {}; idx = None
    for line in out.splitlines():
        m = re.fullmatch(r'Disassembly of section .text.s(\d+):', line)
        if m:
            idx = int(m[1]); continue
        if idx is not None:
            m = re.match(r'\s*0:\s*((?:[a-f0-9]{2} )+)\s*(.*)', line)
            if m:
                asm = m[2].strip(); n = len(m[1].split())
                if not asm or '(bad)' in asm or asm.startswith('.byte'):
                    raise ValueError(f'invalid first instruction {keys[idx]}: {asm}')
                result[keys[idx]] = (n, asm)
                idx = None
    if len(result) != len(keys):
        raise ValueError('incomplete disassembly')
    return result


def control(m):
    return m.startswith(('j', 'loop', 'call', 'ret', 'int', 'iret'))


def graph(window, decoded):
    steps = [(s['ip'], s['segmented'], *decoded[s['code']], s['retired']) for s in window['steps']]
    # Split at observed entries, even if a later occurrence enters the middle
    # of a previously observed straight-line fragment. Keep the edge trace.
    leaders = {(steps[0][0], steps[0][1])}
    for a,b in zip(steps,steps[1:]):
        if control(a[3].split()[0]) or a[0]+a[2]!=b[0] or a[1]!=b[1] or (b[4]-a[4])%2**32 != 1:
            leaders.add((b[0],b[1]))
    parts=[]; start=0
    for i in range(1,len(steps)):
        a,b=steps[i-1:i+1]
        if (b[0],b[1]) in leaders or control(a[3].split()[0]) or a[0]+a[2]!=b[0] or a[1]!=b[1] or (b[4]-a[4])%2**32!=1:
            parts.append(steps[start:i]);start=i
    parts.append(steps[start:])
    nodes=[]; ids={}; path=[]
    for part in parts:
        key=tuple(t[:4] for t in part)
        if key not in ids:
            ids[key]=len(nodes);nodes.append(key)
        path.append(ids[key])
    edges=[[] for _ in nodes]
    for a,b in zip(path,path[1:]+[-1]):
        if b not in edges[a]: edges[a].append(b)
    routes=[edges[a].index(b) for a,b in zip(path,path[1:]+[-1]) if len(edges[a])>1]
    # Verify the generated graph replays precisely the captured path and stops.
    route=iter(routes); node=path[0]; actual=[]
    while node!=-1:
        actual.append(node)
        if len(actual)>len(path): raise ValueError('graph does not terminate')
        e=edges[node];node=e[next(route) if len(e)>1 else 0]
    assert actual==path and next(route,None) is None
    return nodes,edges,path,routes,steps


class Code:
    def __init__(self,host):
        self.host=host; self.lines=[]
        self.b='rbx' if host else 'ebx';self.bp='rbp' if host else 'ebp'
    def add(self,*ls): self.lines.extend(ls)
    def off(self,label): return f'({label}-image_start)'
    def mem(self,label,extra=0): return f'[{self.b}+{self.off(label)}+{extra}]'
    def addr(self,reg,label,extra=0): self.add(f'    lea {reg}, {self.mem(label,extra)}')
    def push(self,r): self.add('    push '+('r'+r[1:] if self.host else r))
    def pop(self,r): self.add('    pop '+('r'+r[1:] if self.host else r))
    def guest_push(self):
        if self.host: self.add('    lea rsp,[rsp-4]','    mov DWORD PTR [rsp],eax')
        else: self.add('    push eax')
    def guest_pop(self):
        if self.host: self.add('    mov eax,DWORD PTR [rsp]','    lea rsp,[rsp+4]')
        else: self.add('    pop eax')
    def model(self,old,new):
        if old==new or self.host:return
        self.add('    push eax')
        if new:
            self.add('    mov ax,SEL_REL','    mov ds,ax','    mov es,ax','    mov ebx,0')
        else:
            self.add(f'    mov ebx,DWORD PTR {self.mem("linear_base")}', '    mov ax,SEL_DATA','    mov ds,ax','    mov es,ax')
        self.add('    pop eax')
    def op(self,ip,asm):
        m=asm.split()[0]; operand=asm.split(None,1)[1] if ' ' in asm else ''
        if control(m):
            # CALL/RET/branch destinations are replayed by graph edges, not
            # by the original guest stack or addresses.
            return
        sz=8 if 'BYTE PTR' in asm or re.search(r'\b(al|ah|bl|bh|cl|ch|dl|dh)\b',operand) else 16 if 'WORD PTR' in asm and 'DWORD PTR' not in asm or re.search(r'\b(ax|bx|cx|dx|si|di|sp|bp)\b',operand) else 32
        ra,rd,typ={8:('al','dl','BYTE'),16:('ax','dx','WORD'),32:('eax','edx','DWORD')}[sz]
        # Bounded scratch address, stable by sampled IP, not game memory.
        ofs=(ip*2654435761 & 0xffffffff)%4080
        p=f'{typ} PTR {self.mem("scratch",ofs)}'
        mem='PTR' in operand
        dst=mem and 'PTR' in operand.split(',',1)[0]
        if m in ('mov','add','sub','cmp','test','and','or','xor','sbb','xchg'):
            if m=='sbb': self.add('    clc')
            if mem:
                self.add(f'    {m} {p},{ra}' if dst else f'    {m} {ra},{p}')
            else: self.add(f'    {m} {ra},{rd}')
        elif m in ('inc','dec','neg'):
            self.add(f'    {m} '+(p if mem else ra))
        elif m in ('movsx','movzx'):
            # Preserve source width; synthetic destination is a 32-bit GPR.
            width=8 if 'BYTE PTR' in asm or re.search(r',\s*(al|ah|bl|bh|cl|ch|dl|dh)\b',operand) else 16
            self.add(f'    {m} eax,'+((f'{"BYTE" if width==8 else "WORD"} PTR {self.mem("scratch",ofs)}') if mem else ('dl' if width==8 else 'dx')))
        elif m in ('push','pop','popa'):
            self.guest_push() if m=='push' else self.guest_pop()
        elif m=='lea': self.add('    lea eax,[eax+edx*4+17]')
        elif m=='imul': self.add('    imul eax,edx')
        elif m=='idiv': self.add('    cdq','    mov ecx,7','    idiv ecx')
        elif m in ('shl','shr','sar'): self.add(f'    {m} {ra},1')
        elif m=='cwde': self.add('    cwde')
        elif m=='leave': self.add('    mov eax,edx')
        elif m in ('rep','repz','repnz','movs','lods','stos'):
            self.addr('esi','scratch',0);self.addr('edi','scratch',2048)
            if m.startswith('rep'):
                self.add('    mov ecx,16','    rep movsd' if 'movs' in asm else '    rep stosd')
            else:self.add({'movs':'    movsb','lods':'    lodsb','stos':'    stosb'}[m])
        elif m in ('in','out'):
            self.add(f'    mov al,BYTE PTR {self.mem("scratch",ofs)}' if m=='in' else f'    mov BYTE PTR {self.mem("scratch",ofs)},al')
        else: raise ValueError(f'unhandled sampled opcode {asm}')


def make_code(frame,decoded,banks,host,expected):
    c=Code(host); graphs=[graph(w,decoded) for w in frame['windows']]
    c.add('.intel_syntax noprefix','.section .text', '.code64' if host else '.code16',f'.equ PASSES,{PASSES}',f'.equ ROUNDS,{ROUNDS}',f'.equ BANKS,{banks}',f'.equ WINDOWS_PER_PASS,{len(graphs)*ROUNDS}',f'.equ EXPECTED,0x{expected:08x}')
    if host:
        c.add('.globl image_start','image_start:', '    lea rsp,[rip+main_stack_end]', '    lea ebx,[rip+image_start]','    mov DWORD PTR '+c.mem('linear_base')+',ebx','    call run_all', '    mov eax,1','    mov edi,1','    lea rsi,[rip+results]','    mov edx,PASSES*8','    syscall','    mov eax,60','    xor edi,edi','    syscall')
    else: c.add((HERE/'dos_start.s').read_text())
    c.add('.code64' if host else '.code32','run_all:',f'    mov DWORD PTR {c.mem("pass_index")},0','pass_loop:')
    # Initialize identical buffers/state for every pass. Not in measured time.
    c.addr('edi','scratch');c.add('    mov ecx,1024','    mov eax,0x13579bdf','    cld','    rep stosd')
    c.addr('edi','framebuffer');c.add('    mov ecx,1024','    xor eax,eax','    rep stosd')
    for lbl in ('checksum','input_hash','cursor_x','cursor_y','menu_state','window_count','route_errors','previous_cursor'):
        c.add(f'    mov DWORD PTR {c.mem(lbl)},0')
    if not host:c.add('    mov eax,DWORD PTR [0x46c]',f'    mov DWORD PTR {c.mem("start_tick")},eax')
    c.add('    call scenario',f'    mov eax,DWORD PTR {c.mem("checksum")}',f'    xor eax,DWORD PTR {c.mem("input_hash")}',f'    xor eax,DWORD PTR {c.mem("menu_state")}')
    # Entire synthetic memory result contributes to checksum.
    for buf in ('scratch','framebuffer'):
        c.addr('esi',buf);c.add('    mov ecx,1024',f'hash_{buf}:','    rol eax,5','    xor eax,DWORD PTR ['+('rsi' if host else 'esi')+']','    add esi,4',f'    loop hash_{buf}')
    c.add(f'    cmp DWORD PTR {c.mem("window_count")},{len(graphs)*ROUNDS}','    jne bad_pass',f'    cmp DWORD PTR {c.mem("route_errors")},0','    jne bad_pass','    jmp save_pass','bad_pass:', *(['    mov eax,60','    mov edi,2','    syscall','    ud2'] if host else ['    xor eax,0xffffffff']), 'save_pass:',f'    mov ecx,DWORD PTR {c.mem("pass_index")}',f'    mov DWORD PTR [{c.b}+{c.off("results")}+ecx*8+4],eax' if not host else f'    mov DWORD PTR [{c.b}+{c.off("results")}+rcx*8+4],eax')
    if not host:
        c.add('    mov eax,DWORD PTR [0x46c]',f'    sub eax,DWORD PTR {c.mem("start_tick")}','    jns tick_ok','    add eax,0x1800b0','tick_ok:',f'    mov DWORD PTR [{c.b}+{c.off("results")}+ecx*8],eax')
    c.add(f'    inc DWORD PTR {c.mem("pass_index")}',f'    cmp DWORD PTR {c.mem("pass_index")},PASSES','    jb pass_loop','    ret','scenario:')
    # The events keep their captured ordering and approximate dispatch position.
    bounds=[0]+[(a['first']+b['first'])//2 for a,b in zip(frame['windows'],frame['windows'][1:])]+[frame['dispatches']+1]
    events=iter(frame['input']);event=next(events,None)
    def chunk(w,n):
        if n:c.add(f'    mov ecx,{n}',f'    call group_{w}')
    for w in range(len(graphs)):
        pos=0
        while event and event['seq']<bounds[w+1]:
            end=(max(event['seq']-bounds[w],0)*(ROUNDS//4))//(bounds[w+1]-bounds[w]);chunk(w,end-pos);pos=end
            c.add(f'    mov eax,{event["kind"]}',f'    mov edx,{event["a"]}',f'    mov ecx,{event["b"]}',f'    mov esi,{event["c"]}',f'    mov edi,{event["d"]}','    call input_event')
            event=next(events,None)
        chunk(w,ROUNDS//4-pos)
    assert event is None
    c.add('    ret','input_event:')
    # Fixed synthetic cursor/background update. No real device input.
    c.add(f'    rol DWORD PTR {c.mem("input_hash")},3',f'    xor DWORD PTR {c.mem("input_hash")},eax',f'    add DWORD PTR {c.mem("input_hash")},edx',f'    xor DWORD PTR {c.mem("input_hash")},ecx',f'    add DWORD PTR {c.mem("input_hash")},esi',f'    xor DWORD PTR {c.mem("input_hash")},edi','    cmp eax,1','    je mouse_event',f'    xor DWORD PTR {c.mem("menu_state")},edx',f'    add DWORD PTR {c.mem("menu_state")},ecx','    ret','mouse_event:',f'    add DWORD PTR {c.mem("cursor_x")},edx',f'    add DWORD PTR {c.mem("cursor_y")},ecx',f'    cmp DWORD PTR {c.mem("cursor_x")},0','    jge mouse_x_nonnegative',f'    mov DWORD PTR {c.mem("cursor_x")},0','mouse_x_nonnegative:',f'    cmp DWORD PTR {c.mem("cursor_x")},56','    jle mouse_x_ok',f'    mov DWORD PTR {c.mem("cursor_x")},56','mouse_x_ok:',f'    cmp DWORD PTR {c.mem("cursor_y")},0','    jge mouse_y_nonnegative',f'    mov DWORD PTR {c.mem("cursor_y")},0','mouse_y_nonnegative:',f'    cmp DWORD PTR {c.mem("cursor_y")},56','    jle mouse_y_ok',f'    mov DWORD PTR {c.mem("cursor_y")},56','mouse_y_ok:',f'    mov eax,DWORD PTR {c.mem("cursor_y")}','    shl eax,6',f'    add eax,DWORD PTR {c.mem("cursor_x")}',f'    mov edx,DWORD PTR {c.mem("previous_cursor")}',f'    mov DWORD PTR {c.mem("previous_cursor")},eax')
    c.addr('esi','framebuffer');c.add('    add edx,esi','    add esi,eax','    mov ecx,8','    mov eax,edi','    or eax,0x51515151','mouse_rows:',f'    mov DWORD PTR [{"rdx" if host else "edx"}],0',f'    mov DWORD PTR [{"rdx" if host else "edx"}+4],0',f'    mov DWORD PTR [{"rsi" if host else "esi"}],eax',f'    mov DWORD PTR [{"rsi" if host else "esi"}+4],eax','    add edx,64','    add esi,64','    loop mouse_rows','    ret')
    for wi,(nodes,edges,path,routes,steps) in enumerate(graphs):
        c.add(f'group_{wi}:',f'group_loop_{wi}:')
        c.push('ecx')
        for b in range(4): c.add(f'    call w{wi}_b{b%banks}')
        c.pop('ecx');c.add(f'    dec ecx',f'    jnz group_loop_{wi}','    ret')
        # Fill just those initial stack words which can be popped before any
        # corresponding push in the observed window. Interrupts only write
        # below the current ESP, so these values stay deterministic.
        depth=0;high=0
        for _,_,_,a,_ in steps:
            m=a.split()[0];depth+=4 if m in ('pop','popa') else -4 if m=='push' else 0;high=max(high,depth)
        for b in range(banks):
            pref=f'w{wi}_b{b}';c.add(pref+':')
            for r in ('ebx','ebp','esi','edi'):c.push(r)
            c.add(f'    mov DWORD PTR {c.mem("saved_sp")},esp')
            for i in range(0,high,4):c.add(f'    mov DWORD PTR {c.mem("scratch_stack",1024+i)},0x{(0x12345678+i)&0xffffffff:08x}')
            c.addr('esp','scratch_stack',1024);c.addr('ebp',f'route_{wi}')
            c.add('    mov eax,0x31415926','    mov edx,0x27182818','    mov ecx,0x10203040')
            c.model(0,nodes[path[0]][0][1]);c.add(f'    jmp {pref}_n{path[0]}')
            for ni,node in enumerate(nodes):
                c.add(f'{pref}_n{ni}:')
                for ip,seg,_,asm in node:c.op(ip,asm)
                e=edges[ni]
                if len(e)>1:
                    c.add(f'    movzx ecx,BYTE PTR [{c.bp}]','    inc ebp')
                    for k in range(len(e)-1): c.add(f'    cmp ecx,{k}',f'    je {pref}_e{ni}_{k}')
                    c.add(f'    jmp {pref}_e{ni}_{len(e)-1}')
                for k,target in enumerate(e):
                    c.add(f'{pref}_e{ni}_{k}:')
                    c.model(node[0][1],nodes[target][0][1] if target!=-1 else 0)
                    c.add(f'    jmp {pref}_n{target}' if target!=-1 else f'    jmp {pref}_end')
            c.add(pref+'_end:',f'    lea edx,{c.mem(f"route_{wi}",len(routes))}','    cmp ebp,edx',f'    je {pref}_route_ok',f'    inc DWORD PTR {c.mem("route_errors")}',pref+'_route_ok:',f'    rol DWORD PTR {c.mem("checksum")},7',f'    xor DWORD PTR {c.mem("checksum")},eax',f'    add DWORD PTR {c.mem("checksum")},ecx',f'    inc DWORD PTR {c.mem("window_count")}',f'    mov esp,DWORD PTR {c.mem("saved_sp")}')
            for r in ('edi','esi','ebp','ebx'):c.pop(r)
            c.add('    ret')
        c.add(f'route_{wi}:','    .byte '+','.join(map(str,routes)) if routes else '    .byte 0')
    # Keep writable PM32 state off every code page even at an arbitrary
    # DOS paragraph load address. Route bytes above are read-only.
    if not host:c.add('.zero 4096')
    c.add('.balign 4')
    # linear_base and results must be in the first 64KiB for real-mode reporting;
    # they are declared in the DOS wrapper (before the generated code).
    if host:
        c.add('linear_base: .long 0','results: .zero PASSES*8')
    for lbl in ('pass_index','checksum','input_hash','cursor_x','cursor_y','menu_state','window_count','route_errors','previous_cursor','saved_sp','start_tick'):c.add(lbl+': .long 0')
    c.add('scratch: .zero 4096','framebuffer: .zero 4096','scratch_stack: .zero 2048')
    if host:c.add('.balign 16','main_stack: .zero 8192','main_stack_end:')
    c.add('image_end:')
    stats={'windows':len(graphs),'sampled_steps':sum(len(g[4]) for g in graphs),'dynamic_fragments':sum(len(g[2]) for g in graphs),'unique_fragments':sum(len(g[0]) for g in graphs),'route_bytes':sum(len(g[3]) for g in graphs),'input_events':len(frame['input']),'rounds_per_window':ROUNDS,'passes':PASSES,'banks':banks,'reference_steps_per_pass':sum(len(g[4]) for g in graphs)*ROUNDS,'fragment_lengths':dict(sorted(collections.Counter(len(g[0][i]) for g in graphs for i in g[2]).items()))}
    return '\n'.join(c.lines)+'\n',stats


def assemble(src,out,host,tmp):
    asm=tmp/'bench.s';obj=tmp/'bench.o';elf=tmp/'bench.elf';asm.write_text(src)
    run('as','--64' if host else '--32',str(asm),'-o',str(obj))
    script=tmp/'layout.ld'
    script.write_text('ENTRY(image_start)\nPHDRS { bench PT_LOAD FLAGS(7); }\nSECTIONS { . = '+('0x400000' if host else '0')+'; .text : { *(.text) } :bench }\n')
    run('ld','-m','elf_x86_64' if host else 'elf_i386','-T',str(script),str(obj),'-o',str(elf))
    if host:
        out.write_bytes(elf.read_bytes());out.chmod(0o755);return
    syms={x[2]:int(x[0],16) for line in run('nm','-n',str(elf),capture_output=True,text=True).stdout.splitlines() if len(x:=line.split())==3}
    raw=tmp/'image.bin';run('objcopy','-O','binary',str(elf),str(raw));body=raw.read_bytes()
    assert syms['image_start']==0 and syms['rm_stack_end']<0x10000 and syms['results']<0x10000 and syms['image_end']==len(body)
    size=len(body)+32
    header=struct.pack('<14H',0x5a4d,size%512,(size+511)//512,0,2,0,0xffff,0,syms['rm_stack_end'],0,0,0,0x1c,0)+b'\0'*4
    out.write_bytes(header+body)


def main():
    ap=argparse.ArgumentParser(description=__doc__);ap.add_argument('capture',type=pathlib.Path);ap.add_argument('--out',type=pathlib.Path,default=pathlib.Path('.'));args=ap.parse_args();args.out.mkdir(parents=True,exist_ok=True)
    f=read_frame(args.capture)
    with tempfile.TemporaryDirectory() as d:
        tmp=pathlib.Path(d);decoded=decode(f,tmp);expected=None
        for banks in (1,4):
            host,stats=make_code(f,decoded,banks,True,0);h=tmp/'host';assemble(host,h,True,tmp)
            b=run(str(h),capture_output=True).stdout
            if len(b)!=PASSES*8: raise ValueError('invalid host output')
            values=[struct.unpack_from('<II',b,i*8)[1] for i in range(PASSES)]
            if len(set(values))!=1 or expected is not None and values[0]!=expected:raise ValueError(f'checksum mismatch {values}')
            expected=values[0];src,stats=make_code(f,decoded,banks,False,expected);out=args.out/f'PMB{banks}.EXE';assemble(src,out,False,tmp)
            stats['benchmark_version']=2;stats['windows_per_pass']=stats['windows']*ROUNDS;stats['expected_checksum']=f'{expected:08X}';stats['exe_bytes']=out.stat().st_size;stats['capture_sha256']=hashlib.sha256(args.capture.read_bytes()).hexdigest();stats['exe_sha256']=hashlib.sha256(out.read_bytes()).hexdigest()
            (args.out/f'pmb{banks}.json').write_text(json.dumps(stats,indent=2)+'\n');print(out,stats)
            (args.out/f'pmb{banks}.s').write_text(src)

if __name__=='__main__':main()
