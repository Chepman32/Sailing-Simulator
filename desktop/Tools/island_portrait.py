"""Close-range sculpt in centimetres. MPFB axes: lateral, up, forward."""
import numpy as np
from island_cast import CAST, FACE_SHAPES

# Deltas on the fitted base (not absolute measurements). Cheek and jaw
# breadth, malar projection, chin, nasal bridge, tip, mouth width, lid lift.
# Keep the cast members distinct even when they share the same body frame.
PROFILES = {
    'Teo':  (.28,.05,.35,.08,-.24,-.67,.022,.152),
    'Mara': (.29,.19,.36,.15,-.28,-.38,.039,.118),
    'Luis': (.23,.02,.22,.07,-.24,-.34,.04,.101),
    'Hana': (.18,.18,.19,.15, .12, .09,.09,.096),
    'Noa':  (.22,.23,.26,.15,-.12,-.21,.06,.098),
    'Idris':(.29,.06,.28,.18,-.19,-.32,.01,.104),
    'Nico': (.09,.16,.17,.13,-.09,-.18,.03,.080),
    'Mei':  (.18,.09,.20,.14, .15, .07,.11,.123),
    'Ren':  (.32,.14,.23,.23, .14, .13,.07,.092),
    'Ada':  (.21,.17,.27,.10,-.18,-.37,.03,.108),
    'Ben':  (.11,.07,.16,.11,-.14,-.11,.02,.076),
    'Pia':  (.25,.04,.24,.14,-.05,-.21,.08,.113),
    'Kai':  (.20,.08,.15,.13, .12, .09,.04,.109),
    'Inez': (.21,.18,.32,.15,-.11,-.13,.09,.126),
    'Sol':  (.19,.15,.14,.17,-.27,-.28,.05,.077),
    'Elio': (.32,.23,.28,.12,-.11,-.17,.09,.093),
    'Lian': (.34,.12,.32,.17, .14, .09,.061,.17),
    'Jules':(.21,.10,.19,.16,-.19,-.24,.04,.080)
}


def ramp(x):
    u=np.clip(x,0.,1.)
    return u*u*(3.-2.*u)


