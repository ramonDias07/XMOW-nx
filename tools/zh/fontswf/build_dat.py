# XMOW zh: builds chinese.dat.
# chinese.dat holds no game data: only recipes that rebuild six files from the player's own disc.
# A recipe is a list of ops: COPY (range of the source file) or LIT (our bytes: Chinese strings, CJK glyphs, numbers).
#
# usage: build_dat.py <game_root> <WGame.bin (ue3pkg unpack of WGame.xxx)> <zh_strings.json> <out chinese.dat>
#                     <regular otf> <bold otf> <dir with ue3pkg unpacks of the UFont packages (<name>.bin)>
#
# zh4 (01/12): Chinese characters are stored with private codes (ufont_zh.charmap) so the UE3 texture fonts only grow
# to ~4900 Characters; the same codes are used in Coalesced and in the GFx fontlib.
import sys, struct, json, zlib, io, os
sys.path.insert(0, __file__.rsplit('\\', 1)[0] if '\\' in __file__ else '.')
import swf, glyphs, pkg, ufont_zh

ROOT, WBIN, JS, OUT = sys.argv[1:5]
FONT_R = sys.argv[5] if len(sys.argv) > 5 else None
FONT_B = sys.argv[6] if len(sys.argv) > 6 else None
PKGDIR = sys.argv[7]
crc = lambda b: zlib.crc32(b) & 0xFFFFFFFF

from recipe import Recipe

def fstr_read(b, p):
    n = struct.unpack('>i', b[p:p + 4])[0]; p += 4
    if n < 0: v = b[p:p - 2 * n].decode('utf-16-be'); p += -2 * n
    else: v = b[p:p + n].decode('latin-1'); p += n
    return v.rstrip('\0'), p
