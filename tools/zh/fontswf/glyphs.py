# Build SWF DefineFont3 glyph records (SHAPE bytes, advance, bounds) from an OTF
import struct
from fontTools.ttLib import TTFont
from fontTools.pens.basePen import BasePen
from fontTools.pens.cu2quPen import Cu2QuPen

class BW:
    def __init__(s): s.b=bytearray(); s.acc=0; s.n=0
    def u(s,v,n):
        for i in range(n-1,-1,-1):
            s.acc=(s.acc<<1)|((v>>i)&1); s.n+=1
            if s.n==8: s.b.append(s.acc); s.acc=0; s.n=0
    def s_(s,v,n): s.u(v&((1<<n)-1),n)
    def flush(s):
        if s.n: s.b.append(s.acc<<(8-s.n)); s.acc=0; s.n=0
        return bytes(s.b)
def sbits(*vals):
    n=1
    for v in vals:
        while not(-(1<<(n-1))<=v<(1<<(n-1))): n+=1
    return n
def rect(x0,x1,y0,y1):
    w=BW(); n=sbits(x0,x1,y0,y1); w.u(n,5)
    for v in(x0,x1,y0,y1): w.s_(v,n)
    return w.flush()

class QPen(BasePen):
    """collects contours of quadratic segments in SWF coords (y down)"""
    def __init__(s,sc,dy): super().__init__(None); s.sc=sc; s.dy=dy; s.c=[]
    def P(s,p): return (round(p[0]*s.sc), round(-(p[1]*s.sc)+s.dy))
    def _moveTo(s,p): s.c.append([('M',s.P(p))])
    def _lineTo(s,p): s.c[-1].append(('L',s.P(p)))
    def _qCurveToOne(s,a,b): s.c[-1].append(('Q',s.P(a),s.P(b)))
    def _closePath(s):
        st=s.c[-1][0][1]; last=s.c[-1][-1][-1]
        if last!=st: s.c[-1].append(('L',st))
    _endPath=_closePath

def shape_bytes(contours):
    w=BW(); w.u(1,4); w.u(0,4)  # NumFillBits=1 NumLineBits=0
    first=True; cur=(0,0)
    for c in contours:
        x,y=c[0][1]
        n=sbits(x,y)
        w.u(0,1); w.u(0,1); w.u(0,1); w.u(0,1)  # TypeFlag, NewStyles, LineStyle, FillStyle1
        w.u(1 if first else 0,1); w.u(1,1)        # FillStyle0, MoveTo
        w.u(n,5); w.s_(x,n); w.s_(y,n)
        if first: w.u(1,1); first=False
        cur=(x,y)
        for seg in c[1:]:
            if seg[0]=='L':
                dx=seg[1][0]-cur[0]; dy=seg[1][1]-cur[1]
                if dx==0 and dy==0: continue
                n=max(2,sbits(dx,dy)); w.u(1,1); w.u(1,1); w.u(n-2,4)
                if dx and dy: w.u(1,1); w.s_(dx,n); w.s_(dy,n)
                elif dx: w.u(0,1); w.u(0,1); w.s_(dx,n)
                else: w.u(0,1); w.u(1,1); w.s_(dy,n)
                cur=seg[1]
            else:
                c1,a=seg[1],seg[2]
                cx=c1[0]-cur[0]; cy=c1[1]-cur[1]; ax=a[0]-c1[0]; ay=a[1]-c1[1]
                n=max(2,sbits(cx,cy,ax,ay)); w.u(1,1); w.u(0,1); w.u(n-2,4)
                for v in(cx,cy,ax,ay): w.s_(v,n)
                cur=a
    w.u(0,6)
    return w.flush()

def build(otf_path, chars, scale_em=0.92, dy=0):
    f=TTFont(otf_path); gs=f.getGlyphSet(); cmap=f.getBestCmap(); upm=f['head'].unitsPerEm
    sc=20480/upm*scale_em; hm=f['hmtx']; out=[]
    for ch in sorted(set(chars)):
        cp=ord(ch)
        if cp not in cmap or cp>0xFFFF: continue
        gn=cmap[cp]; pen=QPen(sc,dy); gs[gn].draw(Cu2QuPen(pen,1.0/sc*4,reverse_direction=False))
        cs=[c for c in pen.c if len(c)>1]
        xs=[p[0] for c in cs for s in c for p in s[1:]]; ys=[p[1] for c in cs for s in c for p in s[1:]]
        bb=(min(xs),max(xs),min(ys),max(ys)) if xs else (0,0,0,0)
        out.append(dict(code=cp, shape=shape_bytes(cs), adv=round(hm[gn][0]*sc), bounds=bb))
    return out
