"""Pack the clothing and cutout sections and bake tangent detail for skin."""
import sys
import numpy as np
from PIL import Image
from island_cast import CAST, SYSTEM, WORK, TILES


def rgb(code):
    return np.array(list(bytes.fromhex(code)), np.float32)


def knit(actor,grey):
    """Replace stock prints with a fine cotton knit and alternating Breton stripes."""
    if not (actor.sex=='female' or actor.suit in ('casualsuit04','casualsuit06')):
        return
    y,x=np.indices(grey.shape,dtype=np.float32)
    u=x/grey.shape[1]
    v=y/grey.shape[0]
    if actor.sex=='female':
        patch=(u-.791)**2+(v-.229)**2<.079**2
        across=np.where(u<.5,u,1-u)
        chest=(v<.40)&(u>.025)&(u<.970)
    elif actor.suit=='casualsuit06':
        patch=(v>.085)&(v<.23)
        across=v
        chest=v<.4
    else:
        patch=(u-.557)**2+(v-.164)**2<.067**2
        across=v
        chest=(v<.38)&(u<.72)
    if actor.suit!='sportsuit01':
        grey[patch]=np.median(grey[(v>.15)&(v<.25)&(u>.09)&(u<.14)])
    weave=np.random.default_rng(CAST.index(actor)).normal(1.,.026,grey.shape)
    grey*=weave
    if actor.name in ('Mara','Ren','Inez','Teo','Pia'):
        stripe=(across*24.)%1.
        grey[chest&(stripe<.26)]*=.63
        grey[chest&(stripe>.37)&(stripe<.42)]*=.77


def skin_detail():
    """Seamless, linear data. RG tangent slopes, B roughness, A scatter modulation."""
    rng=np.random.default_rng(413)
    size=(2048,2048)

    def blur(a,stride):
        for axis in (0,1):
            a=(np.roll(a,stride,axis)+2*a+np.roll(a,-stride,axis))*.25
        return a

    def field(steps):
        a=rng.standard_normal(size,dtype=np.float32)
        for i in range(steps):
            a=blur(a,2**i)
        return a/a.std()

    # Fine raised rims around irregular pits. Use wrapped derivatives so
    # the normal field tiles across the atlas without a lighting seam.
    pores=(rng.random(size,dtype=np.float32)<.038)*rng.uniform(.4,1.,size).astype(np.float32)
    core=blur(pores,1)
    rim=blur(blur(core,1),1)
    grain,oil,blood=field(1),field(4),field(6)
    height=5.*(rim-core)+grain*.045
    slope=[np.roll(height,1,i)-np.roll(height,-1,i) for i in (1,0)]
    finish=.51-.12*oil+.07*grain+.62*core
    scatter=.5+.13*blood-.45*core
    packed=np.dstack((.5+slope[0],.5+slope[1],finish,scatter))
    Image.fromarray((255*np.clip(packed,0,1)).round().astype('uint8')).save(WORK/'T_SkinDetail.png')


def bake(actor):
    skin = Image.open(next((SYSTEM/'skins'/actor.skin).glob('*.png'))).convert('RGB')
    skin.save(WORK/f'{actor.name}_Skin.png')
    # Preserve the measured albedo. High frequencies alone contribute to relief.
    luma = np.asarray(skin.convert('L'),np.float32)
    y,x = np.gradient(luma)
    slope = np.stack([-x,y],axis=-1)*.008
    z = np.ones_like(luma)
    normal = np.dstack((slope,z))
    normal /= np.linalg.norm(normal,axis=-1,keepdims=True)
    Image.fromarray((127.5+127.5*normal).round().astype('uint8')).save(WORK/f'{actor.name}_Dermis.png')
    atlas = Image.new('RGBA',(2048,2048),(32,24,20,0))
    relief = Image.new('RGB',atlas.size,(128,128,255))
    for part, key in actor.parts().items():
        folder = SYSTEM/key
        if part=='eyes':
            src=SYSTEM/f'eyes/materials/{actor.iris}_eye.png'
        else:
            src=next(folder.glob('*diffuse.png'),None) or next(folder.glob('*.png'))
        x,y,size = TILES[part]
        box=(x+4,y+4)
        dim=(size-8,)*2
        image=Image.open(src).convert('RGBA').resize(dim,Image.Resampling.LANCZOS)
        p=np.array(image)
        colors=p[:,:,:3].astype(np.float32)
        if part in ('hair','brows','suit'):
            grey=colors.mean(2)
            mask=p[:,:,3]>100
            # Shirts and trousers are tinted independently in the vertex stream.
            if part=='suit':
                knit(actor,grey)
                lum=grey/max(45.,np.percentile(grey[mask],80))
                colors=255*np.clip(lum**.67*.90,.05,1.)[:,:,None]*np.ones(3)
            else:
                lum=grey/max(20.,np.percentile(grey[mask],70))
                colors=rgb(actor.hair_tint)*np.clip(lum,.16,2.)[:,:,None]
        if part=='eyes':
            colors=colors*1.14
        ao=next(folder.glob('*_ao.png'),None)
        if ao:
            colors*=.55+.45*np.array(Image.open(ao).convert('L').resize(dim))[:,:,None]/255.
        p[:,:,:3]=np.clip(colors,0,255).astype('uint8')
        atlas.paste(Image.fromarray(p),box)
        src=next(folder.glob('*_normal.png'),None)
        if src:
            relief.paste(Image.open(src).convert('RGB').resize(dim),box)
    atlas.save(WORK/f'{actor.name}_Color.png')
    relief.save(WORK/f'{actor.name}_Normal.png')


if __name__=='__main__':
    skin_detail()
    if sys.argv[1:]==['--skin-detail']:
        sys.exit(0)
    for actor in CAST:
        if len(sys.argv)==1 or actor.name in sys.argv[1:]:
            bake(actor)
            print(actor.name,flush=True)
