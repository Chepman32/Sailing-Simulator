"""Linear BC7 data maps for the resident skin and hair materials."""
import numpy as np
from PIL import Image
from scipy.interpolate import LinearNDInterpolator
from scipy.ndimage import gaussian_filter
from island_cast import WORK


def write(name, data):
    pixels=(np.clip(data,0.,1.)*255.).round().astype(np.uint8)
    Image.fromarray(pixels).save(WORK/(name+'.png'))


def anatomy():
    # Landmarks are in centimetres centred between the eyes. Smooth low
    # frequency masks across UV seams without baking lighting into colour.
    with np.load(WORK/'face-landmarks.npz') as data:
        uv,xyz=data['uv'],data['xyz']
    x,y,z=xyz.T
    x=np.abs(x)
    front=np.clip((z+4.)/4.,0.,1.)
    def region(cx,cy,w,h):
        return np.exp(-((x-cx)/w)**2-((y-cy)/h)**2)*front
    lid=region(3.14,-.27,1.67,.91)
    cheeks=region(4.1,-2.5,2.1,1.85)
    nose=region(0.,-3.1,1.62,1.65)
    forehead=region(0.,3.4,4.,2.8)
    jaw=region(1.7,-9.,4.1,2.2)+region(4.8,-6.8,1.3,2.)
    stubble=(jaw+region(1.2,-5.64,1.8,.52))*(1.-region(0.,-6.72,2.8,.83))
    warm=.72*cheeks+.64*nose+.51*lid+.28*region(0.,-6.55,2.6,.64)
    shadow=lid+.47*region(3.25,.84,1.94,.69)+.6*region(.94,-4.58,.68,.39)
    oil=.94*nose+.73*forehead+.59*region(0.,-.5,1.1,1.86)+.42*cheeks
    values=np.stack([stubble,warm,shadow,oil],axis=1).clip(0,1)
    interp=LinearNDInterpolator(uv,values,fill_value=0.)
    axis=(np.arange(1024)+.5)/1024
    field=interp(*np.meshgrid(axis,axis))
    write('T_FaceZones',gaussian_filter(field,(1.6,1.6,0)))


def strands():
    # Eight clumps with independent fibres. RGB carries lightness, the
    # cross-section normal and cuticle gloss. Alpha is projected coverage.
    rng=np.random.default_rng(945)
    out=np.zeros((1024,1024,4),np.float32)
    y,x=np.ogrid[0:1:1024j,-1:1:128j]
    for lane in range(8):
        tile=out[:,128*lane:128*(lane+1)]
        tile[:,:,:3]=[.45,.5,.5]
        count=13 if lane>=6 else 40+lane*2
        for i in range(count):
            start=rng.uniform(-.88,.88)
            end=start*rng.uniform(.31,1.)+rng.uniform(-.12,.12)
            centre=start*(1-y)+y*end+np.sin(np.pi*y)*rng.uniform(-.17,.17)
            centre+=rng.uniform(.018,.056)*np.sin(y*rng.uniform(5.,12.)+rng.uniform(0.,6.28))
            length=rng.uniform(.59,1.)-.115*abs(start)
            taper=np.clip((length-y)/.18,0.,1.)
            radius=(.25+.75*taper)*rng.uniform(.013,.029)
            dx=(x-centre)/radius
            a=np.clip((1.-np.abs(dx))*2.2+.49,0.,1.)*np.sqrt(taper)
            a*=np.clip((.935-np.abs(x))*13.,0.,1.)
            value=(.76+.35*y)*rng.uniform(.19,.89)
            slope=.5+.36*np.clip(dx,-1.,1.)
            for channel,src in enumerate((value,slope,rng.random())):
                tile[:,:,channel]+=a*(src-tile[:,:,channel])
            tile[:,:,3]+=a*(1.-tile[:,:,3])
    print('Mean fibre opacity by lane',out[:,:,3].reshape(1024,8,-1).mean((0,2)))
    write('T_HairStrands',out)


def undercoat():
    # A continuous secondary field between the separated card tips. The
    # roots stay dark and the specular response varies along each fibre.
    rng=np.random.default_rng(9987)
    size=1024
    y,x=np.ogrid[:size,:size]
    def field(width,drift):
        fibre=rng.normal(size=size)
        fibre=gaussian_filter(fibre,width,mode='wrap')
        fibre/=fibre.std()
        u=x+drift*np.sin((y*2.+x*3.)*(np.pi*2/size))
        u+=.45*drift*np.sin((y-x*4.)*(np.pi*2/size))
        return np.interp(u.ravel(),np.arange(size),fibre,period=size).reshape(size,size)
    locks=field(8.,11.)
    fine=field(.63,9.)
    body=field(2.,6.)
    slope=np.roll(fine,1,1)-np.roll(fine,-1,1)
    write('T_HairBody',np.dstack((.5+.11*locks+.12*body+.125*fine,
                                  .5+.17*slope,.5+.12*body-.143*fine)))


def iris_fibres():
    # Pigment spokes, the uneven collarette and branching scleral vessels
    # share the same two chart centres as the high-poly globes.
    from scipy.ndimage import map_coordinates
    rng=np.random.default_rng(1284)
    axis=(np.arange(2048,dtype=np.float32)+.5)/2048
    y,x=np.meshgrid(axis,axis,indexing='ij')
    right=x>y
    x=x-np.where(right,.708,.290)
    y=y-np.where(right,.297,.710)
    r=np.hypot(x,y)
    a=np.arctan2(y,x)/(2.*np.pi)
    def field(rings,slices,phase):
        noise=rng.normal(size=(rings,slices))
        return map_coordinates(noise,[r*4*rings,(a+phase)*slices],order=3,mode='grid-wrap')
    bend=.004*field(4,29,0.)
    radial=.5+.153*field(7,176,bend)+.112*field(13,392,bend)+.119*field(5,68,bend)
    collar=.059+.004*field(3,60,bend)+.002*field(4,149,bend)
    flecks=np.exp(-((r-collar)/.0048)**2)
    vessels=np.zeros_like(r)
    for i in range(2):
        paths=field(3+i,15+9*i,bend)
        vessel=np.exp(-(paths/(.039-.012*i))**2)
        vessels+=vessel*np.clip((r-.125)/.071,0.,1.)
    write('T_IrisFibre',np.dstack((radial,flecks,vessels)))


if __name__=='__main__':
    strands()
    undercoat()
    anatomy()
    iris_fibres()
