# XMOW zh (01/12): CJK glyphs for the UE3 texture fonts (UFont), the ones that draw the title screen, HUD and subtitles.
#
# The zh3 console test showed the Chinese strings as boxes: those screens do not use the GFx fontlib but UFont objects
# (EngineFonts.* in Startup_int.xxx and OnlineSubsystemLive_LOC_int.xxx, UI_Fonts.* in the LOC packages), 256
# characters each, no remap (a code >= Characters.Num() draws the box).
#
# The Chinese characters are not stored with their Unicode codes: every character above U+00FF in the translation is
# given a code from CODE_BASE up (U+0600.., a range with no letter case and no glyphs in these fonts), both in the
# Coalesced strings and in the GFx fontlib. So each UFont only grows from 256 to ~2650 Characters, with no CharRemap
# (the packages have no "IsRemapped" name to set it).
#
# Per font: one of its pages is enlarged (power of two) and keeps the original page at its top-left corner; the CJK
# glyphs (Noto Sans SC, white, antialiased alpha) go in the free area. Pages are DXT5, 360 tiled, 16-bit big endian.
# The changed exports are appended at the end of the unpacked package; only SerialSize/SerialOffset in the export
# table change, plus the absolute bulk data offsets inside the appended texture exports.
import struct, math
import numpy as np
from PIL import Image, ImageDraw, ImageFont
import pkg, ufont, x360tex as X

CODE_BASE = 0x0600

def charmap(chars):
    """chars: set of translation characters -> {char: mapped char} for every char above U+00FF.
    Codes: from CODE_BASE up, only caseless left-to-right letters (category Lo, bidi L), so no shaping, mirroring,
    combining or case mapping can touch them in UE3 or GFx."""
    import unicodedata as U
    hi = sorted(c for c in chars if ord(c) > 0xFF)
    codes = [cp for cp in range(CODE_BASE, 0x3000) if U.category(chr(cp)) == 'Lo' and U.bidirectional(chr(cp)) == 'L'
             and not 0x1100 <= cp < 0x1200]  # no conjoining Hangul jamo
    assert len(codes) >= len(hi), (len(codes), len(hi))
    return {c: chr(codes[i]) for i, c in enumerate(hi)}

