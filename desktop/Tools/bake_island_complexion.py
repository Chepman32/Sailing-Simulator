"""Bake a separate 2K facial detail sheet per fitted head, at ~0.09 mm/texel.

The coordinate transform in import_island_cast.py is the inverse of this
landmark chart. Channels store tangent slopes, pigmentation and perfusion.
No light direction, iris, eyebrow, eyelash or hair colour is baked here.
"""
import json
import sys
import numpy as np
from scipy.ndimage import gaussian_filter, zoom
from island_cast import CAST, WORK
from bake_island_faces import write

SIZE=2048


def bake(actor):
    rng=np.random.default_rng(86429+CAST.index(actor)*103)
    profile=json.loads((WORK/(actor.name+'.json')).read_text())
    age=actor.age
    pupil=profile['eye'][0]
    nose,lip,lid=profile['face']
    axis=((np.arange(SIZE,dtype=np.float32)+.5)/SIZE-.5)*18.
    X=axis[None,:]
    x=np.abs(X)
    y=axis[:,None]+2.5
    def region(cx,cy,w,h):
        return np.exp(-((x-cx)/w)**2-((y-cy)/h)**2)
    def noise(n):
        seed=rng.standard_normal((n,n),dtype=np.float32)
        return zoom(seed,SIZE/n,order=1,grid_mode=True,mode='reflect')
    def grains(rate):
        a=rng.random((SIZE,SIZE),dtype=np.float32)
        return np.maximum(0.,1.-a/rate)

    cheek=region(pupil+.75,2.2,2.29,1.76)
    tzone=region(0,nose,1.42,1.46)+.75*region(0,-2.35,3.54,1.9)
    orbit=region(pupil,.02,1.73,1.06)
    red=region(0,lip,2.3,.77)
    around_eye=(x-pupil)/(pupil*.448)
    bow=(1.-np.minimum(1.,around_eye**2))**.61
    # Soft occlusion in the upper lid crease, and short interrupted folds
    # following the infraorbital rim. Leave the eyeball to its own shader.
    jitter=noise(175)
    brow=-.055*around_eye-lid*bow-.11
    fold=region(pupil,brow-.235+.023*jitter,1.32,.062)
    line=region(pupil,lid*bow+.298+.026*jitter,1.08,.044)
    groove=region(pupil+.21,.96-.11*around_eye+.017*jitter,1.24,.073)
    relief=-.44*fold-.215*line-.16*groove
    warmth=.5+.089*noise(17)+.068*noise(71)+.029*jitter
    warmth+=.213*cheek+.189*tzone+.226*orbit+.32*red
    pigment=.49-.175*fold-.088*line-.06*groove-.033*orbit+.041*noise(64)
    pigment-=.091*region(1.09,nose+.41,.59,.22)
    # A shallow, asymmetric fold follows the cheek pad from the nasal
    # wings to the corner of the mouth. The crease fades into a wider roll.
    height=np.clip((y-nose-.13)/(lip-nose+.6),0.,1.)
    ridge=1.48+1.23*np.sin(1.56*height)+.026*jitter+.058*np.sign(X)
    valley=region(ridge,nose+1.56,.092,1.34)
    pad=region(ridge+.28,nose+1.52,.38,1.47)
    relief+=(.31+.64*age)*(.36*pad-.51*valley)
    pigment-=(.054+.115*age)*valley
    warmth+=.065*valley-.052*pad
    # Pigment under the lower lid transitions gradually into the cheek.
    warmth+=.071*region(pupil+.1,lid*bow+.09,1.17,.16)
    pigment+=.047*region(pupil,lid*bow+.14,1.02,.105)
    # Primary pores have a raised elliptical margin. The fine grain is
    # continuous between them, including on the lips and around the eyes.
    pore=grains(.037)
    core=gaussian_filter(pore,(.88,.75))
    ring=gaussian_filter(pore,(1.76,1.41))
    strength=(.87+.34*cheek+.43*tzone)*(1.-.55*orbit)*(1.-.76*red)
    relief+=strength*(3.52*(ring-core)+.042*noise(1152)+.052*noise(514))
    pigment+=strength*(.071*noise(384)+.028*noise(1136)-.58*core)
    # Fine vertical lip furrows follow the arc of the vermilion.
    u=X*(1.+.034*(y-lip)**2)+.039*np.sin(6.*X+1.93*y)+.011*jitter
    furrow=(.24*np.cos(u*43.)+.48*np.cos(u*71.+.74)+.28*np.cos(u*63.+1.16))
    relief+=red*.148*furrow
    pigment+=red*.066*furrow
    # Fine wrinkles stop at the edge of the pad; no repeated stamp.
    for i in range(5):
        h=.24*i-.37
        path=h+.62*h*(x-pupil-1.3)+.08*np.sin(3.*X+i)+.022*jitter
        weight=(.13+.84*age)*region(pupil+1.92,path,.81,.032+.012*age)
        relief-=.55*weight
        pigment-=.18*weight
    for i in range(4):
        path=-2.43-.45*i+.069*np.sin(2.26*X+i*.2)+.016*jitter
        weight=age*region(.73,path,2.65,.046)
        pigment-=.11*weight
        relief-=.37*weight
    # Individually distributed lentigines, moles, and short beard follicles
    # change colour independently of the pore relief.
    for i in range(325):
        cx=rng.uniform(-6.,6.)
        cy=rng.normal(2.2,1.07) if i>17 else rng.uniform(-3.2,9.3)
        if abs(cx)<2. and cy>4.: continue
        r=rng.uniform(.016,.052) if i>5 else rng.uniform(.048,.09)
        j=round((cx+9.)*SIZE/18.)
        k=round((cy+6.5)*SIZE/18.)
        if not (32<j<SIZE-32 and 32<k<SIZE-32): continue
        cut=np.s_[k-31:k+32,j-31:j+32]
        dist=((X[:,j-31:j+32]-cx)/r)**2+((y[k-31:k+32]-cy)/(r*.81))**2
        spot=np.exp(-dist*(1.+.14*jitter[cut]))
        pigment[cut]-=spot*(.61 if i<6 else rng.uniform(.063,.31))
        warmth[cut]+=spot*.071
    if actor.sex=='male':
        hair=region(0,lip-1.14,2.27,.53)+region(1.2,lip+2.55,3.1,1.53)+region(4.5,lip+.45,1.61,2.15)
        dots=gaussian_filter(grains(.019),.78)*hair
        pigment-=dots*(1.73+age)
        relief+=dots*.51
    dy,dx=np.gradient(relief)
    write('T_Dermis_'+actor.name,np.dstack([.5-.99*dx,.5-.99*dy,pigment,warmth]))


if __name__=='__main__':
    for actor in CAST:
        if len(sys.argv)==1 or actor.name in sys.argv[1:]:
            bake(actor)
            print('Baked facial detail',actor.name,flush=True)