def portrait(actor,points,eye,scale,delta):
    wide,jaw,cheek,chin,bridge,tip,mouth,lift=PROFILES[actor.name]
    male=actor.sex=='male'
    depth=actor.skin.split('_')[1]
    units=scale*100.
    # Landmarks on the shared MPFB topology, independent of atlas layout.
    origin=eye*[0,1,1]
    base=(points-origin)*units
    lid=base[6785]
    rim=base[6828]
    lip=base[474,1]
    apex=base[297,1]
    pupil=abs(lid[0])
    height=(lid[1]+rim[1])*.5
    sign=1 if CAST.index(actor)%2 else -1
    # Restrict the field to the face and oral cavity. Do not disturb
    # the reference skeleton or propagate the cheek field into the neck.
    ids=np.flatnonzero((base[:,1]>-15)&(base[:,1]<7.5)&(base[:,2]>-10.))
    def sculpt(xyz):
        sx,y,z=xyz.T
        x=abs(sx)
        side=np.tanh(sx*3.)
        def g(cx,cy,w,h):
            return np.exp(-((x-cx)/w)**2-((y-cy)/h)**2)
        front=ramp((z+4.8)/4.3)
        face=ramp((z+9.9)/5.)*ramp((y+15.)/4.)*ramp((7.5-y)/4.)
        # Build a rounded cheek plane across the zygoma, soften the hollow
        # under the eyes, and separate masseter volume from the chin pad.
        dx=side*(wide*g(6.7,-2.8,2.4,4.4)+jaw*g(4.8,lip-.6,2.,2.55))
        dz=cheek*g(3.96,-2.65,2.2,1.68)+.14*g(3.9,-4.95,2.5,2.3)
        dz-=.057*g(5.1,-5.7,1.47,1.75)
        dz+=chin*g(0,lip-2.8,2.5,1.17)-.056*g(0,lip-1.6,1.73,.42)
        dz-=.052*g(2.35+.37*(lip-y),lip+.65,.28,1.41)
        # Eye aperture, upper lid fold, lower tarsus and orbital rim.
        orbit=g(pupil,height,1.64,.98)
        upper=g(pupil,lid[1],1.22,.44)
        lower=g(pupil,rim[1],1.16,.41)
        # Expose the iris under a relaxed brow, preserving the canthi.
        dy=(lift+.044)*(upper-.31*lower)
        dx+=front*orbit*(x-pupil)*(.13 if depth=='asian' else .083)*side
        dy+=front*orbit*(x-pupil)*.048
        dz+=.105*upper+.067*lower-.077*g(pupil,lid[1]+.355,1.15,.135)
        dz-=.049*g(pupil+.19,rim[1]-.49,1.12,.17)
        dz+=.074*g(pupil+.32,rim[1]-.26,1.22,.26)
        dz-=.18*g(pupil,.95,1.64,.49)+.076*g(pupil+.13,1.45,1.98,.59)
        dz+=.105*g(pupil-.17,rim[1]-.49,1.55,.61)
        dy+=.076*g(pupil+.45,1.38,1.6,.59)
        # Nasion, dorsum, rounded tip and the paired alar cartilages.
        dz+=bridge*g(0,-1.,1.12,2.33)+tip*g(0,apex,1.53,1.39)
        dz+=.115*g(.34,apex+.11,.39,.42)+.130*g(1.34,apex-.32,.38,.48)
        dz-=.077*g(1.05,apex-.17,.235,.56)+.067*g(1.76,apex-.41,.19,.5)
        dx+=front*side*(.064*g(1.34,apex-.39,.51,.5)-.07*g(.82,apex+1.47,.62,1.52))
        dy+=.075*g(0,apex-.04,.88,.67)
        dz+=.079*g(.69,apex-.07,.82,.59)-.088*g(0,apex+.52,.35,.85)
        dz-=.089*g(.94,apex-.42,.29,.19)
        dx-=front*side*.084*g(1.34,apex-.3,.63,.54)
        if actor.name=='Teo':
            # Soften the keystone and round the transition into the alae.
            dx+=front*side*.084*g(.91,apex-.07,.77,.68)
            dz+=.105*g(.88,apex-.29,.54,.42)-.053*g(0,apex+.13,.45,.37)
            dy-=.065*g(0,apex-.22,.68,.59)
        # Keep both dental arches and the tongue inside the lips. The
        # broader maxillary correction also carries the original inner cage.
        dz-=dict(african=.66,caucasian=.155,asian=.09)[depth]*g(0,lip+.36,3.55,2.39)
        dx+=front*mouth*sx*g(0,lip,4.35,1.53)
        roll=g(0,lip+.42,1.56,.36)
        dz+=.103*roll+.12*g(0,lip-.49,1.71,.39)
        dz+=.07*g(.38,lip+1.14,.18,.53)-.061*g(0,lip+1.03,.22,.48)
        dy+=.058*g(.56,lip+.55,.32,.45)-.035*g(0,lip+.61,.3,.38)
        dz-=.079*g(2.52,lip+.07,.32,.4)
        dy+=.077*g(2.4,lip,.72,.56)
        # The central pads roll outward and tuck back at the commissures.
        # Close the resting gap a fraction without flattening the Cupid's bow.
        dy+=.092*g(.54,lip+.48,.53,.27)-.069*g(0,lip-.46,1.23,.26)
        dy-=.052*np.tanh((y-lip)*14.)*g(0,lip,2.1,.23)
        dz+=.084*g(.57,lip+.36,.59,.22)+.081*g(0,lip-.32,1.02,.29)
        dz-=.096*g(1.97,lip,.69,.36)+.047*g(0,lip-.89,1.47,.26)
        dx-=side*.134*g(4.79,lip-1.6,1.57,1.77)
        if actor.name in ('Lian','Teo'):
            dy+=(.13 if male else .22)*(y-lip)*g(0,lip,1.81,.9)
            dz+=.066*g(.53,lip+.36,.88,.33)
            dy+=.083*g(2.15,lip,.79,.69)
        if actor.name=='Mara':
            dy-=.13*(y-lip)*g(0,lip,2.38,1.15)+.15*g(0,lip-3.1,3.8,1.78)
        # Subtle bilateral variation. The mandibular taper is blended
        # continuously into the neck and shared by every facial target.
        dy+=sign*side*(.046*g(2.,lip,.77,.62)+.048*g(3.64,1.09,1.51,.61))
        dx+=sign*.038*g(0,apex,1.51,1.72)
        dz+=side*sign*.039*g(3.6,-2.56,1.69,2.4)
        dy+=(.34 if male else .145)*ramp((lip+.35-y)/3.35)*ramp((z+6.6)/4.2)
        return xyz+np.stack([dx,dy*front,dz*front],axis=1)*face[:,None]

    rest=sculpt(base[ids])
    for move in delta:
        if np.any(move[ids]):
            move[ids]=(sculpt(base[ids]+move[ids]*units)-rest)/units
    points[ids]=origin+rest/units
    # Blink targets were authored against a different lid height. Retain
    # a narrow overlap behind the waterline and share a little of the
    # closure with the lower lid. A signed differential drives the lag.
    current=(points-origin)*units
    blink=delta[FACE_SHAPES.index('Blink')]
    diff=delta[FACE_SHAPES.index('LidOffset')]
    span=(current[6785,1]-current[6828,1])
    factor=np.clip((span-.029)/max(.001,-units*blink[6785,1]),.6,1.2)
    x,y,z=current.T
    raise_lower=.076*np.exp(-((abs(x)-pupil)/1.22)**2-((y-rim[1])/.45)**2)*ramp((z-.32)/.91)
    for move,weight in ((blink,1.),(diff,np.sign(x))):
        move[:,1]=move[:,1]*factor+weight*raise_lower/units
    # Evaluate the signed lag against the finished blink. Applying an
    # inverted closure to the open lid before sculpting displaced one eye.
    diff[:]=blink*np.sign(x)[:,None]
    # Check both eyelid margins on the control cage before subdivision.
    # A full blink must seal, with less than 1 mm of vertical overlap.
    for top,bottom in ((6785,6828),(1,44)):
        gap=current[top,1]-current[bottom,1]
        closed=gap+(blink[top,1]-blink[bottom,1])*units
        if not (gap>0. and -.10<closed<=0.):
            raise ValueError(f'{actor.name} lid {top}: {gap*10:.2f} mm open, {closed*10:.2f} mm closed')
    # Recruit the lower lid, cheek and smile fold together, including on
    # the silent listener. The original targets only lifted the mouth.
    smile=delta[FACE_SHAPES.index('Smile')]
    cheek_pad=np.exp(-((abs(x)-3.64)/1.8)**2-((y+2.55)/1.73)**2)*ramp((z+1.4)/2.1)
    smile[:,1]+=(.193*cheek_pad+.52*raise_lower)/units
    smile[:,2]+=.119*cheek_pad/units
    lower_lid=delta[FACE_SHAPES.index('LowerLid')]
    lower_lid[:,1]=1.64*raise_lower/units
    lower_lid[:,2]=(.067*cheek_pad-.41*raise_lower)/units
    pad=np.exp(-((abs(x)-2.58)/.51)**2-((y-lip-.12)/.57)**2)*ramp((z+.39)/1.8)
    dimple=delta[FACE_SHAPES.index('Dimple')]
    dimple[:,2]=(.083*cheek_pad-.23*pad)/units
    dimple[:,0]=np.sign(x)*.13*pad/units
    dimple[:,1]=.088*pad/units
    jaw=delta[FACE_SHAPES.index('JawSide')]
    jaw[:,0]=.183*ramp((lip+.35-y)/1.31)*ramp((y+15.)/4.)*ramp((z+8.)/7.)/units


