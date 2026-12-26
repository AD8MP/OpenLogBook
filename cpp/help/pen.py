# a small pen for the pictures of the radio help: flat drawings, made at twice the size they are shown at
from PIL import Image, ImageDraw, ImageFont
import functools
SS=4                       # drawn at 4x, kept at 2x
INK=(38,50,64); GREY=(120,132,146); PALE=(236,240,245); BODY=(222,228,236); DARK=(52,62,76); BLUE=(26,92,160)
RED=(192,48,40); GREEN=(30,130,76); ORANGE=(206,112,16); WHITE=(255,255,255); SCREEN=(16,24,36); CYAN=(120,205,245); YELLOW=(250,214,90); PURPLE=(116,72,160)
@functools.lru_cache(None)
def font(size,bold): return ImageFont.truetype('C:/Windows/Fonts/'+('segoeuib.ttf' if bold else 'segoeui.ttf'),int(size*SS))
class Pic:
    def __init__(s,w,h):
        s.w,s.h=w,h; s.im=Image.new('RGB',(w*SS,h*SS),WHITE); s.d=ImageDraw.Draw(s.im); s.later=[]; s.leads=[]; s.words=[]; s.lead=BLUE
    def _r(s,*v): return [round(x*SS) for x in v]
    def box(s,x,y,w,h,r=6,fill=WHITE,line=INK,lw=1.4): s.d.rounded_rectangle(s._r(x,y,x+w,y+h),r*SS,fill,line,round(lw*SS) if line else 0)
    def circ(s,x,y,r,fill=WHITE,line=INK,lw=1.4): s.d.ellipse(s._r(x-r,y-r,x+r,y+r),fill,line,round(lw*SS) if line else 0)
    def line(s,pts,color=INK,lw=1.4): s.d.line([tuple(s._r(*p)) for p in pts],color,round(lw*SS),joint='curve')
    def poly(s,pts,fill,line=None,lw=1.4):
        s.d.polygon([tuple(s._r(*p)) for p in pts],fill)
        if line: s.line(list(pts)+[pts[0]],line,lw)
    def text(s,x,y,t,size=11,color=INK,bold=False,at='mm'):
        s.words.append((x,y,t,size,color,bold,at)); s._text(x,y,t,size,color,bold,at)
    def _text(s,x,y,t,size,color,bold,at):
        for i,l in enumerate(t.split('\n')):
            n=t.count('\n'); dy=(i-n/2)*size*1.28 if at[1]=='m' else i*size*1.28
            s.d.text((x*SS,(y+dy)*SS),l,color,font(size,bold),anchor=at)
    def width(s,t,size=11,bold=False): return max(font(size,bold).getlength(l) for l in t.split('\n'))/SS
    def arrow(s,x1,y1,x2,y2,color=INK,lw=2,head=7):
        import math
        a=math.atan2(y2-y1,x2-x1); s.line([(x1,y1),(x2-head*.7*math.cos(a),y2-head*.7*math.sin(a))],color,lw)
        s.poly([(x2,y2),(x2-head*math.cos(a-.45),y2-head*math.sin(a-.45)),(x2-head*math.cos(a+.45),y2-head*math.sin(a+.45))],color)
    def key(s,x,y,w,h,t='',size=8,fill=WHITE,color=INK,r=4): s.box(x,y,w,h,r,fill,INK,1.1); s.text(x+w/2,y+h/2-.4,t,size,color,True)
    def knob(s,x,y,r,inner=0,face=DARK):
        s.circ(x,y,r,(188,197,208),INK,1.3)
        if inner: s.circ(x,y,inner,face,INK,1)
    def jack(s,x,y,r=9,hole=None): s.circ(x,y,r,(205,212,220),INK,1.3); s.circ(x,y,hole or r*.42,INK,None)
    def coax(s,x,y,r=16): s.circ(x,y,r,(205,212,220),INK,1.5); s.circ(x,y,r*.68,WHITE,INK,1); s.circ(x,y,r*.2,INK,None)
    def num(s,n,x,y,*to):    # a numbered balloon, with lines to what it names; balloons are drawn last
        for p in to: s.leads.append((x,y,p))
        s.later.append((n,x,y))
    def save(s,path):
        for x,y,q in s.leads: s.line([(x,y),q],s.lead,1.1); s.circ(q[0],q[1],2.1,s.lead,None)
        if s.leads:
            for w in s.words: s._text(*w)       # the words stay readable where a line crosses them
        for n,x,y in s.later: s.circ(x,y,9.5,BLUE,WHITE,1); s._text(x,y-.5,str(n),10,WHITE,True,'mm')
        s.im.resize((s.w*2,s.h*2),Image.LANCZOS).quantize(128,dither=Image.Dither.NONE).save(path,optimize=True)
