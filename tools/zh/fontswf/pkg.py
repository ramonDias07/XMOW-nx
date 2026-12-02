# Prototype of the on-device patch: uncompressed UE3 package + replaced fontlib export (appended)
import struct
class R:
    def __init__(s,b,p=0): s.b=b; s.p=p
    def i(s): v=struct.unpack('>i',s.b[s.p:s.p+4])[0]; s.p+=4; return v
    def str(s):
        n=s.i()
        if n<0: v=s.b[s.p:s.p-2*n].decode('utf-16-be'); s.p+=-2*n
        else: v=s.b[s.p:s.p+n].decode('latin-1'); s.p+=n
        return v.rstrip('\0')
def load(b):
    r=R(b,8); hdr=r.i(); folder=r.str(); flp=r.p; flags=r.i()
    nc,no,ec,eo=r.i(),r.i(),r.i(),r.i()
    r.p=no; names=[]
    for _ in range(nc): names.append(r.str()); r.p+=8
    r.p=eo; ex=[]
    for _ in range(ec):
        st=r.p; c,su,o,n,nn,a=[r.i() for _ in range(6)]; r.p+=8; sz_pos=r.p; sz=r.i(); off=r.i(); r.i(); k=r.i(); r.p+=4*k+16+4
        ex.append(dict(name=names[n],outer=o,size=sz,off=off,szpos=sz_pos))
    return dict(names=names,ex=ex,flagpos=flp,flags=flags)
def path(P,i):
    e=P['ex'][i]; s=e['name']
    while e['outer']>0: e=P['ex'][e['outer']-1]; s=e['name']+'.'+s
    return s
def find_fontlib(P):
    for i,e in enumerate(P['ex']):
        if e['name'].lower()=='gfxfontlib' and path(P,i).lower()=='ui_menus.fontlib.gfxfontlib': return i
def patch(b,newswf):
    P=load(b); i=find_fontlib(P); e=P['ex'][i]
    ser=b[e['off']:e['off']+e['size']]
    net,tn,tn2,ty,ty2,tsz,tidx,cnt=struct.unpack('>iiiiiiii',ser[:32])
    assert P['names'][tn]=='RawData' and P['names'][ty]=='ArrayProperty' and tsz==cnt+4, (P['names'][tn],P['names'][ty])
    rest=ser[32+cnt:]
    new=ser[:20]+struct.pack('>iii',len(newswf)+4,tidx,len(newswf))+newswf+rest
    out=bytearray(b); off=len(out); out+=new
    struct.pack_into('>ii',out,e['szpos'],len(new),off)
    return bytes(out),dict(index=i,old=(e['off'],e['size']),new=(off,len(new)),rest=len(rest))
