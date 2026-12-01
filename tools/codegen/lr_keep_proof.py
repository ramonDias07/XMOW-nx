"""Proof that every lr_keep_returns address of the flavor toml is emitted as `ctx.lr = 0xADDR;` in the generated code.
Usage: lr_keep_proof.py <flavor.toml> <generated/default> <out.tsv>   (exit 1 if any is missing)"""
import re, sys, glob, os
toml, gen, out = sys.argv[1:4]
t = open(toml, encoding="utf-8").read()
blk = re.search(r"lr_keep_returns\s*=\s*\[(.*?)\]", t, re.S).group(1)
addrs = [int(x, 16) for x in re.findall(r"0x([0-9A-Fa-f]+)", blk)]
found = {a: [] for a in addrs}
pat = re.compile(r"\b(?:ctx\.|L_)lr = 0x([0-9A-Fa-f]+);")
alls = 0
for f in sorted(glob.glob(os.path.join(gen, "xmow_recomp.*.cpp"))):
    for m in pat.finditer(open(f, encoding="utf-8", errors="ignore").read()):
        alls += 1
        a = int(m.group(1), 16)
        if a in found and os.path.basename(f) not in found[a]:
            found[a].append(os.path.basename(f))
miss = 0
with open(out, "w", encoding="utf-8", newline="\n") as o:
    o.write("address\tfound\tfile\n")
    for a in addrs:
        ok = bool(found[a]); miss += not ok
        o.write("0x%08X\t%s\t%s\n" % (a, "yes" if ok else "NO", ",".join(found[a])))
print("lr_keep_returns:", len(addrs), "addresses,", miss, "missing; total `ctx.lr = 0x` stores in code:", alls)
sys.exit(1 if miss else 0)
