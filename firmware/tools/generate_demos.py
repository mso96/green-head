"""Generate three original short instrumental demos, using only Python stdlib.
No recordings or third-party compositions are used. Output: mono PCM16 WAV
in firmware/songs/, so the player has something to play without your own music.

Usage: python3 firmware/tools/generate_demos.py
"""
from pathlib import Path
import math
import random
import struct
import wave

RATE = 22050
OUT = Path(__file__).resolve().parent.parent / 'songs'
OUT.mkdir(exist_ok=True)

def make(name, notes, roots, bpm, tone):
    beat = 60 / bpm
    duration = 32 * beat
    data = [0.0] * int((duration + .8) * RATE)
    rng = random.Random(42)
    def note(start, midi, length, gain, kind):
        freq = 440 * 2 ** ((midi - 69) / 12)
        base = int(start * RATE)
        count = min(int(length * RATE), len(data) - base)
        for i in range(count):
            t = i / RATE
            attack = min(1, t / .008)
            release = min(1, (count-i) / (RATE*.06))
            env = attack * release * math.exp(-t * (4 if kind == 'bell' else 2))
            p = 2 * math.pi * freq * t
            sound = math.sin(p)
            if kind == 'bell': sound += .28 * math.sin(2*p) + .1 * math.sin(3*p)
            if kind == 'chip': sound += .28 * math.sin(3*p) + .12 * math.sin(5*p)
            data[base+i] += gain * env * sound
    for b in range(32):
        root = roots[(b//4) % len(roots)]
        note(b*beat, root, beat*.9, .15, 'bass')
        if b % 2 == 0:
            for interval in (12,15,19): note(b*beat,root+interval,beat*1.8,.055,'bell')
        for half in range(2):
            n = notes[(b*2+half) % len(notes)]
            if n: note((b+half*.5)*beat,n,beat*.48,.19,tone)
        # Soft kick and closed hi-hat.
        start = int(b*beat*RATE)
        for i in range(int(.12*RATE)):
            t=i/RATE
            data[start+i] += .12 * math.sin(2*math.pi*(70*t-100*t*t))*math.exp(-30*t)
        for h in (0,.5):
            start=int((b+h)*beat*RATE)
            for i in range(int(.035*RATE)):
                data[start+i] += .025*rng.uniform(-1,1)*math.exp(-i/(RATE*.008))
    peak=max(abs(x) for x in data)
    scale=.65/max(peak,1)
    with wave.open(str(OUT/name),'wb') as f:
        f.setparams((1,2,RATE,0,'NONE','not compressed'))
        pcm=bytearray()
        for i,x in enumerate(data):
            fade=min(1,i/(RATE*.1),(len(data)-i)/(RATE*.5))
            pcm.extend(struct.pack('<h',int(max(-1,min(1,x*scale*fade))*32767)))
        f.writeframes(pcm)
    print(name, round(len(data)/RATE,1), 'seconds')

make('01_Neon_Arcade.wav',[72,79,75,79,74,79,77,0,75,82,79,75,74,70,67,0],[48,44,51,46],120,'chip')
make('02_Moon_Drive.wav',[69,0,76,72,71,0,67,71,69,72,76,0,74,71,67,0],[45,41,48,43],100,'bell')
make('03_Pocket_Sunrise.wav',[74,78,81,78,76,74,69,0,73,76,81,83,81,76,73,0],[50,47,43,45],128,'bell')

# Diagnostic: same 44.1 kHz sine and source amplitude as standalone test.
with wave.open(str(OUT / '00_Test_440Hz.wav'), 'wb') as f:
    f.setparams((1, 2, 44100, 0, 'NONE', 'not compressed'))
    frames = 44100 * 8
    pcm = bytearray()
    for i in range(frames):
        fade = min(1.0, i / 441.0, (frames - i) / 441.0)
        value = round(32767 * .20 * fade * math.sin(2 * math.pi * 440 * i / 44100))
        pcm.extend(struct.pack('<h', value))
    f.writeframes(pcm)
print('00_Test_440Hz.wav', 8, 'seconds')
