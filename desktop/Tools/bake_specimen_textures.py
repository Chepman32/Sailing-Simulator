"""Make seamless 4K detail from the supplied animal UV atlases and mineral photographs.

Run with a Python containing numpy (including Blender's Python) and FFmpeg. Work at
native pixel pitch. Keep the game model's unique markings, eyes and silhouette on UV0.
"""

from pathlib import Path
import subprocess
import sys

import numpy as np


ROOT = Path(__file__).resolve().parents[2]/"assets/world-surfaces"
SIZE, STEP, OVERLAP = 4096, 64, 8
WIDTH = STEP + 2 * OVERLAP
# Normalized regions in the museum/collection photographs. The abalone specimen
# is shown in five views, only the photographed inner shell is sampled.
REGIONS = {"abalone_nacre": (.69,.19,.88,.59), "baltic_amber": (.04,.06,.96,.94),
           "rock_salt": (.20,.43,.81,.85), "wood_charcoal": (.07,.48,.94,.70)}
ATLASES = ("red_rock_crab","bottlenose_skin","shark_skin")


def read(path):
    dimensions = subprocess.check_output(["ffprobe","-v","error","-select_streams","v:0",
        "-show_entries","stream=width,height","-of","csv=s=x:p=0",str(path)],text=True)
    w,h = map(int,dimensions.strip().split("x"))
    raw = subprocess.check_output(["ffmpeg","-v","error","-i",str(path),"-frames:v","1",
                                  "-f","rawvideo","-pix_fmt","rgb24","-"])
    return np.frombuffer(raw,dtype=np.uint8).reshape(h,w,3)


def write(path, data):
    pixel_format = "gray" if data.ndim == 2 else "rgb24"
    encoding = ["-pix_fmt",pixel_format] if path.suffix == ".png" else ["-q:v","2","-pix_fmt","yuvj444p"]
    subprocess.run(["ffmpeg","-v","error","-y","-f","rawvideo","-pix_fmt",pixel_format,
                    "-s",f"{SIZE}x{SIZE}","-i","-","-frames:v","1",*encoding,str(path)],
                   input=np.ascontiguousarray(np.clip(data,0,255),dtype=np.uint8).tobytes(),check=True)


