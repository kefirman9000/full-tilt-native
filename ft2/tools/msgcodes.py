# msgcodes.py EXE ADDR : the message codes a Message(this, code, value) function switches on, with their targets
import re, subprocess, sys, struct
exe = sys.argv[1]; fa = int(sys.argv[2], 16)
exec(open(''+__import__('os').path.join(__import__('os').path.dirname(__import__('os').path.abspath(__file__)), 'pe.py')+'').read())
p = PE(exe); b = p.b
out = subprocess.run(['objdump', '-d', '-M', 'intel', '--start-address=%#x' % fa, '--stop-address=%#x' % (fa + 0x600), exe], capture_output=True, text=True).stdout
lines = []
for l in out.splitlines():
    m = re.match(r'\s+([0-9a-f]+):\s+(?:[0-9a-f]{2} )+\s*(.*)', l)
    if m: lines.append((int(m.group(1), 16), re.sub(r'\s+', ' ', m.group(2).strip())))
codes = {}
reg = None; acc = 0
for i, (a, ins) in enumerate(lines):
    if ins == 'ret' and i > 5 and not codes: break
    m = re.match(r'mov (e[a-d]x|esi|edi),(e[a-d]x|esi|edi)$', ins)
    if m and reg is None and i < 12: pass
    m = re.match(r'mov (e[a-d]x),(e[sd]i|e[a-d]x|DWORD PTR \[ebp\+0xc\])$', ins)
    if m and i < 14: reg = m.group(1); acc = 0; continue
    if reg is None: continue
    m = re.match(r'sub %s,0x([0-9a-f]+)$' % reg, ins)
    if m: acc += int(m.group(1), 16); continue
    if ins == 'dec %s' % reg: acc += 1; continue
    if ins == 'inc %s' % reg: acc -= 1; continue
    m = re.match(r'add %s,0x([0-9a-f]+)$' % reg, ins)
    if m: acc -= int(m.group(1), 16); continue
    m = re.match(r'je 0x([0-9a-f]+)', ins)
    if m and i > 0 and (lines[i-1][1].startswith(('sub', 'dec', 'inc', 'add'))):
        codes.setdefault(acc, m.group(1))
    m = re.match(r'cmp %s,0x([0-9a-f]+)$' % reg, ins)
    if m:
        v = acc + int(m.group(1), 16)
        nxt = lines[i+1][1]
        if nxt.startswith('je '): codes.setdefault(v, nxt.split('0x')[1])
        if nxt.startswith(('ja ', 'jg ')):
            # jump table
            for k in range(i+2, i+6):
                mm = re.match(r'jmp DWORD PTR \[%s\*4\+0x([0-9a-f]+)\]' % reg, lines[k][1])
                if mm:
                    t = int(mm.group(1), 16)
                    for c in range(int(m.group(1), 16) + 1):
                        codes.setdefault(acc + c, '%x(tbl)' % struct.unpack_from('<I', b, p.va2off(t) + 4*c)[0])
                    break
    if re.match(r'(jmp|ret)', ins) and len(codes) > 0 and i > 60: break
print(' '.join('%d->%s' % (c, codes[c]) for c in sorted(codes)))
