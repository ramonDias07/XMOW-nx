# XMOW zh: COPY/LIT recipe builder used by build_dat.py.
import struct

class Recipe:
    def __init__(s, src): s.src = src; s.ops = []; s.out = bytearray()
    def copy(s, off, n):
        if n <= 0: return
        assert 0 <= off and off + n <= len(s.src)
        if s.ops and s.ops[-1][0] == 0 and s.ops[-1][1] + s.ops[-1][2] == off:
            s.ops[-1] = (0, s.ops[-1][1], s.ops[-1][2] + n)
        else: s.ops.append((0, off, n))
        s.out += s.src[off:off + n]
    def lit(s, b):
        if not b: return
        if s.ops and s.ops[-1][0] == 1: s.ops[-1] = (1, s.ops[-1][1] + b)
        else: s.ops.append((1, bytes(b)))
        s.out += b
    def diff(s, new, base, length, K=12, minL=0):
        """emit new bytes, copying from src[base:base+length] wherever possible"""
        S = s.src[base:base + length]; idx = {}
        for i in range(len(S) - K + 1): idx.setdefault(S[i:i + K], i)
        j = 0; pend = bytearray(); prev = -1
        while j < len(new):
            m = -1
            if prev >= 0 and prev < len(S) and S[prev] == new[j]: m = prev
            elif j + K <= len(new): m = idx.get(new[j:j + K], -1)
            if m < 0: pend.append(new[j]); j += 1; prev = -1; continue
            L = 0
            while j + L < len(new) and m + L < len(S) and S[m + L] == new[j + L]: L += 1
            if L < max(K, minL) and m != prev: pend.append(new[j]); j += 1; prev = -1; continue
            s.lit(pend); pend = bytearray(); s.copy(base + m, L); j += L; prev = m + L
        s.lit(pend)
    def blob(s):
        b = bytearray(struct.pack('<I', len(s.ops)))
        for o in s.ops:
            if o[0] == 0: b += struct.pack('<BII', 0, o[1], o[2])
            else: b += struct.pack('<BI', 1, len(o[1])) + o[1]
        return bytes(b)