def candidates(name, colour):
    h,w = colour.shape[:2]
    x0,y0,x1,y1 = REGIONS.get(name,(0,0,1,1))
    choices = []
    for y in range(int(y0*h),int(y1*h)-WIDTH,32):
        for x in range(int(x0*w),int(x1*w)-WIDTH,32):
            p = colour[y:y+WIDTH:5,x:x+WIDTH:5].astype(np.float32)
            r,g,b = p.mean(axis=(0,1))
            if name=="red_rock_crab" and (r<95 or g>r*.88 or b>r*.70):
                continue
            if name in ("bottlenose_skin","shark_skin") and (r<21 or r>171 or r>1.14*b):
                continue
            if name=="rock_salt" and (r<146 or b<69):
                continue
            if name=="baltic_amber" and (r<95 or b>r*.76):
                continue
            if np.min(p)<4 or np.max(p)>252:
                continue
            # Exclude UV chart joins and hard reflections. Rank the remaining patches
            # by their largest gradients so broad pigmentation is not baked as relief.
            gradient = abs(np.diff(p,axis=0)).max(axis=2)+abs(np.diff(p,axis=1)).max(axis=2).T
            choices.append((np.percentile(gradient,97),y,x))
    if len(choices)<40:
        raise ValueError(f"Insufficient clean surface in {name}")
    choices.sort()
    if name=="wood_charcoal":
        # The photographer used a shallow focal plane. Keep the clearly resolved grain.
        return [(y,x) for _,y,x in choices[len(choices)*2//5:len(choices)*9//10]]
    return [(y,x) for _,y,x in choices[:max(40,int(.66*len(choices)))]]


def bake(name):
    folder = ROOT/name
    colour = read(folder/"original/color.jpg")
    atlas = name in ATLASES
    if atlas:
        normal = read(folder/"original/normal.jpg")
        arm = read(folder/"original/surface.jpg")
    choices = candidates(name,colour)
    rng = np.random.default_rng(sum(name.encode()))
    # Feather overlapping patches and fold both edges back onto the opposite side.
    ramp = np.ones(WIDTH,dtype=np.float32)
    ramp[:2*OVERLAP] = (np.arange(2*OVERLAP)+.5)/(2*OVERLAP)
    ramp[-2*OVERLAP:] = 1.-ramp[:2*OVERLAP]
    weights = np.outer(ramp,ramp)[:,:,None]
    buffer = np.zeros((SIZE+2*OVERLAP,SIZE+2*OVERLAP,7),dtype=np.float32)
    for row in range(0,SIZE,STEP):
        for col in range(0,SIZE,STEP):
            y,x = choices[rng.integers(len(choices))]
            pigment = colour[y:y+WIDTH,x:x+WIDTH].astype(np.float32)/255.
            shade = pigment @ np.array((.213,.715,.072),dtype=np.float32)
            variation = shade/max(.08,float(shade.mean()))-1.
            # Chromatic detail is valuable for nacre. Remove the donor's bulk colour
            # and low-frequency lighting before adding this to an existing game pigment.
            gain = pigment/np.maximum(.08,pigment.mean(axis=(0,1)))-1.
            rgb = .56 + np.clip(gain,-.44,.44)*(.64 if atlas else .78)
            if atlas:
                n = normal[y:y+WIDTH,x:x+WIDTH,:2].astype(np.float32)/127.5-1.
                n = np.clip(n-n.mean(axis=(0,1)),-.50,.50)
                rough = arm[y:y+WIDTH,x:x+WIDTH,1].astype(np.float32)/255.
                rough = np.clip(.55+rough-rough.mean(),.20,.90)
            else:
                gy,gx = np.gradient(shade)
                n = np.clip(np.stack((-gx,gy),axis=2)*2.6,-.38,.38)
                rough = np.clip(.55-.47*variation,.27,.83)
            values = np.dstack((rgb,n,rough,np.ones_like(shade)))
            buffer[row:row+WIDTH,col:col+WIDTH] += weights*values
    buffer[:2*OVERLAP,:,:] += buffer[SIZE:,:,:]
    buffer[:,:2*OVERLAP,:] += buffer[:,SIZE:,:]
    tile = buffer[:SIZE,:SIZE,:6] / buffer[:SIZE,:SIZE,6:7]
    write(folder/"color.jpg",tile[:,:,:3]*255.)
    nxy = tile[:,:,3:5]
    nz = np.sqrt(np.maximum(.01,1.-np.sum(nxy*nxy,axis=2)))
    write(folder/"normal.jpg",(np.dstack((nxy,nz))*.5+.5)*255.)
    write(folder/"surface.jpg",np.repeat(tile[:,:,5:6],3,axis=2)*255.)
    print(name,len(choices),flush=True)


def blue_whale_skin():
    folder = ROOT/"blue_whale_skin"
    photo = read(folder/"original/whale-tag-2.jpg")
    height, width = photo.shape[:2]
    luminance = np.log1p(photo @ np.array((.213, .715, .072), dtype=np.float32))

    # The outline was traced on an 820 x 547 preview of Craig Hayslip's photograph.
    # Inset from wet edges and exclude the tag, its shadow and the entire antenna.
    outline = [(117,523),(160,452),(202,397),(246,341),(308,279),(372,217),
               (440,164),(516,121),(549,109),(593,119),(645,144),(693,179),
               (728,225),(705,251),(661,278),(610,304),(550,326),(510,338),
               (423,333),(356,320),(305,321),(280,340),(253,407),(209,472),(176,524)]
    y, x = np.mgrid[:547,:820]
    skin = np.zeros(x.shape, dtype=bool)
    for (ax,ay),(bx,by) in zip(outline, outline[1:]+outline[:1]):
        if ay != by:
            skin ^= ((ay > y) != (by > y)) & (x < ax+(y-ay)*(bx-ax)/(by-ay))
    skin[263:332,431:540] = False

    step, overlap = 256, 96
    side = step+overlap
    mask_w, mask_h = int(np.ceil(side*820/width))+1, int(np.ceil(side*547/height))+1
    patches = [(round(y*height/547),round(x*width/820))
               for y in range(0,547-mask_h,6) for x in range(0,820-mask_w,6)
               if skin[y:y+mask_h,x:x+mask_w].all()]
    # Quilt at the camera's native pixel pitch, with complementary feather weights
    # on all four periodic edges. Each source location is used at most once.
    count = (SIZE//step)**2
    indices = np.random.default_rng(41553).choice(len(patches),count,replace=False)
    ramp = (.5-.5*np.cos(np.pi*(np.arange(overlap)+.5)/overlap)).astype(np.float32)
    edge = np.ones(side, dtype=np.float32)
    edge[:overlap], edge[-overlap:] = ramp, 1.-ramp
    window = np.outer(edge,edge)
    quilt = np.zeros((SIZE+overlap,SIZE+overlap), dtype=np.float32)
    for i, index in enumerate(indices):
        row, col = divmod(i,SIZE//step)
        y,x = patches[index]
        patch = luminance[y:y+side,x:x+side]
        lo, hi = np.percentile(patch,[2,98])
        signal = np.clip(patch,lo,hi)-np.median(patch)
        quilt[row*step:row*step+side,col*step:col*step+side] += signal*window
    quilt[:overlap,:] += quilt[SIZE:,:]
    quilt[:,:overlap] += quilt[:,SIZE:]

    # Separate small-scale texture from broad pigmentation, sunlight and camera
    # noise. These are estimated surface responses. Colour stays on the whale's UV0.
    spectrum = np.fft.rfft2(quilt[:SIZE,:SIZE])
    frequency2 = (np.fft.fftfreq(SIZE)[:,None]**2 + np.fft.rfftfreq(SIZE)[None,:]**2).astype(np.float32)

    def blur(sigma):
        kernel = np.exp((-2*np.pi**2*sigma**2)*frequency2)
        return np.fft.irfft2(spectrum*kernel,s=(SIZE,SIZE))

    small = blur(2)
    relief = small-blur(8)
    dx = (np.roll(relief,-1,axis=1)-np.roll(relief,1,axis=1))*.5
    dy = (np.roll(relief,-1,axis=0)-np.roll(relief,1,axis=0))*.5
    gain = .12 / np.sqrt(.5*np.mean(dx*dx+dy*dy))
    nx, ny = np.clip(-dx*gain,-.34,.34), np.clip(dy*gain,-.34,.34)
    length = np.sqrt(1.+nx*nx+ny*ny)
    normal = np.stack((nx/length,ny/length,1./length),axis=2)
    write(folder/"normal.png",np.rint((normal*.5+.5)*255))
    grain = small-blur(30)
    roughness = .50-.11*np.clip(grain/grain.std(),-2.5,2.5)
    write(folder/"surface.png",np.rint(roughness*255))


if __name__=="__main__":
    for specimen in sys.argv[1:] or (*ATLASES,*REGIONS,"blue_whale_skin"):
        if specimen == "blue_whale_skin":
            blue_whale_skin()
        else:
            bake(specimen)
