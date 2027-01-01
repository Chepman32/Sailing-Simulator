"""Model individual brow and lid hairs in MPFB space, following their fitted roots."""
import numpy as np
from mathutils.bvhtree import BVHTree


class Filaments:
    def __init__(self):
        self.vertices=[]
        self.uv=[]
        self.faces=[]
        self.moves=[]

    def add(self,path,side,radius,deltas,tone):
        # A tapered ribbon is authored at final resolution, not subdivided
        # along its width. All vertices follow the same follicle on the skin.
        offset=len(self.vertices)
        n=len(path)
        for i,p in enumerate(path):
            t=i/(n-1)
            half=radius*(1.-.91*t*t)
            for sign in (-1,1):
                self.vertices.append(p+side*half*sign)
                self.uv.append((tone+sign*.003,1.-t))
                self.moves.append(deltas[:,i] if deltas.ndim==3 else deltas)
            if i:
                j=offset+i*2
                self.faces.append((j-2,j-1,j+1,j))

    def result(self):
        return np.asarray(self.vertices),np.asarray(self.uv),self.faces,np.stack(self.moves,axis=1)


def lashes(guide,scale,rng):
    # The MPFB eyelashes01 fitting has two mirrored 125-vertex panels.
    # These are their lid margins, ordered from tear duct to outer corner.
    pos,_,_,_,delta=guide
    if len(pos)!=250:
        raise ValueError('Expected eyelash01 guide')
    hairs=Filaments()
    for mirror in (0,125):
        for upper,indices in ((True,[21,24,20,19,18,1,0,2,3,4,5,6,7]),
                              (False,[23,17,51,16,15,14,13,12,11,10,50,9])):
            ids=np.array(indices)+mirror
            arc=np.r_[0,np.cumsum(np.linalg.norm(np.diff(pos[ids],axis=0),axis=1))]
            arc/=arc[-1]
            count=114 if upper else 62
            for i in range(count):
                t=(i+rng.uniform(.06,.94))/count
                j=np.searchsorted(arc,t)
                w=(t-arc[j-1])/(arc[j]-arc[j-1])
                a,b=ids[j-1:j+1]
                root=pos[a]*(1-w)+pos[b]*w
                move=delta[:,a]*(1-w)+delta[:,b]*w
                direction=1. if upper else -1.
                fan=np.sign(root[0])*(.62*t-.19+rng.normal(0,.068))
                length=(.96 if upper else .51)*rng.uniform(.69,1.08)*(.32+.68*np.sin(2.8*t))
                u=np.linspace(0,1,5)
                curl=(.46 if upper else .43)*rng.uniform(.72,1.28)
                curve=np.array([fan*u,direction*(.09*u+curl*u*u),.88*u-.16*u*u]).T
                # Offset a fraction of a millimetre along the lash margin.
                curve[:,1]+=direction*rng.uniform(-.051,.023)
                curve[:,2]+=rng.uniform(-.028,.027)
                path=root+curve*(length/(scale*100))
                width=(.0076 if upper else .0057)*rng.uniform(.68,1.24)/(scale*100)
                offsets=np.repeat(move[:,None,:],len(u),axis=1)
                if upper:
                    # Follow the roll of the closing lid, including the
                    # differential channel for the independent blink.
                    bend=np.array([0.*u,-.72*u-.16*u*u,-.065*u]).T*(length/(scale*100))
                    offsets[0]+=bend
                    offsets[13]+=np.sign(root[0])*bend
                hairs.add(path,np.array([1.,-.6*fan*direction,0.]),width,offsets,rng.uniform(.1,.89))
    return hairs.result()


