"""Build the individual balcony, arcade and terrace buildings along Meridian Bay."""

import json
import math
from pathlib import Path
import sys
from typing import NamedTuple

import bpy
from mathutils import Vector

sys.path.insert(0, str(Path(__file__).resolve().parent))
from meridian_skyline import bay_buildings


class Elevation(NamedTuple):
    power: float       # Horizontal superellipse, 2 is circular, higher is squarer.
    bow: float        # Bend the plan along the frontage.
    sweep: float      # Rotation of the penthouse relative to the lobby, degrees.
    retreat: float    # Terrace retreat towards the top.
    setbacks: int    # Number of discrete upper gardens, zero is a continuous taper.
    balcony: int     # One projecting slab every N storeys.
    fins: int        # External vertical blades around the perimeter.
    glass: str
    coping: str
    light: str
    crown: str


DESIGNS = {
    "marea":        Elevation(2.65, .29, 17,.23,0,1,0,"curtain_aqua","pearl","cove","sail"),
    "coralina":     Elevation(2.0,-.09,-13,.39,3,1,0,"curtain_bronze","shell","amber","garden"),
    "caleta":       Elevation(4.9, .22,  0,.49,4,1,0,"ribbon_white","pearl","cove","pergola"),
    "arcade":       Elevation(6.5,-.12,  0,.16,1,2,8,"curtain_bronze","stone_plain","amber","pergola"),
    "harbor-house": Elevation(3.7, .08,  4,.32,3,1,0,"curtain_green","shell","amber","garden"),
    "alameda":      Elevation(5.6, .02,  0,.21,2,3,9,"ribbon_white","pearl","cove","lantern"),
    "copper-quay":  Elevation(3.0, .02,-12,.18,0,4,12,"curtain_bronze","gold_trim","amber","lantern"),
    "veranda":      Elevation(6.2, .21,  0,.42,3,1,0,"stone_deco","shell","amber","pergola"),
    "sundial":      Elevation(2.3, .01, 19,.28,0,3,9,"curtain_silver","pearl","cove","sail"),
    "cascade":      Elevation(5.2,-.18,  0,.52,4,2,0,"curtain_dark","shell","rose","garden"),
    "civic-gardens":Elevation(4.2, .20, -5,.36,3,2,6,"curtain_green","pearl","amber","pergola"),
    "sirocco":      Elevation(2.1, .08,-23,.21,0,2,8,"curtain_aqua","steel","cove","sail"),
    "seaglass":     Elevation(3.2,-.16, 11,.25,0,2,5,"curtain_silver","pearl","cove","lantern"),
    "pavilion":     Elevation(6.6, .02,  0,.46,3,3,8,"curtain_bronze","shell","amber","pergola"),
    "palmera":      Elevation(2.7, .03, -4,.42,2,1,0,"ribbon_white","pearl","rose","garden"),
    "tideway":      Elevation(4.1,-.18,  5,.30,2,2,6,"curtain_green","shell","amber","lantern"),
}


