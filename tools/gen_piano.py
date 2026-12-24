#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Erbubar23
"""Las ondas del PIANO (core/bm_piano.c): 7 zonas del teclado x 4 momentos de la nota, un ciclo cada una.

Salen del Steinway de Musical Instrument Samples (Electronic Music Studios, University of Iowa,
https://theremin.music.uiowa.edu/MIS.html): "may be downloaded and used for any projects, without
restrictions". Cada onda es la suma de los armónicos medidos en ese momento: no lleva la grabación.

  py -3 tools/gen_piano.py     baja lo que falte a build/piano_src y escribe core/gen/bm_piano_rom.c
"""
import os, struct, urllib.request
import numpy as np

RAIZ = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FUENTE = 'https://theremin.music.uiowa.edu/sound%20files/MIS/Piano_Other/piano/Piano.ff.%s.aiff'


def baja(n):
    f = os.path.join(RAIZ, 'build', 'piano_src', 'ff.%s.aiff' % n)
    if not os.path.exists(f):
        os.makedirs(os.path.dirname(f), exist_ok=True)
        urllib.request.urlretrieve(FUENTE % n, f)
    return f


def aiff(f):
    b=open(f,'rb').read(); assert b[:4]==b'FORM' and b[8:12] in(b'AIFF',b'AIFC'); p=12
    while p<len(b)-8:
        k,n=b[p:p+4],struct.unpack('>I',b[p+4:p+8])[0]; d=b[p+8:p+8+n]
        if k==b'COMM': ch,nf,bits=struct.unpack('>hIh',d[:8]); e,m=struct.unpack('>HQ',d[8:18]); sr=m*2.0**((e&0x7fff)-16383-63)
        if k==b'SSND': s=d[8:]
        p+=8+n+(n&1)
    if bits==16: x=np.frombuffer(s[:len(s)//2*2],'>i2').astype(float)/32768
    else:
        q=np.frombuffer(s[:len(s)//3*3],np.uint8).reshape(-1,3).astype(np.int32); v=(q[:,0]<<16)|(q[:,1]<<8)|q[:,2]; x=(v-((v>>23)<<24))/8388608
    return x[:len(x)//ch*ch].reshape(-1,ch).mean(1),sr


Z=[('C1',24,1024,250),('C2',36,1024,170),('C3',48,512,88),('C4',60,512,44),('C5',72,256,22),('C6',84,128,11),('C7',96,64,6)]
PH = np.random.default_rng(7).uniform(0, 2 * np.pi, 300)
out, off, blob = [], 0, []
for n,k,N,H in Z:
    x,sr=aiff(baja(n)); f=440*2**((k-69)/12); a=np.abs(x); on=int(np.argmax(a>a.max()*.05)); x=x[on:]
    esc=2**(-(k-60)/24); T=[.0,.18*esc,.75*esc,2.4*esc]                       # los agudos cambian antes
    def esp(t,w):
        L=int(w*sr); s=x[int(t*sr):int(t*sr)+L]; X=np.abs(np.fft.rfft(s*np.hanning(len(s)),1<<19)); return X/(len(s)/4),sr/(1<<19)
    X,df=esp(.05,.8*max(1,esc)); r=np.arange(int(f*.97/df),int(f*1.03/df)); f0=r[np.argmax(X[r])]*df
    # inarmonía: la que mejor junta los parciales
    def pico(b,h):
        c=int(f0*h*np.sqrt(1+b*h*h)/df); return np.log10(X[c-3:c+4].max()+1e-9) if c<len(X)-5 else -9
    hs=range(2,min(H,24)+1); B=max(np.geomspace(2e-5,2e-2,80),key=lambda b:sum(pico(b,h) for h in hs))
    F=[]
    for i,t in enumerate(T):
        w=max(4/f0,.07 if i==0 else .2); L=int(w*sr); X,df=esp(t,w); s=x[-int(sr):][:L]; Rz=np.abs(np.fft.rfft(s*np.hanning(L),1<<19))/(L/4)
        P2=np.concatenate([[0],np.cumsum(X**2)]); Q2=np.concatenate([[0],np.cumsum(Rz**2)]); m=np.zeros(H+1)       # energía real alrededor de cada armónico, menos el ruido de la sala
        for h in range(1,H+1):
            a0,a1=int((h-.5)*f0/df),min(len(X),int((h+.5)*f0/df))
            if a1<=a0: break
            m[h]=np.sqrt(max(0,(P2[a1]-P2[a0])-2.5*(Q2[a1]-Q2[a0])))
        F.append(m)
    F=[m/np.sqrt((m**2).sum()) for m in F]                                    # la nota siempre se oscurece: los de arriba solo bajan y los cuatro primeros llenan
    for i in range(1,4):
        m=F[i]; q=F[i-1]
        for h in range(5,H+1): m[h]=min(m[h],q[h]*.96)
        if k<84:
            for h in range(2,5): m[h]=min(m[h],q[h]*1.02)
        s=(m[5:]**2).sum(); b=.5*m[1:5]/np.sqrt((m[1:5]**2).sum())+.5*q[1:5]/np.sqrt((q[1:5]**2).sum()); m[1:5]=b/np.sqrt((b**2).sum())*np.sqrt(1-s)
    for i,m in enumerate(F):
        m=m/np.sqrt((m**2).sum()/2); th=np.arange(N)/N*2*np.pi; w=sum(m[h]*np.sin(h*th+PH[h]) for h in range(1,H+1)); F[i]=(m,w)
    pk=max(np.abs(w).max() for _,w in F)
    for m,w in F: blob.append(np.round(w/pk*32000).astype('<i2'))
    out.append((k, N, off)); off+=N*4

b = np.concatenate(blob)
with open(os.path.join(RAIZ, 'core', 'gen', 'bm_piano_rom.c'), 'w', encoding='utf-8', newline='\n') as f:
    f.write('/* SPDX-License-Identifier: GPL-3.0-or-later\n * Generado por tools/gen_piano.py: no editar a mano. Armónicos medidos en Musical Instrument Samples,\n'
            ' * University of Iowa ("may be downloaded and used for any projects, without restrictions"). */\n#include "../bm_piano.h"\n\n'
            'const bm_piano_zone bm_piano_zones[BM_PIANO_ZONES] = {%s};\n\nconst int16_t bm_piano_rom[%d] = {\n' % (', '.join('{%d, %d}' % (N.bit_length() - 1, o) for _, N, o in out), len(b)))
    for i in range(0, len(b), 24): f.write(','.join(str(v) for v in b[i:i + 24]) + ',\n')
    f.write('};\n')
print(len(b) * 2, 'bytes')
