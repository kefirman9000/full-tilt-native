# lift32.py ANNOT : fold Borland cdecl call sequences of an annot.py listing into one-line calls
#   push v; push code; mov r,[part]; push r; mov r2,[r]; call [r2+0x4]  ->  part.Message(code, v)
#   pushes + call 0xADDR (+ add esp,N)                                     ->  CALL name(args)
import re, sys
FL = re.compile(r'\s*;\s*([-0-9.]+f)$')
def clean(op):
    op = op.replace('DWORD PTR ', '')
    return op
out = []
skipadd = False
prologue = True
pend = []     # pending pushes: (index in out, text)
regs = {}     # reg -> (index in out of the mov, source text)
VIRT = {'0x4': 'Message', '0x18': 'V18', '0x10': 'PutScoring', '0x8': 'V8', '0xc': 'Vc', '0x14': 'V14'}
for line in open(sys.argv[1]):
    line = line.rstrip('\n')
    if line.startswith('===='):
        out.append(line); pend.clear(); regs.clear(); prologue = True; continue
    m = re.match(r'  ([0-9a-f]+): (.*?)(  ;.*)?$', line)
    if not m or not m.group(2).strip() or m.group(2) == 'nop':
        continue
    a, ins, note = m.group(1), m.group(2).strip(), (m.group(3) or '').strip()[2:]
    if ins in ('push ebp', 'mov ebp,esp') or re.match(r'(push|pop) (ebx|esi|edi|ecx)$', ins) and False:
        pass
    if prologue and re.match(r'(push (ebp|ebx|esi|edi|ecx)|mov ebp,esp|sub esp,|add esp,0xff)', ins):
        continue
    prologue = False
    if re.match(r'pop (ebx|esi|edi|ebp)$', ins) or ins == 'mov esp,ebp':
        continue
    mm = re.match(r'push (.*)$', ins)
    if mm:
        src = clean(mm.group(1))
        if src in regs:
            src = '%s=%s' % (src, regs[src][1])
        mf = FL.search(' ; ' + note) if note else None
        if note.endswith('f') and re.match(r'-?[0-9.]+f$', note): src = note
        elif note.startswith('text'): src += ' {' + note + '}'
        elif re.match(r'^-?\d+$', note or ''): src = note
        out.append('  %s: push %s' % (a, src)); pend.append((len(out) - 1, src)); continue
    mm = re.match(r'mov (e[a-d]x|esi|edi),(.*)$', ins)
    if mm:
        out.append('  %s: %s' % (a, ins))
        regs[mm.group(1)] = (len(out) - 1, clean(mm.group(2)))
        # a mov of a register clobbers aliases
        continue
    mm = re.match(r'call (DWORD PTR )?\[(e[a-d]x|esi|edi)\+(0x[0-9a-f]+)\]$', ins)
    if mm:
        slot = VIRT.get(mm.group(3), 'V' + mm.group(3))
        reg = mm.group(2)
        # vtable load: mov reg,[obj]
        if reg in regs and out[regs[reg][0]] and re.search(r'mov %s,DWORD PTR \[e[a-d]x\]$' % reg, out[regs[reg][0]]): out[regs[reg][0]] = None
        n = 3 if slot == 'Message' else (1 if slot == 'V18' else 3 if slot == 'PutScoring' else 1)
        args = pend[-n:] if len(pend) >= n else pend[:]
        for i, _ in args: out[i] = None
        del pend[-len(args):]
        vals = [s for _, s in args][::-1]
        obj = vals[0] if vals else '?'
        out.append('  %s: %s.%s(%s)' % (a, obj, slot, ', '.join(vals[1:])))
        regs.clear(); skipadd = True; continue
    mm = re.match(r'call 0x([0-9a-f]+)$', ins)
    if mm:
        out.append(('  %s: CALL %s' % (a, mm.group(1))) + ('  ; ' + note if note else '')); pend_call = len(out) - 1
        regs.clear(); continue
    mm = re.match(r'add esp,0x([0-9a-f]+)$', ins)
    if mm and skipadd:
        skipadd = False; continue
    skipadd = False
    if mm and out and out[-1] and 'CALL' in out[-1]:
        n = int(mm.group(1), 16) // 4
        args = pend[-n:]
        for i, _ in args: out[i] = None
        del pend[-n:]
        vals = [s for _, s in args][::-1]
        out[-1] = out[-1].replace('CALL %s' % out[-1].split('CALL ')[1].split()[0], 'CALL %s(%s)' % (out[-1].split('CALL ')[1].split()[0], ', '.join(vals)), 1)
        continue
    mm = re.match(r'pop (ecx|edx)$', ins)
    if mm and out and out[-1] and 'CALL' in out[-1] and '(' not in out[-1].split('CALL ')[1].split()[0]:
        args = pend[-1:]
        for i, _ in args: out[i] = None
        del pend[-1:]
        vals = [s for _, s in args]
        t = out[-1].split('CALL ')[1].split()[0]
        out[-1] = out[-1].replace('CALL ' + t, 'CALL %s(%s)' % (t, ', '.join(vals)), 1)
        continue
    if re.match(r'ret', ins): pend.clear()
    if re.match(r'(j\w+|ret)', ins): regs.clear()
    else:
        mr = re.match(r'(\w+) (e[a-d]x|esi|edi)\b', ins)
        if mr and mr.group(2) in regs: regs.pop(mr.group(2))
    out.append('  %s: %s%s' % (a, ins, ('  ; ' + note) if note else ''))
lines = [l for l in out if l is not None]
helpers = {}
import os
hf = os.environ.get('HELPERS')
if hf:
    for l in open(hf):
        l = l.strip()
        if l and not l.startswith('#'):
            a_, n_ = l.split(None, 1); helpers[a_.replace('0x', '').lstrip('0')] = n_.split('(')[0]
res = []
for i, l in enumerate(lines):
    mm = re.match(r'  [0-9a-f]+: mov (e[a-d]x|esi|edi),(?:DWORD PTR )?(\[[A-Za-z_][A-Za-z_0-9]*\])$', l)
    if mm and i + 1 < len(lines) and (mm.group(1) + '=' + mm.group(2)) in lines[i + 1] and '.' in lines[i + 1]:
        continue
    l = re.sub(r'(DWORD PTR )?\[ebp\+0x([0-9a-f]+)\]', lambda m: 'arg%d' % ((int(m.group(2), 16) - 8) // 4 + 1), l)
    l = re.sub(r'(DWORD PTR )?\[ebp-0x([0-9a-f]+)\]', lambda m: 'local%s' % m.group(2), l)
    l = re.sub(r'CALL ([0-9a-f]+)', lambda m: 'CALL ' + helpers.get(m.group(1), m.group(1)), l)
    l = re.sub(r'(e[a-d]x|esi|edi)=(\[[A-Za-z_][A-Za-z_0-9]*\])\.', lambda m: m.group(2)[1:-1] + '.', l)
    res.append(l)
print('\n'.join(res))