def _alpha(D, P, ti):
    e = P['ex'][ti]; b = D[e['off']:e['off'] + e['size']]; t = ufont.texture(b, P['names']); m = t['mips'][0]
    assert t['fmt'] == 'PF_DXT5' and len(t['mips']) == 1, (t['fmt'], len(t['mips']))
    lin = X.swap16(X.untile(b[m['data']:m['data'] + m['size']], t['sx'] // 4, t['sy'] // 4))
    a = np.frombuffer(bytes(X.dxt5_alpha_decode(lin, t['sx'] // 4, t['sy'] // 4)), np.uint8).reshape(t['sy'], t['sx'])
    return t, b, lin, a

def _metrics(f, pages):
    """baseline row and cap height of the font (line coordinates), from the 'H' glyph."""
    su, sv, us, vs, ti, vo = f['chars'][ord('H')]
    a = pages[ti][sv:sv + vs, su:su + us]
    rows = np.nonzero(a.max(axis=1) >= 128)[0]
    top, bot = int(rows[0]) + vo, int(rows[-1]) + vo
    lh = max(c[3] + c[5] for c in f['chars'][32:127])
    return bot, bot - top + 1, lh

def _render(fontfile, chars, base, caph, lh):
    """renders chars; returns (size, [(char, img np.uint8 [lh, adv])])."""
    s = max(6, round(caph / 0.733))
    while True:
        F = ImageFont.truetype(fontfile, s)
        l, t, r, b = F.getbbox('国龘十', anchor='ls')  # tall ideographs
        if base + t >= 0 and base + b <= lh or s <= 6: break
        s -= 1
    out = []
    for c in chars:
        adv = max(1, round(F.getlength(c)))
        im = Image.new('L', (adv + 2, lh)); ImageDraw.Draw(im).text((1, base), c, font=F, fill=255, anchor='ls')
        out.append((c, np.array(im)[:, 1:adv + 1]))
    return s, out

def _dxt5_alpha_blocks(img):
    """img [h, w] uint8 (multiples of 4) -> little-endian DXT5 blocks (bytes), white color."""
    h, w = img.shape; hb, wb = h // 4, w // 4
    blk = img.reshape(hb, 4, wb, 4).transpose(0, 2, 1, 3).reshape(hb * wb, 16).astype(np.int32)
    a0 = blk.max(axis=1); a1 = blk.min(axis=1)
    k = np.arange(8)
    # palette for a0 > a1: a0, a1, then 6 interpolated
    pal = np.empty((len(blk), 8), np.int32); pal[:, 0] = a0; pal[:, 1] = a1
    for i in range(6): pal[:, 2 + i] = ((6 - i) * a0 + (i + 1) * a1) // 7
    idx = np.abs(blk[:, :, None] - pal[:, None, :]).argmin(axis=2)
    idx[a0 == a1] = 0
    bits = np.zeros(len(blk), np.uint64)
    for p in range(16): bits |= idx[:, p].astype(np.uint64) << np.uint64(3 * p)
    out = np.zeros((len(blk), 16), np.uint8)
    out[:, 0] = a0; out[:, 1] = a1
    for i in range(6): out[:, 2 + i] = ((bits >> np.uint64(8 * i)) & np.uint64(0xFF)).astype(np.uint8)
    out[:, 8:12] = 0xFF  # color0 = color1 = 0xFFFF (white), indices 0
    return out.tobytes()

def _pack(cells, w0, h0, lh):
    """shelf packing of glyph widths around the original page [0,w0)x[0,h0); returns (W, H, positions)."""
    for W, H in ((w, h) for e in range(14, 26) for w, h in ((2 ** ((e + 1) // 2), 2 ** (e // 2)),) if w >= w0 and h >= h0):
        pos = []; x = 0; y = 0; ok = True
        for cw in cells:
            while True:
                if y + lh > H: ok = False; break
                x0 = w0 + 1 if y < h0 and x < w0 + 1 else x
                if x0 + cw + 1 <= W: pos.append((x0, y)); x = x0 + cw + 1; break
                x = 0; y += lh + 1
            if not ok: break
        if ok: return W, H, pos
    raise ValueError('glyphs do not fit')

def build_font(D, P, fi, fontfile, cmap, log):
    """returns {export index: new serialized bytes} (font + its enlarged page), relative bulk offsets to fix."""
    N = P['names']; e = P['ex'][fi]; fb = D[e['off']:e['off'] + e['size']]; f = ufont.font(fb, N)
    assert len(f['chars']) == 256 and f['tail'] == b'\0\0\0\0', (len(f['chars']), f['tail'])
    pages = {}; texs = {}
    for k, ti in enumerate(f['tex']):
        t, tb, lin, a = _alpha(D, P, ti); pages[k] = a; texs[k] = (ti, t, tb, lin)
    base, caph, lh = _metrics(f, pages)
    chars = [c for c, _ in sorted(cmap.items(), key=lambda kv: kv[1])]
    size, glyphs = _render(fontfile, chars, base, caph, lh)
    k = len(f['tex']) - 1; ti, t, tb, lin = texs[k]
    W, H, pos = _pack([g.shape[1] for _, g in glyphs], t['sx'], t['sy'], lh)
    img = np.zeros((H, W), np.uint8)
    newc = list(f['chars']) + [f['chars'][127]] * (max(ord(v) for v in cmap.values()) + 1 - 256)
    for (c, g), (x, y) in zip(glyphs, pos):
        img[y:y + lh, x:x + g.shape[1]] = g
        newc[ord(cmap[c])] = (x, y, g.shape[1], lh, k, 0)
    # page: new blocks everywhere, original blocks kept bit for bit in the original corner
    blocks = bytearray(_dxt5_alpha_blocks(img)); wb0, hb0, wb = t['sx'] // 4, t['sy'] // 4, W // 4
    for by in range(hb0):
        blocks[(by * wb) * 16:(by * wb + wb0) * 16] = lin[by * wb0 * 16:(by + 1) * wb0 * 16]
    tiled = bytes(X.tile(X.swap16(blocks), W // 4, H // 4))
    # texture export (diffed with long matches only: the original page sits in whole 16 KB macro tiles): props (SizeX, SizeY, MipTailBaseIdx), SourceArt header, 1 mip
    nb = bytearray(tb[:t['end']])
    for name, v in (('SizeX', W), ('SizeY', H), ('MipTailBaseIdx', int(math.log2(min(W, H))) - 4)):
        assert struct.unpack('>i', tb[t['props']['MipTailBaseIdx'][1]:t['props']['MipTailBaseIdx'][1] + 4])[0] == int(math.log2(min(t['sx'], t['sy']))) - 4
        nb[t['props'][name][1]:t['props'][name][1] + 4] = struct.pack('>i', v)
    m = t['mips'][0]
    src_art = len(nb); nb += tb[t['end']:t['end'] + 16]            # SourceArt: flags, count, size, offset (empty)
    nb += struct.pack('>i', 1); mip_hdr = len(nb)
    nb += struct.pack('>iiii', 0, len(tiled), len(tiled), 0) + tiled + struct.pack('>ii', W, H) + t['rest']
    # font export: Characters array (count and property size), the rest unchanged
    _, cp, csz = f['props']['Characters']
    arr = struct.pack('>i', len(newc)) + b''.join(struct.pack('>iiiiBi', *c) for c in newc)
    nf = bytearray(fb[:cp - 8]) + struct.pack('>i', len(arr)) + fb[cp - 4:cp] + arr + fb[cp + csz:]
    log('  %s: line %d, baseline %d, cap %d -> Noto %dpx; page %d (%s) %dx%d -> %dx%d; %d chars' % (
        e['name'], lh, base, caph, size, k, P['ex'][ti]['name'], t['sx'], t['sy'], W, H, len(newc)))
    return {fi: (bytes(nf), [], 0), ti: (bytes(nb), [src_art + 12, mip_hdr + 12], 256)}, (img, pos, glyphs)

def patch_package(D, fonts, cmap, rec, log):
    """D: unpacked package; fonts: [(export index, font file)]; rec: Recipe over D. Returns preview data."""
    P = pkg.load(D); new = {}; prev = {}
    for fi, ff in fonts:
        n, pv = build_font(D, P, fi, ff, cmap, log); new.update(n); prev[fi] = pv
    # layout of the appended exports, then bulk offsets (absolute file positions of the data that follows each header)
    pos = len(D); place = {}
    for i in sorted(new):
        place[i] = pos; pos += len(new[i][0])
    fp = P['flagpos']; nflags = P['flags'] & ~0x02000000
    edits = [(fp, struct.pack('>I', nflags & 0xFFFFFFFF))] + [(P['ex'][i]['szpos'], struct.pack('>ii', len(new[i][0]), place[i])) for i in new]
    last = 0
    for at, b in sorted(edits):
        rec.copy(last, at - last); rec.lit(b); last = at + len(b)
    rec.copy(last, len(D) - last)
    for i in sorted(new):
        b = bytearray(new[i][0])
        for rel in new[i][1]: b[rel:rel + 4] = struct.pack('>i', place[i] + rel + 4)
        e = P['ex'][i]; rec.diff(bytes(b), e['off'], e['size'], K=64 if new[i][2] else 12, minL=new[i][2])
    return prev
