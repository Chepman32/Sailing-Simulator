"""Rebuild the approved Meridian edits from the credited recordings with NumPy and FFmpeg.

The default input is the archived Originals directories. A separate input directory
may instead contain the original files named in SOURCES.json. The edit and source
catalogs are relative to the repository, so the same edit list works on any platform.
"""
import argparse
from concurrent.futures import ThreadPoolExecutor
from functools import lru_cache
import hashlib
import json
from pathlib import Path
import re
import subprocess
import wave

import numpy as np

ROOT = Path(__file__).resolve().parents[2] / 'RawAssets/Audio/MegaIsland'
RATE = 48000
FF = ['ffmpeg', '-nostdin', '-hide_banner', '-threads', '1', '-filter_threads', '1']
SOURCES = json.loads((ROOT / 'SOURCES.json').read_text())
EDITS = json.loads((ROOT / 'EDITS.json').read_text())


def digest(path):
    with path.open('rb') as f:
        return hashlib.file_digest(f, 'sha256').hexdigest()


@lru_cache(maxsize=12)
def decode(path, channels):
    command = FF + ['-loglevel', 'error', '-i', str(path), '-vn', '-ac', str(channels),
                    '-af', 'highpass=f=25,aresample=48000', '-f', 'f32le', '-']
    signal = np.frombuffer(subprocess.check_output(command), '<f4').reshape(-1, channels)
    if len(signal) < RATE // 400 or not np.isfinite(signal).all() or np.max(abs(signal)) < 0.0001:
        raise ValueError(f'Empty or invalid source: {path}')
    return signal


def level(signal):
    return np.sqrt(np.mean(np.square(signal, dtype=np.float64)) + 1e-14)


def envelope(signal, hop):
    frames = len(signal) // hop
    if not frames:
        return np.array([level(signal)])
    return np.sqrt(np.mean(signal[:frames * hop].reshape(frames, -1)**2, axis=1) + 1e-12)


