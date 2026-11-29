# gname.py EXE GHIDRA_C GROUPS_TXT HELPERS STRINGS LO HI OUT : the rule module of a Ghidra dump with part names,
# helper names and text ids filled in
import re, struct, sys
exe, cfile, groups, helpers, strfile, lo, hi, out = sys.argv[1:9]
lo, hi = int(lo, 16), int(hi, 16)
exec(open(''+__import__('os').path.join(__import__('os').path.dirname(__import__('os').path.abspath(__file__)), 'pe.py')+'').read())
p = PE(exe); b = p.b
names = set()
for l in open(groups):
    for w in re.findall(r'[A-Za-z_][A-Za-z0-9_]+', l):
        names.add(w)
def s_at(va):
    try:
        o = p.va2off(va); e = b.index(b'\0', o); t = b[o:e]
        return t.decode() if 2 < len(t) < 40 and re.match(rb'^[A-Za-z_][A-Za-z0-9_]*$', t) else None
    except Exception: return None
glob = {}
for s in p.secs:
    if s[0] in ('CODE', '.text'): continue
    for off in range(s[3], s[3] + s[4] - 8, 4):
        v = struct.unpack_from('<I', b, off)[0]
        n = s_at(v) if v else None
        if n and n in names:
            glob[p.off2va(off) + 4] = n
help_ = {}
for l in open(helpers):
    l = l.strip()
    if l and not l.startswith('#'):
        a, n = l.split(None, 1); help_[int(a, 16)] = n.split('(')[0].strip()
texts = {}
for l in open(strfile):
    m = re.match(r'(\d+) (.*)', l)
    if m: texts[int(m.group(1))] = m.group(2)[:50]
c = open(cfile).read()
parts = re.split(r'^// ===== ', c, flags=re.M)[1:]
o = open(out, 'w')
for part in parts:
    m = re.match(r'(\S+) @ ([0-9a-f]+)', part)
    a = int(m.group(2), 16)
    if not lo <= a < hi: continue
    t = part
    t = re.sub(r'DAT_00([0-9a-f]{6})', lambda m: glob.get(int(m.group(1), 16), m.group(0)), t)
    t = re.sub(r'FUN_00([0-9a-f]{6})', lambda m: help_.get(int(m.group(1), 16), m.group(0)), t)
    o.write('// ===== ' + t)
print(len(glob), 'part globals')
