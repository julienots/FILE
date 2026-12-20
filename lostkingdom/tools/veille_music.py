"""La Veille — 24 measures in 6/8. Render the original loop using numpy and ffmpeg."""
import subprocess
from pathlib import Path
import numpy as np

RATE = 48000
beat = 0.375
size = int(24 * 6 * beat * RATE)
mix = np.zeros((size, 2))

def note(start, key, beats, amp, pan, voice):
    dur = beats * beat
    t = np.arange(round(dur * RATE)) / RATE
    phase = 2*np.pi * (440 * 2**((key-69)/12)) * t
    if voice == 'bell':
        y = sum(g * np.sin(phase*h) * np.exp(-t*d)
                for h, g, d in [(1,1,1.2),(2.01,.36,1.7),(3.96,.14,3),(5.43,.08,4)])
        y *= 1-np.exp(-170*t)
    elif voice == 'lute':
        y = (np.sin(phase) + .36*np.sin(phase*2.002) + .19*np.sin(phase*3))*np.exp(-3.3*t)*(1-np.exp(-230*t))
    else:
        phase += .065*np.sin(2*np.pi*4.8*t)
        y = np.sin(phase)+.42*np.sin(phase*1.003)+.17*np.sin(phase*2)+.08*np.sin(phase*3)
        y *= np.sin(np.pi*t/dur)**1.35
    y *= amp*np.minimum(1, (dur-t)*12)
    start = int(start*beat*RATE)
    for ch, level in enumerate([1-pan,1+pan]):
        i = start % size
        n = min(size-i,len(y))
        mix[i:i+n,ch] += y[:n]*level
        mix[:len(y)-n,ch] += y[n:]*level

harmony = [(38,45,53,57),(34,41,50,53),(41,48,57,60),(36,43,52,55),
           (31,38,46,53),(34,41,50,57),(33,40,50,52),(33,40,49,55)]
tune = [[69,72,74,76,77,76,72,69],[74,77,81,79,77,74,76,73],[69,65,67,64,62,65,64,62]]
for section, melody in enumerate(tune):
    for bar, chord in enumerate(harmony):
        b = (section*8+bar)*6
        if section == 2 and bar == 7:
            chord = harmony[0]
        for j,k in enumerate(chord):
            note(b-1+j*.08,k,8,.097 if j==0 else .046,(-1)**j*.32,'bow')
        for j,k in enumerate([0,2,1,3,2,1]):
            if section==2 and j%2: continue
            note(b+j+(.035 if j%3 else 0),chord[k]+12,4,.082 if j%3 else .118,-.27,'lute')
        note(b,melody[bar],8,.12,.19,'bow')
        if bar%2==0:
            note(b,melody[bar]+12,10,.072,.33,'bell')
        if section==1 or bar in (1,5):
            note(b+3.5,melody[(bar+1)%8],3.5,.074,.27,'bell')
for delay, gain in [(.127,.14),(.285,.11),(.448,.085),(.787,.06)]:
    mix += gain*np.roll(mix[:,::-1],round(RATE*delay),axis=0)
mix *= .78 / np.max(np.abs(mix))
out = Path(__file__).resolve().parents[1]/'assets/audio/music/veille.ogg'
subprocess.run(['ffmpeg','-loglevel','error','-y','-f','f32le','-ar',str(RATE),'-ac','2','-i','-',
                '-c:a','libvorbis','-q:a','4',str(out)],input=mix.astype('<f4').tobytes(),check=True)
