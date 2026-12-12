"""Tap-detector settings against labelled taps (tap_study.py --worn): emulates the LIS3DH click engine,
searches its registers, then checks them on the bursts between the steps, which the search never saw. Run from firmware/pendant:
  python host/tap_tune.py wear/<date>_taps_bursts.csv wear/<date>_taps.bin"""
import sys,itertools
import numpy as np
sys.path.insert(0,'host')
from tap_report import load,jolt,peaks,width_ms,hp_axes
B=load([sys.argv[1]])
for b in B:
    b['j']=jolt(b['s']); b['hp']=np.abs(hp_axes(b['s'])).max(axis=1); b['p']=[(i,v,width_ms(b['j'],i)) for i,v in peaks(b['j'])]
def pair(b,th=0.5):
    q=[p for p in b['p'] if p[1]>th and p[2]<=15]
    return next(((x,y) for k,x in enumerate(q) for y in q[k+1:] if 110<=(y[0]-x[0])*2.5<=480 and min(x[1],y[1])>0.3*max(x[1],y[1])),None)
pos=[b for b in B if 'double' in b['label'] and pair(b)]
neg=[b for b in B if 'double' not in b['label']]
cut=sum('double' in b['label'] for b in B)-len(pos)
from collections import Counter
print('both taps in view:',Counter(b['label'] for b in pos),' cut/other:',cut)
g=[(y[0]-x[0])*2.5 for x,y in map(pair,pos)]; w=[min(x[1],y[1]) for x,y in map(pair,pos)]
print('gap ms: min %.0f  10%% %.0f  median %.0f  90%% %.0f  max %.0f'%(min(g),*np.percentile(g,[10,50,90]),max(g))); print('weaker tap g:',np.round(sorted(w),2))
def eng(hp,ths,lim,lat,win):
    """the engine: a click = over ths then back under within lim; ignore everything for lat after it; a second click must START within win"""
    o=hp>ths; n=len(o); i=0
    while i<n:
        if not o[i]: i+=1; continue
        k=i
        while k<n and o[k]: k+=1
        if k-i>lim or k>=n: i=k; continue
        a=k+lat; e=min(n,a+win); m=a
        while m<e and not (o[m] and not o[m-1]): m+=1
        if m<e:
            q=m
            while q<n and o[q]: q+=1
            if q-m<=lim: return True
        i=m if m<e else e
    return False
R=[]
for mg,lim,lat,win in itertools.product(range(300,1600,100),(4,6,8,10,12,16,20,28),(20,30,40,50),(100,130,160,200)):
    h=sum(eng(b['hp'],mg/1000,lim,lat,win) for b in pos); f=[b['label'] for b in neg if eng(b['hp'],mg/1000,lim,lat,win)]
    R.append((h-2*len(f),h,len(f),mg,lim,lat,win,Counter(f)))
def show(t,rs):
    print(t)
    for r in rs: print(f"  caught {r[1]}/{len(pos)}  false {r[2]}/{len(neg)} {dict(r[7])}  {r[3]} mg, limit {r[4]*2.5:.0f} ms, latency {r[5]*2.5:.0f}, window {r[6]*2.5:.0f}")
show('now:',[r for r in R if r[3:7]==(500,28,40,160)])
show('best:',sorted(R,key=lambda r:(-r[0],r[3]))[:12])
for mg in (400,600,800,1000,1200): show(f'best at {mg} mg:',sorted([r for r in R if r[3]==mg],key=lambda r:-r[0])[:2])
print('\n=== holdout: bursts between the steps, not used in the search')
import glob
from wear_pull import decode
_,_,A=decode(open(sys.argv[2],'rb').read())
H=[]
for b in A:
    s=np.array(b['s']); H.append({'t':b['t_s'],'s':s,'j':jolt(s),'hp':np.abs(hp_axes(s)).max(axis=1)})
    H[-1]['p']=[(i,v,width_ms(H[-1]['j'],i)) for i,v in peaks(H[-1]['j'])]
hp=[b for b in H if any(a<=b['t']<=z for a,z in ((446,488),(535,556),(577.7,603))) and pair(b)]
hn=[b for b in H if any(a<=b['t']<=z for a,z in ((699.5,793),))]
from collections import defaultdict
def rep(*c):
    k=defaultdict(lambda:[0,0])
    for b in pos: k[b['label']][1]+=1; k[b['label']][0]+=eng(b['hp'],c[0]/1000,*c[1:])
    f=Counter(b['label'] for b in neg if eng(b['hp'],c[0]/1000,*c[1:]))
    print(f"{c[0]} mg lim {c[1]*2.5:.0f} lat {c[2]*2.5:.0f} win {c[3]*2.5:.0f}:",' '.join(f"{l.replace('-double','')} {a}/{n}" for l,(a,n) in k.items()),'| false',sum(f.values()),f"of {len(neg)} | HOLDOUT caught {sum(eng(b['hp'],c[0]/1000,*c[1:]) for b in hp)}/{len(hp)} false {sum(eng(b['hp'],c[0]/1000,*c[1:]) for b in hn)}/{len(hn)}")
rep(500,28,40,160)
for mg in (800,900,1000,1100,1200,1300,1500): 
    for lim in (4,6,8,10): rep(mg,lim,50,160)
