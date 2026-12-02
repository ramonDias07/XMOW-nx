# SWF DefineFont3 parse/build helpers (XMOW zh)
import struct
def tags(swf):
    nb=swf[8]>>3; p=8+(5+4*nb+7)//8+4; out=[]
    while p<len(swf):
        h=struct.unpack('<H',swf[p:p+2])[0]; t=h>>6; L=h&63; q=p+2
        if L==63: L=struct.unpack('<I',swf[q:q+4])[0]; q+=4
        out.append((t,p,q,L)); p=q+L
        if t==0: break
    return out,8+(5+4*nb+7)//8+4
def parse_font3(b):
    fid,fl,lang,nl=struct.unpack('<HBBB',b[:5]); name=b[5:5+nl]; p=5+nl
    n=struct.unpack('<H',b[p:p+2])[0]; p+=2; wide=fl&8
    fmt='<I' if wide else '<H'; w=4 if wide else 2
    offs=[struct.unpack(fmt,b[p+i*w:p+i*w+w])[0] for i in range(n)]
    cto=struct.unpack(fmt,b[p+n*w:p+n*w+w])[0]; base=p
    shapes=[b[base+offs[i]:base+(offs[i+1] if i+1<n else cto)] for i in range(n)]
    q=base+cto; codes=list(struct.unpack('>'.replace('>','<')+'H'*n,b[q:q+2*n])); q+=2*n
    f=dict(id=fid,flags=fl,lang=lang,name=name,shapes=shapes,codes=codes)
    if fl&0x80:
        f['asc'],f['desc'],f['lead']=struct.unpack('<hhh',b[q:q+6]); q+=6
        f['adv']=list(struct.unpack('<'+'h'*n,b[q:q+2*n])); q+=2*n
        rects=[]
        for i in range(n):
            nb=b[q]>>3; tot=5+4*nb; rects.append(b[q:q+(tot+7)//8]); q+=(tot+7)//8
        f['rects']=rects
        kc=struct.unpack('<H',b[q:q+2])[0]; q+=2
        f['kern']=b[q:q+kc*(6 if fl&4 else 4)]; f['kc']=kc; q+=kc*(6 if fl&4 else 4)
    f['tail']=b[q:]
    return f

class BR:
    def __init__(s,b): s.b=b; s.p=0
    def u(s,n):
        v=0
        for _ in range(n): v=(v<<1)|((s.b[s.p>>3]>>(7-(s.p&7)))&1); s.p+=1
        return v
    def s_(s,n):
        v=s.u(n); return v-(1<<n) if n and v>>(n-1) else v
def decode_shape(b):
    r=BR(b); nf=r.u(4); nl=r.u(4); pts=[]; x=y=0
    while True:
        if r.u(1)==0:
            fl=r.u(5)
            if fl==0: return pts
            if fl&1: n=r.u(5); x=r.s_(n); y=r.s_(n); pts.append(('M',x,y))
            if fl&2: r.u(nf)
            if fl&4: r.u(nf)
            if fl&8: r.u(nl)
            if fl&16: raise ValueError('newstyles')
        elif r.u(1):
            n=r.u(4)+2
            if r.u(1): x+=r.s_(n); y+=r.s_(n)
            elif r.u(1): y+=r.s_(n)
            else: x+=r.s_(n)
            pts.append(('L',x,y))
        else:
            n=r.u(4)+2; cx=x+r.s_(n); cy=y+r.s_(n); x=cx+r.s_(n); y=cy+r.s_(n); pts.append(('Q',x,y))

def build_font3(f, extra):
    """merge original parsed font f with extra glyph dicts; returns DefineFont3 body"""
    g=[dict(code=c,shape=s,adv=a,rect=r) for c,s,a,r in zip(f['codes'],f['shapes'],f['adv'],f['rects'])]
    have={x['code'] for x in g}
    import glyphs
    for e in extra:
        if e['code'] not in have: g.append(dict(code=e['code'],shape=e['shape'],adv=e['adv'],rect=glyphs.rect(*e['bounds'])))
    g.sort(key=lambda x:x['code']); n=len(g)
    fl=f['flags']|0x08|0x04|0x80
    out=struct.pack('<HBBB',f['id'],fl,f['lang'],len(f['name']))+f['name']+struct.pack('<H',n)
    off=4*(n+1); offs=[]; sh=b''
    for x in g: offs.append(off+len(sh)); sh+=x['shape']
    out+=b''.join(struct.pack('<I',o) for o in offs)+struct.pack('<I',off+len(sh))+sh
    out+=b''.join(struct.pack('<H',x['code']) for x in g)
    out+=struct.pack('<hhh',f['asc'],f['desc'],f['lead'])+b''.join(struct.pack('<h',max(-32768,min(32767,x['adv']))) for x in g)
    out+=b''.join(x['rect'] for x in g)+struct.pack('<H',f['kc'])+f['kern']+f['tail']
    return out

def rebuild_swf(swf, newbodies):
    T,hl=tags(swf); out=bytearray(swf[:hl])
    for t,p,q,L in T:
        body=newbodies.get(p, swf[q:q+L])
        out+=struct.pack('<HI',(t<<6)|63,len(body))+body if len(body)>=63 or t in(75,) else struct.pack('<H',(t<<6)|len(body))+body
    out[4:8]=struct.pack('<I',len(out)); return bytes(out)