class BuildingMesh:
    def __init__(self):
        self.vertices = []
        self.faces = []
        self.uvs = []
        self.indices = []
        self.materials = []

    def ring(self, points):
        indices = list(range(len(self.vertices), len(self.vertices)+len(points)))
        self.vertices.extend(points)
        return indices

    def face(self, face, material, uv=None):
        if material not in self.materials:
            self.materials.append(material)
        self.indices.append(self.materials.index(material))
        self.faces.append(face)
        self.uvs.append(uv or [(self.vertices[i][0]/6.,self.vertices[i][1]/6.) for i in face])

    def loft(self, bottom, top, material, cap="roof", *, bottom_cap=True, top_cap=True):
        lo, hi = self.ring(bottom), self.ring(top)
        u = 0.
        for i in range(len(lo)):
            j = (i+1)%len(lo)
            end = u+math.dist(bottom[i][:2],bottom[j][:2])/7.
            self.face((lo[i],lo[j],hi[j],hi[i]),material,
                      [(u,bottom[i][2]/3.48),(end,bottom[j][2]/3.48),
                       (end,top[j][2]/3.48),(u,top[i][2]/3.48)])
            u = end
        if bottom_cap:
            self.face(lo[::-1],cap)
        if top_cap:
            self.face(hi,cap)

    def block(self, x,y,z, width,depth,height, material, yaw=0.):
        c,s=math.cos(yaw),math.sin(yaw)
        base=[(x+dx*c-dy*s,y+dx*s+dy*c,z) for dx,dy in
              ((-width/2,-depth/2),(width/2,-depth/2),(width/2,depth/2),(-width/2,depth/2))]
        self.loft(base,[(px,py,pz+height) for px,py,pz in base],material,material)

    def export(self,name,path):
        data=bpy.data.meshes.new(name)
        data.from_pydata(self.vertices,[],self.faces)
        for material in self.materials:
            key="Sky_"+material.title()
            data.materials.append(bpy.data.materials.get(key) or bpy.data.materials.new(key))
        data.update()
        uv=data.uv_layers.new(name="Facade")
        for polygon,index,values in zip(data.polygons,self.indices,self.uvs):
            polygon.material_index=index
            for loop,point in zip(polygon.loop_indices,values):
                uv.data[loop].uv=point
        obj=bpy.data.objects.new(name,data)
        bpy.context.collection.objects.link(obj)
        bpy.context.view_layer.objects.active=obj
        obj.select_set(True)
        # FBX tangent export requires triangles for the terrace caps and pergolas.
        modifier=obj.modifiers.new("Tessellate terraces","TRIANGULATE")
        bpy.ops.object.modifier_apply(modifier=modifier.name)
        bpy.ops.export_scene.fbx(filepath=str(path),use_selection=True,object_types={"MESH"},
            axis_forward="-Y",axis_up="Z",apply_unit_scale=True,mesh_smooth_type="FACE",
            use_tspace=True,bake_anim=False)
        return {"animated":False,"materials":{"sky_"+k:{} for k in self.materials}}


