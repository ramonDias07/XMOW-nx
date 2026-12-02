# zh: UE3 (v568, 360) UFont / Texture2D export parsing. Offsets are inside the export's serialized bytes.
import struct
u = lambda b, p: struct.unpack('>i', b[p:p + 4])[0]

def props(b, names, p=4):
    """tagged properties -> dict name -> (type, value_pos, size); returns (dict, pos after None)."""
    d = {}
    while True:
        n = names[u(b, p)]
        if n == 'None': return d, p + 8
        ty = names[u(b, p + 8)]; sz = u(b, p + 16); p += 24
        if ty == 'StructProperty': p += 8
        if ty == 'BoolProperty': d[n] = (ty, p, 4); p += 4; continue
        d[n] = (ty, p, sz); p += sz

def font(b, names):
    d, end = props(b, names)
    _, cp, csz = d['Characters']; n = u(b, cp)
    chars = [struct.unpack('>iiiiBi', b[cp + 4 + 21 * i:cp + 25 + 21 * i]) for i in range(n)]
    _, tp, _ = d['Textures']; tex = [u(b, tp + 4 + 4 * i) - 1 for i in range(u(b, tp))]
    return dict(props=d, chars=chars, tex=tex, end=end, tail=b[end:])

def texture(b, names):
    d, end = props(b, names)
    sx = u(b, d['SizeX'][1]); sy = u(b, d['SizeY'][1]); fmt = names[u(b, d['Format'][1])]
    p = end + 16  # SourceArt bulk header (empty)
    nm = u(b, p); p += 4; mips = []
    for _ in range(nm):
        fl, cnt, sz, off = struct.unpack('>iiii', b[p:p + 16]); hp = p; p += 16
        mips.append(dict(hdr=hp, data=p, size=sz, off=off)); p += sz
        mips[-1]['wh'] = struct.unpack('>ii', b[p:p + 8]); p += 8
    return dict(props=d, sx=sx, sy=sy, fmt=fmt, end=end, mips=mips, rest=b[p:])
