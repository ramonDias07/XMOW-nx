# zh: Xbox 360 texture tiling (XGAddress2DTiled*) + DXT5 decode/encode helpers for UE3 font pages.
import struct, zlib

def _logbpp(tp): return (tp >> 2) + ((tp >> 1) >> (tp >> 2))

def tiled_xy(off, width, tp):
    aw = (width + 31) & ~31; lb = _logbpp(tp)
    ob = off << lb
    ot = ((ob & ~4095) >> 3) + ((ob & 1792) >> 2) + (ob & 63)
    om = ot >> (7 + lb)
    mx = (om % (aw >> 5)) << 2
    tile = (((ot >> (5 + lb)) & 2) + (ob >> 6)) & 3
    x = ((mx + tile) << 3) + (((((ot >> 1) & ~15) + (ot & 15)) & ((tp << 3) - 1)) >> lb)
    my = (om // (aw >> 5)) << 2
    tile = ((ot >> (6 + lb)) & 1) + ((ob & 2048) >> 10)
    y = ((my + tile) << 3) + ((((ot & (((tp << 6) - 1) & ~31)) + ((ot & 15) << 1)) >> (3 + lb)) & ~1) + ((ot & 16) >> 4)
    return x, y

def untile(data, wb, hb, bs=16):
    """tiled 360 block data -> linear blocks (still 16-bit big endian words)."""
    out = bytearray(wb * hb * bs); awb = (wb + 31) & ~31; ahb = (hb + 31) & ~31
    for i in range(awb * ahb):
        x, y = tiled_xy(i, wb, bs)
        if x < wb and y < hb and (i + 1) * bs <= len(data):
            d = (y * wb + x) * bs; out[d:d + bs] = data[i * bs:(i + 1) * bs]
    return out

def tile(lin, wb, hb, bs=16):
    awb = (wb + 31) & ~31; ahb = (hb + 31) & ~31
    out = bytearray(awb * ahb * bs)
    for i in range(awb * ahb):
        x, y = tiled_xy(i, wb, bs)
        if x < wb and y < hb:
            s = (y * wb + x) * bs; out[i * bs:(i + 1) * bs] = lin[s:s + bs]
    return out

def swap16(b):
    b = bytearray(b); b[0::2], b[1::2] = b[1::2], b[0::2]; return b

def dxt5_alpha_decode(lin_le, wb, hb):
    """little-endian DXT5 blocks -> alpha plane (w*h bytes)."""
    w, h = wb * 4, hb * 4; img = bytearray(w * h)
    for by in range(hb):
        for bx in range(wb):
            o = (by * wb + bx) * 16; a0, a1 = lin_le[o], lin_le[o + 1]
            bits = int.from_bytes(lin_le[o + 2:o + 8], 'little')
            if a0 > a1: pal = [a0, a1] + [((6 - k) * a0 + (k + 1) * a1) // 7 for k in range(6)]
            else: pal = [a0, a1] + [((4 - k) * a0 + (k + 1) * a1) // 5 for k in range(4)] + [0, 255]
            for p in range(16):
                img[(by * 4 + p // 4) * w + bx * 4 + p % 4] = pal[(bits >> (3 * p)) & 7]
    return img

def dxt5_color_decode_lum(lin_le, wb, hb):
    w, h = wb * 4, hb * 4; img = bytearray(w * h)
    for by in range(hb):
        for bx in range(wb):
            o = (by * wb + bx) * 16 + 8
            c0, c1 = struct.unpack_from('<HH', lin_le, o); bits = struct.unpack_from('<I', lin_le, o + 4)[0]
            def lum(c): return (((c >> 11) & 31) * 255 // 31 + ((c >> 5) & 63) * 255 // 63 + (c & 31) * 255 // 31) // 3
            l0, l1 = lum(c0), lum(c1); pal = [l0, l1, (2 * l0 + l1) // 3, (l0 + 2 * l1) // 3]
            for p in range(16):
                img[(by * 4 + p // 4) * w + bx * 4 + p % 4] = pal[(bits >> (2 * p)) & 3]
    return img

def png_gray(path, w, h, img):
    raw = b''.join(b'\0' + bytes(img[y * w:(y + 1) * w]) for y in range(h))
    def ch(t, d): return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xFFFFFFFF)
    open(path, 'wb').write(b'\x89PNG\r\n\x1a\n' + ch(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 0, 0, 0, 0)) + ch(b'IDAT', zlib.compress(raw, 9)) + ch(b'IEND', b''))