def fstr_write(v):
    try:
        e = (v + '\0').encode('latin-1'); return struct.pack('>i', len(e)) + e
    except UnicodeEncodeError:
        # zh6 (02/12): the engine reads Coalesced UTF-16 text as little-endian (zh6e log: 0x1280 0x0D2C 0x0C59 0x0B8E arrived as 8012 2C0D 590C 8E0B)
        e = (v + '\0').encode('utf-16-le'); return struct.pack('>i', -(len(e) // 2)) + e

# ---------- Coalesced ----------
zh = json.load(open(JS, encoding='utf-8'))
table = {}
for e in zh:
    if e['src'] != 'skip' and e['zh'] != e['en']:
        table[(e['file'], e['section'], e['key'], e['en'])] = e['zh']
chars = set(''.join(table.values()))
cmap = ufont_zh.charmap(chars)
M = lambda v: ''.join(cmap.get(c, c) for c in v)
print('charmap: %d characters above U+00FF -> U+%04X..U+%04X' % (len(cmap), min(map(ord, cmap.values())), max(map(ord, cmap.values()))))
cpath = ROOT + r'\WGame\Localization\Xenon\Coalesced_int.bin'
C = open(cpath, 'rb').read(); rc = Recipe(C)
p = 0; nf = struct.unpack('>I', C[:4])[0]; p = 4; last = 0; done = 0; total = 0
for _ in range(nf):
    fn, p = fstr_read(C, p); ns = struct.unpack('>I', C[p:p + 4])[0]; p += 4
    for _ in range(ns):
        sn, p = fstr_read(C, p); nk = struct.unpack('>I', C[p:p + 4])[0]; p += 4
        for _ in range(nk):
            k, p = fstr_read(C, p); vs = p; v, p = fstr_read(C, p); total += 1
            z = table.get((fn, sn, k, v))
            if z is not None:
                rc.copy(last, vs - last); rc.lit(fstr_write(M(z))); last = p; done += 1
assert p == len(C), (p, len(C))
rc.copy(last, len(C) - last)
print('coalesced: %d entries, %d replaced (table %d), %d -> %d bytes, %d ops' % (total, done, len(table), len(C), len(rc.out), len(rc.ops)))

# ---------- WGame (decompressed image + merged fontlib appended) ----------
D = open(WBIN, 'rb').read(); rw = Recipe(D)
P = pkg.load(D); i = pkg.find_fontlib(P); e = P['ex'][i]
ser = D[e['off']:e['off'] + e['size']]
cnt = struct.unpack('>i', ser[28:32])[0]; orig = ser[32:32 + cnt]; swf_off = e['off'] + 32
T, _ = swf.tags(orig); nb = {}
gR = glyphs.build(FONT_R, ''.join(c for c in chars if ord(c) > 0x7F))
gB = glyphs.build(FONT_B, ''.join(c for c in chars if ord(c) > 0x7F))
miss = [c for c in chars if ord(c) > 0x7F and ord(c) not in {g['code'] for g in gR}]
assert not miss, miss
for x in gR + gB:
    if x['code'] > 0xFF: x['code'] = ord(cmap[chr(x['code'])])
for t, a, q, L in T:
    if t == 75:
        f = swf.parse_font3(orig[q:q + L]); name = f['name'].decode('latin-1').rstrip('\0')
        have = set(f['codes']); lack = [c for c in chars if ord(c) not in have]
        g = gB if 'Elephant' in name else gR
        nb[a] = swf.build_font3(f, g)
        print('font %s: %d glyphs + %d (bold=%s), still missing: %s' % (name, len(f['codes']), len([x for x in g if x['code'] not in have]), 'Elephant' in name, ''.join(c for c in lack if ord(c) <= 0xFF and ord(c) not in have)))
newswf = swf.rebuild_swf(orig, nb)
newser_head = ser[:20] + struct.pack('>iii', len(newswf) + 4, struct.unpack('>i', ser[24:28])[0], len(newswf))
rest_off = e['off'] + 32 + cnt; rest_len = e['size'] - 32 - cnt
newlen = 32 + len(newswf) + rest_len
# zh2 test (01/12): the image keeps PKG_StoreCompressed (0x02000000) with 0 chunks, and ULinkerLoad then crashes
# (sub_825750A0 reads CompressedChunks.Last() of an empty array). Clear the flag so the plain loader path is used.
fp = P['flagpos']; nflags = P['flags'] & ~0x02000000
print('wgame package flags 0x%08X -> 0x%08X' % (P['flags'] & 0xFFFFFFFF, nflags & 0xFFFFFFFF))
rw.copy(0, fp); rw.lit(struct.pack('>I', nflags & 0xFFFFFFFF)); rw.copy(fp + 4, e['szpos'] - fp - 4); rw.lit(struct.pack('>ii', newlen, len(D))); rw.copy(e['szpos'] + 8, len(D) - e['szpos'] - 8)
rw.copy(e['off'], 20); rw.lit(newser_head[20:]); rw.diff(newswf, swf_off, cnt); rw.copy(rest_off, rest_len)
ref, _ = pkg.patch(D, newswf); ref = bytearray(ref); ref[fp:fp + 4] = struct.pack('>I', nflags & 0xFFFFFFFF); assert bytes(rw.out) == bytes(ref)
lits = sum(len(o[1]) for o in rw.ops if o[0] == 1)
print('wgame: %d -> %d bytes, %d ops, %d literal bytes' % (len(D), len(rw.out), len(rw.ops), lits))

# ---------- UE3 texture fonts (UFont): CJK pages + Characters, appended exports ----------
UPKG = [('Engine', [(28283, FONT_R)]),  # zh5 (02/12): EngineFonts.SmallFont is also cooked in Engine.xxx, which loads first
        ('Startup_int', [(61, FONT_R), (62, FONT_R), (63, FONT_R), (64, FONT_R)]),          # EngineFonts L/M/S/Tiny
        ('OnlineSubsystemLive_LOC_int', [(0, FONT_R), (1, FONT_R), (2, FONT_R), (3, FONT_R)]),  # copies + UI_Fonts.MediumFont
        ('sent1a_cin_intro_LOC_int', [(0, FONT_B)])]                                        # UI_Fonts.FontMedium (bold)
upk = []
for name, fonts in UPKG:
    U = open(os.path.join(PKGDIR, name + '.bin'), 'rb').read(); ru = Recipe(U)
    ufont_zh.patch_package(U, fonts, cmap, ru, print)
    print('%s: %d -> %d bytes, %d ops, %d literal bytes' % (name, len(U), len(ru.out), len(ru.ops), sum(len(o[1]) for o in ru.ops if o[0] == 1)))
    upk.append((name, ru))

# ---------- TOC ----------
tpath = ROOT + r'\WGame\Xbox360TOC.txt'
Tx = open(tpath, 'rb').read(); rt = Recipe(Tx); last = 0
sizes = {b'..\\WGame\\CookedXenon\\WGame.xxx': len(rw.out), b'..\\WGame\\Localization\\Xenon\\Coalesced_int.bin': len(rc.out)}
for name, ru in upk: sizes[b'..\\WGame\\CookedXenon\\' + name.encode() + b'.xxx'] = len(ru.out)
seen = set(); pos = 0
for line in Tx.split(b'\n'):
    parts = line.rstrip(b'\r').split(b' ')
    if len(parts) >= 4 and parts[3] in sizes:
        rt.copy(last, pos - last); rt.lit(str(sizes[parts[3]]).encode()); last = pos + len(parts[0]); seen.add(parts[3])
    pos += len(line) + 1
rt.copy(last, len(Tx) - last)
assert rt.out.count(b'\n') == Tx.count(b'\n') and seen == set(sizes), set(sizes) - seen
print('toc: %d -> %d bytes' % (len(Tx), len(rt.out)))

# ---------- chinese.dat ----------
def entry(kind, path, r):
    pb = path.encode()
    return struct.pack('<BH', kind, len(pb)) + pb + struct.pack('<IIII', len(r.src), crc(r.src), len(r.out), crc(bytes(r.out))) + r.blob()
body = entry(0, 'WGame/Localization/Xenon/Coalesced_int.bin', rc) + entry(1, 'WGame/CookedXenon/WGame.xxx', rw)
body += b''.join(entry(1, 'WGame/CookedXenon/%s.xxx' % name, ru) for name, ru in upk) + entry(0, 'WGame/Xbox360TOC.txt', rt)
dat = b'XMZH' + struct.pack('<III', 1, 3 + len(upk), crc(body)) + body
open(OUT, 'wb').write(dat)
print('chinese.dat %d bytes, crc %08x; wgame src crc %08x out crc %08x' % (len(dat), crc(body), crc(D), crc(bytes(rw.out))))
