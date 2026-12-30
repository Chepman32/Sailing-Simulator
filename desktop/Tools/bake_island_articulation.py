"""Estimate lip posture from the actual island voice takes, without runtime FFTs."""
from pathlib import Path
import wave
import numpy as np
from scipy.ndimage import gaussian_filter1d, maximum_filter1d

ROOT=Path(__file__).resolve().parents[2]
VOICES=('June','Miles','Rae','Finn')
RATE=30
LINES=69


def analyse(file):
    with wave.open(str(file),'rb') as wav:
        if wav.getnchannels()!=1 or wav.getsampwidth()!=2:
            raise ValueError(f'Expected mono PCM16 in {file}')
        hz=wav.getframerate()
        signal=np.frombuffer(wav.readframes(wav.getnframes()),dtype='<i2')/32768.
    # Proportional timing makes the final sample coincide with clip end,
    # even with a non-integral number of frames or a resampled cooked asset.
    frames=round(len(signal)/hz*RATE)+1
    half=round(.022*hz)
    starts=np.linspace(0,len(signal),frames).round().astype(int)
    windows=np.lib.stride_tricks.sliding_window_view(np.pad(signal,half),2*half)[starts]
    power=abs(np.fft.rfft(windows*np.hanning(2*half)))**2
    freq=np.fft.rfftfreq(2*half,1./hz)
    def energy(lo,hi):
        return power[:,(freq>=lo)&(freq<hi)].sum(1)
    total=energy(85,9000)
    if total.max()<=0:
        raise ValueError(f'Silent clip {file}')
    level=np.sqrt(total/np.percentile(total,96))
    active=np.clip((level-.012)*10.,0.,1.)
    # Low second-formant energy favours rounding. Front vowels and
    # fricatives favour spreading. These are continuous cues, not labels.
    low=energy(480,1320)
    high=energy(1540,3350)+.7*energy(3400,8800)
    balance=np.log10((low+1.e-6)/(high+1.e-6))
    round_lips=active*np.clip((balance-.23)*.69,0.,1.)
    spread=active*np.clip((.65-balance)*.67,0.,1.)
    # Compressions near consonants, leaving longer pauses at rest.
    seal=(1.-active)*maximum_filter1d(active,5)
    accent=np.clip(level-.29,0.,1.)
    packed=np.zeros(frames,dtype=np.uint16)
    for i,channel in enumerate((round_lips,spread,seal,accent)):
        channel=gaussian_filter1d(channel,.82)
        packed|=(channel*15.).round().astype(np.uint16)<<(i*4)
    return packed


def bake():
    samples=[]
    offsets=[0]
    for voice in VOICES:
        for i in range(1,LINES+1):
            values=analyse(ROOT/f'RawAssets/Audio/Island/SW_Talk_{voice}_{i:02}.wav')
            samples.extend(values)
            offsets.append(len(samples))
    output=ROOT/'desktop/Source/SailingSimulatorDesktop/IslandArticulation.inl'
    with output.open('w') as stream:
        stream.write('// Generated from SW_Talk by desktop/Tools/bake_island_articulation.py\n')
        stream.write('constexpr const TCHAR* VoiceNames[]={'+','.join(f'TEXT("{v}")' for v in VOICES)+'};\n')
        stream.write(f'constexpr int32 LinesPerVoice={LINES};\n')
        for name,data in [('LipOffsets',offsets),('LipSamples',samples)]:
            if max(data)>65535:
                raise ValueError(name)
            stream.write('constexpr uint16 '+name+'[]={\n')
            for n in range(0,len(data),16):
                stream.write('    '+','.join(str(v) for v in data[n:n+16])+',\n')
            stream.write('};\n')
    print(len(offsets)-1,'recordings,',len(samples),'sampled lip poses')


if __name__=='__main__':
    bake()
