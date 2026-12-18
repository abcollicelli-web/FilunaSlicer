# Desenha a vista do trabalho a partir do G-code: até a linha N em laranja (já queimado), o resto em cinza (falta).
import re,sys
gc,limite,saida=sys.argv[1],int(sys.argv[2]),sys.argv[3]
x=y=0.0; s=0.0; laser=False; feito=[]; falta=[]; n=0
for raw in open(gc):
    l=raw.split(';')[0].strip().upper()
    if not l: continue
    n+=1
    w=dict((m[0],float(m[1:])) for m in re.findall(r'[A-Z]-?[\d.]+',l))
    if 'M' in w:
        if w['M'] in (3,4): laser=True
        if w['M'] in (5,2): laser=False
    if 'S' in w: s=w['S']
    if 'G' in w and w['G'] in (0,1) and ('X' in w or 'Y' in w):
        nx=w.get('X',x); ny=w.get('Y',y)
        if w['G']==1 and laser and s>0:
            (feito if n<=limite else falta).append((x,y,nx,ny))
        x,y=nx,ny
todos=feito+falta
x0=min(min(a[0],a[2]) for a in todos); x1=max(max(a[0],a[2]) for a in todos)
y0=min(min(a[1],a[3]) for a in todos); y1=max(max(a[1],a[3]) for a in todos)
W,H,m=760,420,30; esc=min((W-2*m)/(x1-x0),(H-2*m)/(y1-y0))
ox=(W-(x1-x0)*esc)/2; oy=(H-(y1-y0)*esc)/2
P=lambda a,b:(ox+(a-x0)*esc, H-(oy+(b-y0)*esc))
def path(segs):
    d=[];ult=None
    for a,b,c,e in segs:
        p=P(a,b);q=P(c,e)
        if ult!=(a,b): d.append('M%.1f %.1f'%p)
        d.append('L%.1f %.1f'%q); ult=(c,e)
    return ' '.join(d)
open(saida,'w').write(f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {W} {H}" width="{W}" height="{H}">'
 f'<path d="{path(falta)}" stroke="#5b6166" stroke-width="1" fill="none"/>'
 f'<path d="{path(feito)}" stroke="#FF6B1A" stroke-width="1.1" fill="none"/></svg>')
print(len(feito),len(falta),x0,x1,y0,y1)
