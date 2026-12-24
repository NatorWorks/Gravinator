# Compares the motor steps and laser PWM recorded from the real GRBL with the programmed drawing
import re,math
S=80.0
ev=[l.split() for l in open('/tmp/sim_before.log')]; n0=len(ev)
import sys
allv=[l.split() for l in open('/tmp/sim.log' if len(sys.argv)<2 or sys.argv[1]=='-v' else sys.argv[1])]
# the log restarts on power-up only, so the first job starts where the copy ended
e=allv[n0-1:]
zx=5*S  # origin was set after a 5 mm jog
pts=[(0.,0.)]; segs=[]; x=y=0.; s=0
for l in open('/tmp/job.nc'):
    m=re.search(r'X(-?[\d.]+)',l); n=re.search(r'Y(-?[\d.]+)',l); g=re.search(r'S([\d.]+)',l)
    if g: s=float(g[1])
    if m or n:
        X=float(m[1]) if m else x; Y=float(n[1]) if n else y; segs.append((x,y,X,Y,s)); x,y=X,Y
def dist(px,py,q):
    a,b,c,d,_=q; dx,dy=c-a,d-b; L=dx*dx+dy*dy; t=0 if L==0 else max(0,min(1,((px-a)*dx+(py-b)*dy)/L)); return math.hypot(px-a-t*dx,py-b-t*dy)
i=0; worst=0; edges=[]; last=0; t0=None; t1=None; on=0
for k,c,sx,sy,pw in e:
    px,py=(int(sx)-zx)/S,int(sy)/S; pw=int(pw)
    if k=='s':
        c3=[dist(px,py,q) for q in segs[i:i+4]]; d=min(c3)
        if c3[0]>0.02: i+=c3.index(d)
        if d>worst+0.5 and '-v' in sys.argv: print(px,py,i,segs[i:i+3])
        worst=max(worst,d)
        if t0 is None: t0=int(c)
        t1=int(c)
        if i==len(segs)-1 and abs(px-segs[i][2])<1e-6 and abs(py-segs[i][3])<1e-6: break
    if (pw>0)!=(last>0) and py>19.5: edges.append((px,py,pw>0))
    last=pw
print('Segmente gefahren: %d von %d, Dauer laut Chip-Takt %.2f s'%(i+1,len(segs),(t1-t0)/16e6))
print('Groesste Abweichung der Motorposition vom Sollweg: %.4f mm (1 Schritt = %.4f mm)'%(worst,1/S))
err=[abs((x-10)-round(x-10)) for x,y,o in edges]
print('Schaltkanten im Raster: %d, groesster Fehler %.4f mm, Mittel %.4f mm'%(len(err),max(err),sum(err)/len(err)))