def cornea(globes,scale):
    # Rebuild the concave UV patch as the exposed optical surface. Anchor
    # its outer ring at the original limbus. The pigment depth is shaded
    # under the cap, not in the mesh normals.
    pos,uv,faces,_,_=globes
    cm=scale*100.
    lookup={i:t for f in faces for i,t in f}
    ids=np.array(list(lookup))
    coords=uv[list(lookup.values())]*[1,-1]+[0,1]
    pivot=np.where((coords[:,0]>coords[:,1])[:,None],[.708,.297],[.290,.710])
    r=np.linalg.norm(coords-pivot,axis=1)
    for sign in (-1,1):
        inside=np.sign(pos[ids,0])==sign
        ring=inside & (r>.091) & (r<.112)
        if ring.sum()<8:
            raise ValueError('Missing iris ring')
        # Preserve the finite tilt of the eyeball plane under perspective.
        centre=pos[ids[ring]].mean(0)
        plane=pos[ids[ring],:2]-centre[:2]
        slope=np.linalg.lstsq(plane,pos[ids[ring],2]-centre[2],rcond=None)[0]
        active=inside & (r<.146)
        v=ids[active]
        dist=np.linalg.norm(pos[v,:2]-centre[:2],axis=1)*cm
        bulge=(.183-.58*dist*dist)/cm
        z=centre[2]+(pos[v,:2]-centre[:2])@slope+bulge
        pos[v,2]+=ramp((.143-r[active])/.055)*(z-pos[v,2])