def wire(p,pts,color,label=None,at=None,lw=3.2):
    p.line(pts,color,lw)
    if label: p.text(at[0],at[1],label,9.5,color,True,'mm')
def table(path,heads,rows,widths,size=11,mono=(),shade=None):
    w=sum(widths)+20; pad=6
    def fit(t,cw,bold):
        out=[]
        for para in t.split('\n'):
            l=''
            for word in para.split(' '):
                if l and probe.width(l+' '+word,size,bold)>cw-2*pad: out.append(l); l=word
                else: l=(l+' '+word).strip()
            out.append(l)
        return '\n'.join(out)
    probe=Pic(4,4); cells=[]; hs=[]
    for i,r in enumerate([heads]+rows):
        c=[fit(t,widths[j],i==0 or j in mono) for j,t in enumerate(r)]; cells.append(c); hs.append(max(t.count('\n')+1 for t in c)*size*1.28+10)
    p=Pic(int(w),int(sum(hs)+20)); y=10
    for i,(c,h) in enumerate(zip(cells,hs)):
        x=10; p.d.rectangle(p._r(10,y,w-10,y+h),BLUE if i==0 else PALE if i%2==0 else WHITE)
        for j,t in enumerate(c):
            p.text(x+pad,y+5,t,size,WHITE if i==0 else BLUE if j in mono else INK,i==0 or j in mono,'la'); x+=widths[j]
        y+=h
    p.d.rectangle(p._r(10,10,w-10,y),None,GREY,SS)
    x=10
    for cw in widths[:-1]: x+=cw; p.line([(x,10),(x,y)],(200,207,216),1)
    p.save(path)
def links(path,radio,items,h,note=None,cx=400,bw=210):
    """what connects to what: items = (side, y, name, detail, socket, colour)"""
    p=Pic(800,h); top=20; p.box(cx-bw/2,top,bw,h-40,12,BODY,INK,2); p.text(cx,top+24,radio,15,INK,True)
    if note: p.text(cx,h-20-22-(note.count('\n'))*7,note,9.5,GREY)
    for side,y,name,detail,sock,col in items:
        L=side=='L'; x=20 if L else 560; bx=cx-bw/2 if L else cx+bw/2
        p.line([(x+220 if L else x,y),(bx,y)],col,3.4)
        p.box(x,y-25,220,50,8,WHITE,col,2); p.text(x+110,y-9 if detail else y,name,12,INK,True)
        if detail: p.text(x+110,y+9,detail,9.5,GREY)
        w=p.width(sock,9.5,True)+14; p.box(bx+8 if L else bx-8-w,y-10,w,20,5,WHITE,INK,1.1); p.text(bx+8+w/2 if L else bx-8-w/2,y-.5,sock,9.5,INK,True)
        p.circ(bx,y,4.5,col,INK,1)
    p.save(path)