def brows(guide,points,faces,delta,scale,rng):
    # The guide varies with brow style. Project each hair onto the skin
    # itself, taking its shape-key deltas from the hit triangle.
    pos=guide[0]
    if len(pos)!=124:
        raise ValueError('Unexpected eyebrow guide')
    triangles=[(f[0][0],f[i][0],f[i+1][0]) for f in faces for i in range(1,len(f)-1)]
    surface=BVHTree.FromPolygons(points.tolist(),triangles,all_triangles=True)
    hairs=Filaments()
    for mirror in (0,62):
        bottom=pos[np.array([22,1,0,4,6,8,10,12,14,16,18,20])+mirror]
        top=pos[np.array([3,2,5,7,9,11,13,15,17,19,21,61])+mirror]
        arc=np.r_[0,np.cumsum(np.linalg.norm(np.diff(bottom,axis=0),axis=1))]
        arc/=arc[-1]
        for j in range(590):
            t=rng.uniform(.005,.93)
            i=np.searchsorted(arc,t)
            u=(t-arc[i-1])/(arc[i]-arc[i-1])
            low=(1-u)*bottom[i-1]+u*bottom[i]
            high=(1-u)*top[i-1]+u*top[i]
            depth=np.clip(rng.normal(.47,.237),.026,.96)
            v=low*(1.-depth)+high*depth
            # The original flat guide narrows to a hard line. Vary width
            # along the arch and raise the outer third off the tarsal fold.
            v[1]+=(.122+.101*np.sin(3.2*t)+(.31-.13*t)*(depth-.5))/(scale*100.)
            hit,normal,face,_=surface.ray_cast(v+[0.,0.,.75],(0.,0.,-1.),1.8)
            if hit is None: hit,normal,face,_=surface.find_nearest(v)
            ids=triangles[face]
            tri=points[list(ids)]
            ab,ac=tri[1:]-tri[0]
            bc=np.linalg.lstsq(np.stack([ab,ac],axis=1),np.array(hit)-tri[0],rcond=None)[0]
            move=delta[:,ids,:]
            move=np.einsum('ijk,j->ik',move,[1.-bc.sum(),*bc])
            n=np.array(normal)
            if n[2]<0: n=-n
            across=bottom[i]-bottom[i-1]
            across/=np.linalg.norm(across)
            rise=np.array([0.,1.,0.])
            d=across*(.32+.75*np.sin(1.7*t))+rise*(.79-1.09*depth-.24*t+rng.normal(0,.16))
            d-=n*np.dot(d,n)
            d/=max(1.e-6,np.linalg.norm(d))
            side=np.cross(n,d)
            length=rng.uniform(.34,.68)*(1.-.36*t)
            q=np.linspace(0.,1.,4)[:,None]
            strand=q*d*length+rise*(.12*q*(1.-q)) + n*(.036+.052*np.sin(q*np.pi)-.016*q)
            path=np.asarray(hit)+strand/(scale*100.)
            hairs.add(path,side,rng.uniform(.0058,.0104)/(scale*100.),move,rng.uniform(.08,.92))
    return hairs.result()


def bind_fibres(mesh,morphs,fibres,head,offset,scale,tiles,to_blender):
    """Append ribbons once, leaving the subdivided body and shape order intact."""
    import bmesh
    bm=bmesh.new()
    bm.from_mesh(mesh)
    group=bm.verts.layers.deform.active
    tex=bm.loops.layers.uv.active
    paint=bm.loops.layers.color['Dye']
    layers=[np.asarray(morphs)]
    for key,(points,uv,faces,delta) in fibres.items():
        x,y,size=tiles[key]
        coords=(uv*(size-8)+[x+4,2048-y-size+4])/2048.
        positions=to_blender((points-offset)*scale)
        vertices=[]
        for p in positions:
            v=bm.verts.new(p)
            v[group][head]=1.
            vertices.append(v)
        for indices in faces:
            f=bm.faces.new([vertices[i] for i in indices])
            f.material_index=2
            f.smooth=True
            for loop,i in zip(f.loops,indices):
                loop[tex].uv=coords[i]
                loop[paint]=(1.,1.,1.,1.)
        targets=positions[None]+to_blender(delta*scale)
        layers.append(targets.astype(np.float32).reshape(len(morphs),-1))
    bm.to_mesh(mesh)
    bm.free()
    mesh.update()
    result=np.concatenate(layers,axis=1)
    if result.shape[1]!=len(mesh.vertices)*3:
        raise ValueError('Fibre vertex order changed')
    return result