def ramp(signal, attack, release):
    for end, seconds in ((False, attack), (True, release)):
        size = min(len(signal)//3, max(1, round(seconds*RATE)))
        target = signal[::-1] if end else signal
        target[:size] *= np.sin(np.linspace(0, np.pi/2, size))[:, None]**2
    return signal


def periodic(signal, fade):
    """Overlap corresponding material. The last sample is immediately before the first in the source."""
    fade = min(max(2, fade), len(signal)//3)
    t = np.linspace(0, np.pi/2, fade, dtype=np.float32)[:, None]
    mixed = signal[-fade:] * np.cos(t) + signal[:fade] * np.sin(t)
    return np.concatenate([signal[fade:-fade], mixed])


def loop_layer(signal, frames, rng, mode):
    fade = min(round(RATE*(0.10 if mode=='engine' else 0.78)), frames//10, len(signal)//6)
    if len(signal) >= frames+fade:
        length = frames+fade
        choices = np.linspace(0, len(signal)-length, 22).astype(int)
        def score(at):
            e = envelope(signal[at:at+length], RATE//20)
            return (np.percentile(e, 20)+0.00001)/(np.std(e)+0.002) + rng.random()*0.03
        start = int(max(choices, key=score))
        return periodic(signal[start:start+length], fade), start
    bed = periodic(signal, fade)
    start = int(rng.integers(0, len(bed)))
    # Close the extended layer itself before combining it with layers of other lengths.
    take = bed[(np.arange(frames+fade)+start) % len(bed)]
    return periodic(take, fade), start


def music_edit(signal, key):
    # The original files contain the composer's tempo tags. Match bar counts,
    # comparing neighboring beats at both ends to avoid a change of chord at the wrap.
    bpm, bars = (128, 24) if key=='lobby' else (70, 16)
    beat = RATE * 60 / bpm
    frames = round(4*bars*beat)
    fade = round(0.058*RATE)
    starts = np.arange(round(beat*8), len(signal)-frames-round(beat*5), round(beat/2))
    def signature(at):
        tail = signal[at:at+round(beat*2)].mean(axis=1)
        blocks = np.array_split(tail, 8)
        return np.concatenate([np.log1p(12*np.abs(np.fft.rfft(b*np.hanning(len(b)), n=2048))[:400].reshape(40,10).mean(1)) for b in blocks])
    at = int(min(starts, key=lambda i: np.mean((signature(i)-signature(i+frames))**2)))
    return periodic(signal[at:at+frames+fade], fade), at


def cut_event(signal, frames, take, name, rng):
    hop = 144
    env = envelope(signal, hop)
    limit = len(signal)
    sequence = any(x in name for x in ('Step_', 'TerminalKey', 'Glasses', 'CameraShutter', 'EmberPop', 'RiggingTap'))
    min_span = round(RATE*(0.13 if sequence else min(0.4,frames/RATE*0.6))/hop)
    delayed = np.pad(env, (4,0), mode='edge')[:-4]
    flux = np.maximum(0, env - 0.68*delayed)
    # A usable attack has both energy and a local peak. Separate attacks exclude two edits of one footfall.
    threshold = max(np.percentile(flux, 80), np.max(flux)*0.095)
    candidates = np.flatnonzero((flux>=threshold) & (flux>=np.roll(flux,1)) & (flux>=np.roll(flux,-1)))
    selected = []
    for i in candidates[np.argsort(flux[candidates])[::-1]]:
        if all(abs(i-j) >= min_span for j in selected):
            selected.append(int(i))
        if len(selected)>=45:
            break
    selected.sort()
    if 'Door_' in name and len(selected)>2:
        mid = len(selected)//2
        selected = selected[:mid] if '_Open_' in name else selected[mid:]
    if '_Start_' in name:
        selected = selected[:max(1,len(selected)//3)]
    if not selected:
        selected=[int(np.argmax(env))]
    if len(signal) <= frames*1.45:
        peak = int(np.argmax(env)) if sequence else selected[0]
        start=0
    else:
        # Stable selection of distinct isolated performances when rows share the same original.
        which = round(((take-1)*0.195+0.11)%1*(len(selected)-1))
        peak = selected[which]
        start = peak
        while start>max(0,peak-round(0.20*RATE/hop)) and env[start-1] > max(env[peak]*0.065,np.percentile(env,10)*1.2):
            start-=1
        start=max(0,start*hop-round(0.003*RATE))
    end = min(limit, start+frames)
    if sequence and end-start>RATE*0.24:
        local=envelope(signal[start:end],hop)
        look=max(1,min(len(local)-1, (peak*hop-start)//hop + int(.085*RATE/hop)))
        low=np.flatnonzero(local[look:]<max(np.max(local)*0.075, np.percentile(local,12)))
        if len(low) and low[0]+look > RATE*.15/hop:
            end=min(end,start+int((look+low[0])*hop+.035*RATE))
    s=signal[start:end].copy()
    # Remove capture silence and align tactile response to the input frame.
    hot=np.flatnonzero(np.max(abs(s),axis=1)>max(.00013,np.percentile(abs(s),99.8)*.027))
    if len(hot):
        begin=max(0,int(hot[0])-int(.002*RATE))
        start+=begin
        s=s[begin:max(begin+1,int(hot[-1])+int(.028*RATE))]
    return ramp(s, .0015, min(.11, len(s)/RATE*.13)), start


def perspective(signal, cutoff):
    # Cosine shoulder rolls off close voices and mechanical detail on distant layers.
    freq=np.fft.rfftfreq(len(signal),1/RATE)
    response=1/(1+(freq/cutoff)**4)
    return np.fft.irfft(np.fft.rfft(signal,axis=0)*response[:,None],n=len(signal),axis=0).astype(np.float32)


def build_edit(name, edit, originals):
    seed=int.from_bytes(hashlib.sha256(name.encode()).digest()[:8], 'little')
    rng=np.random.default_rng(seed)
    lo,hi=edit['target']
    loop=edit['kind']=='Loop'
    frames=round(RATE*(lo+(hi-lo)*rng.uniform(.25,.74)))
    channels=edit['channels']
    dest=np.zeros((frames,channels),np.float32)
    parts=[]
    used_end=0
    for layer,key in enumerate(edit['sources']):
        music=name.startswith('SW_Music_')
        item=SOURCES[key]
        source=originals/item['file'] if originals else ROOT/item['local']
        raw=decode(source,2 if music else 1)
        if music:
            sound,start=music_edit(raw,key)
            return sound,[dict(source=key,start_s=round(start/RATE,4))]
        if loop:
            sound,start=loop_layer(raw,frames,rng,'engine' if '_Engine_' in name else 'field')
        else:
            sound,start=cut_event(raw,frames,edit['take'],name,rng)
        parts.append(dict(source=key,start_s=round(start/RATE,4)))
        if loop:
            if name.startswith('SW_Amb_'):
                sound=perspective(sound, (5600,3800,1950)[layer])
            elif name.startswith('SW_Room_') and layer:
                sound=perspective(sound, 1200 if 'HarbourOffice' in name else 1900)
            elif 'Neon_' in name:
                sound=sound-perspective(sound,270)
            elif 'Transformer_' in name:
                sound=perspective(sound,820)
            sound=sound*(.10/max(.0001,level(sound)))
            gain=(1,.58,.30)[layer]
            if channels==2:
                angle=(.46,1.20,.83)[layer]
                sound=sound*np.array([np.cos(angle),np.sin(angle)],dtype=np.float32)
            dest+=sound*gain
        else:
            if 'DispatchPA' in name:
                sound=perspective(sound,2100)-perspective(sound,370)
            if 'BrakeDistant' in name:
                sound=perspective(sound,1900)
            sound=sound*(.12/max(.001,level(sound)))
            delay=(round(frames*.31) if layer else 0)
            if edit['category']=='UI_Economy' or 'SonarPing' in name or 'CacheReturn' in name or 'LiftChime' in name:
                # Different authored UI motifs use different source attacks. Short multi-tap
                # reflections add sustain and width; the dry attack stays centered in the game.
                repeats=1 if ('Hover' in name or 'Click' in name or 'Tab_' in name) else 4
                spacing=max(1,int(frames*(.11 if len(edit['sources'])>1 else .17)))
                for k in range(repeats):
                    at=delay+k*spacing
                    n=min(len(sound),frames-at)
                    if n<=0:break
                    gains=np.ones(channels) if k==0 or channels==1 else np.array([.48,1.] if k%2 else [1.,.48])
                    dest[at:at+n]+=sound[:n]*gains*.53**k
                    used_end=max(used_end,at+n)
            else:
                n=min(frames,len(sound))
                dest[:n]+=sound[:n]
                used_end=max(used_end,n)
    if not loop:
        dest=ramp(dest[:max(round(lo*RATE),used_end)],.0006,.012)
    return dest,parts


def meter(signal):
    # BS.1770 requires a 400 ms block. Meter a contiguous train of the same event
    # for short one-shots, as its attribution is a single event with no editorial silence.
    if len(signal)<RATE*0.5:
        signal=np.tile(signal,(int(2*RATE/len(signal))+1,1))
    command=FF+['-f','f32le','-ar',str(RATE),'-ac',str(signal.shape[1]),'-i','-',
                '-af','loudnorm=I=-14:TP=-1:LRA=7:print_format=json','-f','null','-']
    run=subprocess.run(command,input=signal.astype('<f4',copy=False).tobytes(),capture_output=True,check=True)
    report = run.stderr.decode()
    result = json.loads(report[report.rindex('{'):report.rindex('}') + 1])
    return float(result['input_i']),float(result['input_tp'])


def master(name,originals):
    edit=EDITS[name]
    target=-23 if edit['kind']=='Loop' else -14
    signal,parts=build_edit(name,edit,originals)
    integrated,peak=meter(signal)
    if not np.isfinite(integrated):
        raise ValueError(f'No measurable loudness in {name}')
    signal*=10**((target-integrated)/20)
    integrated,peak=meter(signal)
    if peak > -1.04:
        # A linked gain envelope retains the shape of each transient. Repeating
        # boundary context also gives the lookahead limiter continuous state on loops.
        base=signal.copy()
        drive=1.
        for _ in range(9):
            pad=min(len(base),round(.08*RATE))
            surrounded=np.concatenate([base[-pad:],base,base[:pad]])*drive
            command=FF+['-loglevel','error','-f','f32le','-ar',str(RATE),'-ac',str(signal.shape[1]),'-i','-',
                        '-af','alimiter=limit=0.82:attack=2:release=24:level=0:latency=1','-f','f32le','-']
            limited=subprocess.check_output(command,input=surrounded.astype('<f4').tobytes())
            signal=np.frombuffer(limited,'<f4').reshape(-1,signal.shape[1])[pad:pad+len(base)].copy()
            integrated,peak=meter(signal)
            margin=-1.10-peak
            gain=min(margin,target-integrated)
            signal*=10**(gain/20)
            remaining=target-integrated-gain
            if remaining<=.30:break
            drive*=10**((remaining+1.5)/20)
    integrated,peak=meter(signal)
    if peak>-1.02:
        signal*=10**((-1.06-peak)/20)
    words=np.rint(signal*32767).clip(-32767,32767).astype('<i2')
    output=ROOT/edit['category']/name
    output.parent.mkdir(exist_ok=True)
    with wave.open(str(output),'wb') as w:
        w.setparams((edit['channels'],2,RATE,0,'NONE','not compressed'))
        w.writeframes(words.tobytes())
    out=words.astype(np.float32)/32768
    integrated,peak=meter(out)
    if peak>-.98 or not np.isfinite(integrated):
        raise ValueError(f'Failed output measurement for {name}: {integrated}, {peak}')
    result=dict(seconds=round(len(out)/RATE,5),lufs=integrated,dBTP=peak,sha256=digest(output),layers=parts)
    if edit['kind']=='Loop':
        result['join_delta']=round(float(abs(out[0]-out[-1]).max()),6)
    return name,result


if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('originals', type=Path, nargs='?')
    p.add_argument('--jobs',type=int,default=4)
    p.add_argument('--only',default='')
    args=p.parse_args()
    names=[n for n in EDITS if re.search(args.only,n)]
    qa=ROOT/'MASTERING.json'
    reports=json.loads(qa.read_text()) if qa.exists() else {}
    with ThreadPoolExecutor(max_workers=args.jobs) as pool:
        results=pool.map(lambda n:master(n,args.originals),names)
        for j,(name,info) in enumerate(results,1):
            reports[name]=info
            if j%25==0:
                print(f'{j}/{len(names)} masters',flush=True)
                qa.write_text(json.dumps(reports,ensure_ascii=False,indent=2)+'\n')
    qa.write_text(json.dumps(reports,ensure_ascii=False,indent=2)+'\n')
    for meta in SOURCES.values():
        path=args.originals/meta['file'] if args.originals else ROOT/meta['local']
        if path.exists():meta['sha256']=digest(path)
    (ROOT/'SOURCES.json').write_text(json.dumps(SOURCES,ensure_ascii=False,indent=2)+'\n')