def plug(p,x,y,tip,ring,sleeve,title,ringed=True):   # a jack plug on its side, tip to the left
    p.text(x+110,y-52,title,12,INK,True)
    m=(205,212,220)
    p.poly([(x,y),(x+8,y-9),(x+20,y-9),(x+26,y-5),(x+26,y+5),(x+20,y+9),(x+8,y+9)],m,INK,1.2)
    p.box(x+26,y-9,4,18,0,INK,None)
    if ringed: p.box(x+30,y-9,22,18,0,m,INK,1.2); p.box(x+52,y-9,4,18,0,INK,None)
    p.box(x+(56 if ringed else 30),y-9,44 if ringed else 70,18,0,m,INK,1.2); p.box(x+100,y-15,86,30,5,DARK,INK,1.2)
    p.line([(x+186,y),(x+215,y)],DARK,6)
    for px,t,c,dx in [(x+13,tip,RED,-6)]+([(x+41,ring,GREEN,0)] if ringed else [])+[(x+78,sleeve,BLUE,10)]:
        i={RED:0,GREEN:1,BLUE:2}[c]; ty=y+38+(2-i)*17 if ringed else y+38+(2-i)*8.5
        p.line([(px,y+9),(px,ty),(px+14,ty)],c,1.6); p.text(px+18,ty-.5,t,10.5,c,True,'lm')
def sockets(p,x,y,r,pins,names,title,mark='b'):   # a round socket with numbered pins, and a list beside it
    p.text(x,y-r-16,title,12,INK,True); p.circ(x,y,r,(205,212,220),INK,2); p.circ(x,y,r-6,WHITE,INK,1)
    p.box(x-8,y+r-11,16,10,2,(205,212,220),INK,1)
    for n,(dx,dy) in pins.items(): p.circ(x+dx,y+dy,9.5,PALE,INK,1); p.text(x+dx,y+dy-.5,str(n),9,INK,True)
    y0=y-r+2; step=min(17,(2*r+20)/((len(names)+1)//2 if len(names)>8 else len(names))); half=(len(names)+1)//2 if len(names)>8 else len(names)
    for i,(n,t) in enumerate(names):
        cx=x+r+28+(i//half)*270; cy=y0+(i%half)*step; p.text(cx+10,cy,str(n),10,BLUE,True,'rm'); p.text(cx+18,cy,t,10,INK,False,'lm')
def split(path,rx,tx,rk,tk):
    p=Pic(800,190); p.line([(40,120),(760,120)],INK,2)
    for i in range(37): p.line([(40+i*20,120),(40+i*20,130 if i%5 else 136)],INK,1.2)
    p.text(760,150,'frequency',10,GREY,at='rm')
    for x,c,t,f,k in [(260,GREEN,'You listen here',rx,rk),(540,RED,'You transmit here',tx,tk)]:
        p.poly([(x-64,120),(x-54,78),(x+54,78),(x+64,120)],tuple((v+510)//3 for v in c),c,2); p.text(x,99,f,11.5,c,True); p.text(x,58,t,12,c,True); p.text(x,154,k,10.5,INK)
    p.arrow(334,98,466,98,GREY,2); p.text(400,68,'the split,\nfor example 5 kHz up',10,GREY)
    p.save(path)
def filters(path,cols):   # cols: (title, [(x0,x1,colour)], note). pass bands over a wanted signal and a disturbance
    n=len(cols); w=780/n; p=Pic(800,210)
    for i,(title,bands,note,noise) in enumerate(cols):
        x0=10+i*w; mid=x0+w/2; p.box(x0+4,8,w-8,194,8,PALE if i%2 else WHITE,(200,207,216),1); p.text(mid,26,title,11.5,INK,True)
        base=140; lo=max(b[0] for b in bands); hi=min(b[1] for b in bands)
        p.poly([(mid+lo-7,base),(mid+lo,68),(mid+hi,68),(mid+hi+7,base)],(214,232,250))
        for a,b,c in bands: p.line([(mid+a-7,base),(mid+a,68),(mid+b,68),(mid+b+7,base)],c,2)
        p.line([(x0+16,base),(x0+w-16,base)],INK,1.6)
        p.line([(mid,base),(mid,84)],GREEN,5); p.text(mid,base+11,'wanted',9.5,GREEN,True)
        for q in noise: p.line([(mid+q,base),(mid+q,76)],RED,5); p.text(mid+q,base+11,'noise',9.5,RED,True)
        p.text(mid,178,note,10,INK)
    p.save(path)