def geometry(lot,style):
    _,_,_,width,depth,height,floors=lot
    mesh=BuildingMesh()
    sections=40
    def ring(z, t, scale, *, dx=0., dy=0., tip=0.):
        stepped=math.floor(t*(style.setbacks+1)) / max(1,style.setbacks) if style.setbacks else t
        setback=style.retreat*min(1.,stepped)
        angle=math.radians(style.sweep)*t
        ca,sa=math.cos(angle),math.sin(angle)
        points=[]
        for i in range(sections):
            a=i*math.tau/sections
            def axis(value):
                return math.copysign(abs(value)**(2./style.power),value) if abs(value)>1.e-8 else 0.
            x,y=axis(math.cos(a)),axis(math.sin(a))
            px=x*width*.46*(1.-setback)*scale
            py=(y*.84+style.bow*(1.-x*x))*depth*.50*(1.-.72*setback)*scale
            points.append((dx+px*ca-py*sa+setback*width*.17,dy+px*sa+py*ca,z+tip*(.5+.5*x)))
        return points

    podium=min(5.5,height*.15)
    crown_h=min(height*.15,5.8 if style.crown=="sail" else 4.2)
    top=height-crown_h
    step=(top-podium)/floors
    def slab(z,t,scale,thickness,material):
        mesh.loft(ring(z,t,scale),ring(z+thickness,t,scale),material,style.coping)

    mesh.loft(ring(0,0,.84),ring(podium,0,.84),"curtain_dark",top_cap=False)
    slab(.10,0,1.02,.36,style.coping)
    for px,py,_ in ring(0,0,.96)[::4]:
        mesh.block(px,py,.36,.52,.73,podium-.36,style.coping)
    slab(podium-.44,0,1.05,.44,style.coping)
    stepped_below=False
    for f in range(floors):
        t=f/floors
        next_t=(f+1)/floors
        z=podium+f*step
        # At a setback the lower floor keeps a level terrace and a vertical wall.
        end_t=t if style.setbacks else next_t
        has_slab=f%style.balcony==0 or f==floors-1
        stepped_above=bool(style.setbacks) and ring(0,end_t,1.)!=ring(0,next_t,1.)
        # Adjacent floors share their seam. Only an exposed terrace needs a cap.
        mesh.loft(ring(z,t,.88),ring(z+step,end_t,.88),style.glass,
                  bottom_cap=False,top_cap=stepped_above and not has_slab)
        if has_slab:
            ledge=z+step-.38
            slab(ledge,end_t,1.015,.38,style.coping)
            # A recessed dark railing above the pale fascia casts its own fine shadow.
            if style.balcony<=2 and f+1<floors:
                outer=ring(ledge+.38,end_t,.983)
                inner=ring(ledge+1.05,end_t,.983)
                for i in range(0,sections,2):
                    j=(i+1)%sections
                    a,b=outer[i],outer[j]
                    length=math.dist(a[:2],b[:2])
                    mesh.block((a[0]+b[0])*.5,(a[1]+b[1])*.5,a[2],length,.075,
                               inner[i][2]-a[2],"balustrade",math.atan2(b[1]-a[1],b[0]-a[0]))
        if style.fins:
            a,b=ring(z,t,.923),ring(z+step,end_t,.923)
            for blade in range(style.fins):
                k=blade*sections//style.fins
                def blade_ring(p):
                    return [(p[0]+xx,p[1]+yy,p[2]) for xx,yy in ((-.27,-.41),(.27,-.41),(.27,.41),(-.27,.41))]
                mesh.loft(blade_ring(a[k]),blade_ring(b[k]),style.coping,style.coping,
                          bottom_cap=f==0 or stepped_below,top_cap=f==floors-1 or stepped_above)
        stepped_below=stepped_above

    # Each crown has a street-readable profile. Cove lights sit on the physical cornice.
    if style.crown=="sail":
        mesh.loft(ring(top,1.,.74),ring(top+.48,1.,.64,tip=crown_h-.48),"curtain_silver",style.coping)
        mesh.loft(ring(top+.28,1.,.65,tip=crown_h-.49),ring(top+.47,1.,.65,tip=crown_h-.49),style.light,style.coping)
    elif style.crown=="pergola":
        mesh.block(0,0,top,width*.29,depth*.34,crown_h-.3,style.glass)
        for xx in (-.21,.21):
            for yy in (-.21,.21):
                mesh.block(xx*width,yy*depth,top,.47,.54,crown_h-.35,style.coping)
        for i in range(8):
            mesh.block((i-3.5)*width*.067,0,height-.32,.49,depth*.54,.32,style.coping)
    elif style.crown=="garden":
        slab(top,1.,.67,.37,style.coping)
        mesh.loft(ring(top+.36,1.,.54),ring(height-.32,1.,.42),style.glass,style.coping)
        slab(height-.32,1.,.49,.32,style.coping)
    else:
        mesh.loft(ring(top,1.,.58),ring(height-.38,1.,.48),"curtain_silver",style.coping)
        slab(height-.38,1.,.54,.38,style.coping)
    slab(top-.28,1.,1.022,.19,style.light)
    if style.crown in ("garden","pergola"):
        slab(podium-.26,0,1.055,.14,style.light)
    return mesh


def bake(layout,out):
    lots=bay_buildings(layout)
    if {lot[0][4:] for lot in lots.values()} != set(DESIGNS):
        raise ValueError("Every waterfront design must occupy exactly one lot")
    out.mkdir(parents=True,exist_ok=True)
    manifest={}
    for name,lot in lots.items():
        bpy.ops.wm.read_factory_settings(use_empty=True)
        bpy.context.scene.unit_settings.system="METRIC"
        mesh=geometry(lot,DESIGNS[lot[0][4:]])
        manifest[name]=mesh.export(name,out/(name+".fbx"))
    (out/"bay.json").write_text(json.dumps(manifest))


if __name__=="__main__":
    desktop=Path(__file__).resolve().parents[1]
    bake(json.loads((desktop/"Tools/data/MegaIslandLayout.json").read_text()),desktop/"Saved/MegaIsland")
