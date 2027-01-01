"""Tileable cotton jersey and denim. RG yarn slope, B value, A roughness."""
import numpy as np
from scipy.ndimage import gaussian_filter
from bake_island_faces import write


def bake(denim):
    rng=np.random.default_rng(41333 if denim else 20113)
    size=1024
    tau=2.*np.pi
    y,x=(np.indices((size,size),dtype=np.float32)+.5)/size
    def noise(sigma):
        v=gaussian_filter(rng.normal(size=x.shape).astype('f'),sigma,mode='wrap')
        return v/v.std()
    lint=noise(.69)
    dye=noise(9.3)
    slub=noise((19.,1.16))
    warp=x+.00039*noise(7.)+.00008*lint
    weft=y+.00032*noise(9.)
    if denim:
        # A three-over-one twill. A diagonal row of light weft is visible
        # through indigo warp threads slightly below the worn ridges.
        a,b=warp*152.,weft*132.
        diagonal=(a+b)*.25
        seam=(.5+.5*np.cos(tau*diagonal))**3
        thread=np.cos(tau*a)*(1.-seam)+seam*np.cos(tau*b)
        height=.235*thread+.42*seam+.041*lint+.052*slub
        value=.40+.24*seam+.086*thread+.092*lint+.068*slub+.052*dye
        rough=.54-.175*seam+.067*lint
    else:
        # Stagger the legs of each knitted loop by half a course.
        a,b=warp*118.,weft*139.
        bias=.33*np.sin(tau*b)
        ribs=np.cos(tau*a)
        loop=np.cos(tau*(2.*a+bias*np.sin(tau*a)))
        crossover=.5+.5*np.cos(tau*b+1.6*ribs)
        height=.145*ribs+.113*loop+.198*crossover+.032*lint
        value=.45+.075*ribs+.057*loop+.11*crossover+.06*lint+.031*dye+.029*slub
        rough=.52-.14*loop+.039*lint
    def slope(axis):
        return .5+.57*(np.roll(height,1,axis)-np.roll(height,-1,axis))
    write('T_Twill' if denim else 'T_Jersey',np.dstack((slope(1),slope(0),value,rough)))


if __name__=='__main__':
    bake(False)
    bake(True)
