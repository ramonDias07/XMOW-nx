# tail_share_audit.py (XMOW 0.1.36): with non_volatile_as_local, a parent that keeps rN as a C++ local and
# tail-calls (call + return, no spill to ctx) a function that reads ctx.rN before writing it hands it a stale value.
# Case found 29/11: sub_82C43B08 -> sub_82C4431C -> sub_82C44338 -> sub_82C44370 reads ctx.r31 (=0) -> read of 0x60.
# Usage: tail_share_audit.py <generated/default dir>  -> lists parent, callee, registers (share_registers candidates).
import re, sys, glob, os
NV = set(['r%d'%i for i in range(13,32)]+['f%d'%i for i in range(14,32)]+['v%d'%i for i in range(64,128)]+['cr2','cr3','cr4'])
fn = {}
for p in glob.glob(os.path.join(sys.argv[1],'xmow_recomp.*.cpp')):
    cur=None; buf=[]
    for ln in open(p,encoding='utf-8',errors='replace'):
        m=re.match(r'DEFINE_REX_FUNC\((sub_[0-9A-F]+)\)',ln)
        if m: cur=m.group(1); buf=[]; fn[cur]=buf; continue
        if cur and not ln.lstrip().startswith('//'): buf.append(ln)
CALL=re.compile(r'\b(sub_[0-9A-F]+)\(ctx, base\);')
def first_reads(name, seen):
    # registers read from ctx before any write, in straight textual order (conservative: any branch)
    if name in seen or name not in fn: return set()
    seen=seen|{name}; written=set(); reads=set()
    for ln in fn[name]:
        m=CALL.search(ln)
        if m:
            for r in first_reads(m.group(1),seen)-written: reads.add(r)
            continue
        lhs=None
        a=re.match(r'\s*ctx\.(\w+)(\.\w+)?\s*=(?!=)',ln)
        rhs=ln.split('=',1)[1] if a else ln
        for r in re.findall(r'ctx\.(\w+)\b',rhs):
            if r in NV and r not in written: reads.add(r)
        if a and a.group(1) in NV: written.add(a.group(1))
    return reads
out=[]
for f,body in fn.items():
    locs=set(re.findall(r'^\s*PPC\w*Register (\w+)\{\};',''.join(body[:80]),re.M))&NV
    if not locs: continue
    for i,ln in enumerate(body):
        m=CALL.search(ln)
        if not m or i+1>=len(body) or 'return;' not in body[i+1]: continue
        if 'const auto s_' in body[i-1]: continue
        bad=first_reads(m.group(1),set())&locs
        if bad: out.append((f,m.group(1),sorted(bad)))
seen=set()
for f,c,b in sorted(out):
    if (f,c) in seen: continue
    seen.add((f,c)); print(f,c,' '.join(b))
print('total',len(seen),'pares; callees distintos',len({c for _,c in seen}),file=sys.stderr)
