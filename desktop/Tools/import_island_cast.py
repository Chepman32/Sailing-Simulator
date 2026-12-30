"""Build the two shared skeletons and the resident skeletal meshes in Unreal."""
import json
import os
from pathlib import Path
import sys
import unreal as u

sys.path.insert(0,str(Path(__file__).resolve().parent))
import coastal_materials as mat
import world_surfaces as surfaces
from import_meridian_people import (asset_task, import_human_mesh, import_texture, reference_pose,
                                    save, LIB, TOOLS, EDIT, MESHEditor, PROP)
from island_cast import CAST, WORK, FACE_SHAPES, FACE_TEXTURES, LINEAR_MAPS

ROOT='/Game/MegaIsland/People/Island'


def import_detail():
    folder=ROOT+'/Textures'
    for name,file in FACE_TEXTURES.items():
        task=asset_task(file,folder,name)
        TOOLS.import_asset_tasks([task])
        if not task.get_objects():
            raise RuntimeError(f'Missing source for {name}: {file}')
        detail=LIB.load_asset(folder+'/'+name)
        detail.set_editor_property('srgb',name not in LINEAR_MAPS)
        detail.set_editor_property('compression_settings',u.TextureCompressionSettings.TC_BC7)
        detail.set_editor_property('lod_group',u.TextureGroup.TEXTUREGROUP_CHARACTER)
        save(detail)


def sample(material,name,coords):
    kind='roughness' if name in LINEAR_MAPS else 'color'
    tex=LIB.load_asset(ROOT+'/Textures/'+name)
    if not tex:
        raise RuntimeError(f'No resident texture {name}')
    node=mat.texture_nodes(material,{kind:tex})[kind]
    mat.link(coords,node,'UVs')
    return node


def eyes_and_mouth(material,actor,uv,dye,color,normal,view):
    # The opaque slot packs body cloth and the small, wet surfaces of the
    # head. The vertex alpha identifies the globes even across UV charts.
    light=mat.expression(material,u.MaterialExpressionSkyAtmosphereLightIlluminanceOnGround)
    gloss=(dye,'A')
    iris_uv=mat.shader(material,"""
        float2 p=(UV*2048.-float2(772,1284))/504.;
        float2 pivot=p.x>p.y ? float2(.708,.297) : float2(.290,.710);
        float2 q=p-pivot;
        float cap=1.-smoothstep(.085,.136,length(q));
        // Recessed pigment seen through the corneal bulge. Keep the
        // source limbus fixed while the pupil contracts in daylight.
        q-=.023*ViewDir.xy*cap;
        float r=max(length(q),.00001);
        float pupil=lerp(.057,.029,smoothstep(0.,26000.,Sun.g));
        float radial=r<pupil ? .037*r/pupil : .037+(r-pupil)*.079/(.116-pupil);
        return pivot+q*lerp(1.,radial/r,cap);
        """,dict(UV=uv,ViewDir=view,Sun=light),mat.OUTPUT.CMOT_FLOAT2)
    iris=sample(material,'T_Iris_'+actor.iris,iris_uv)
    oral_uv=mat.shader(material,"""
        float2 p=UV*2048.;
        return (p-float2(p.x>1664.?1668.:1284.,1284.))/376.;
        """,dict(UV=uv),mat.OUTPUT.CMOT_FLOAT2)
    teeth=sample(material,'T_Enamel',oral_uv)
    tongue=sample(material,'T_Tongue',oral_uv)
    color=mat.shader(material,"""
        if(Gloss>.55) {
            if(min(UV.x,UV.y)<.625) return RGB*Tint;
            return UV.x<.8125 ? Teeth*float3(.92,.86,.81) : Tongue*float3(.63,.42,.42);
        }
        float2 q=P-(P.x>P.y ? float2(.708,.297) : float2(.290,.710));
        float r=length(q);
        float pigment=1.-smoothstep(.107,.124,r);
        float ring=exp(-pow(abs(r-.108)*113.,2.));
        float lid=lerp(.47,1.01,smoothstep(-.068,.046,q.y))*(1.-.49*smoothstep(.153,.25,r));
        float luma=dot(Eye,float3(.28,.62,.1));
        float3 iris=lerp(Eye,luma.xxx,.53)*float3(1.,1.14,1.08);
        float inner=smoothstep(.032,.05,r)*(1.-smoothstep(.05,.085,r));
        iris*=1.52+inner*float3(.65,.39,.09);
        iris*=.18+.82*smoothstep(.03,.043,r);
        float3 white=Eye*float3(.88,.81,.76);
        return saturate(lerp(white,iris,pigment)*lid*(1.-.45*ring));
        """,dict(RGB=color,Tint=dye,Gloss=gloss,UV=uv,Eye=iris,P=iris_uv,Teeth=teeth,Tongue=tongue),
        mat.OUTPUT.CMOT_FLOAT3)
    normal=mat.shader(material,"""
        float2 p=(UV*2048.-float2(772,1284))/504.;
        p-=p.x>p.y ? float2(.708,.297) : float2(.290,.710);
        // The iris mesh dips about 1.6 mm at its centre. Counter its
        // inward slope, then add a convex cornea that meets the sclera.
        float r=length(p);
        float tilt=(.33*smoothstep(.002,.036,r)+6.35*r)*(1.-smoothstep(.065,.147,r));
        float3 wet=normalize(float3(p*(tilt/max(r,.0001)),1.));
        return Gloss<.55 ? wet : (min(UV.x,UV.y)>.625 ? float3(0,0,1) : Base);
        """,dict(Base=normal,UV=uv,Gloss=gloss),mat.OUTPUT.CMOT_FLOAT3)
    # A sky reflection supplements the direct-light GGX lobe at subpixel
    # roughness. The lobe follows the world-space reflected view, solar
    # azimuth and actual ground illuminance. It disappears at night.
    catch=mat.shader(material,"""
        if(Gloss>.55) return float3(0,0,0);
        float3 ray=normalize(R);
        float3 sky=normalize(float3(SunDir.xy,.24));
        float sunArc=saturate(dot(ray,sky));
        float lobe=pow(sunArc,191.);
        float arc=smoothstep(.03,.24,ray.z)*(1.-smoothstep(.31,.59,ray.z));
        float side=dot(normalize(ray.xy+1e-6),sky.xy);
        float skyBand=arc*(.26+.74*pow(saturate(side*.5+.5),3.));
        return float3(.82,.93,1.)*Sun.g*(.17*lobe+.0023*skyBand);
        """,dict(Gloss=gloss,R=mat.expression(material,u.MaterialExpressionReflectionVectorWS),
                 SunDir=mat.expression(material,u.MaterialExpressionSkyAtmosphereLightDirection),Sun=light),
        mat.OUTPUT.CMOT_FLOAT3)
    mat.assign(catch,PROP.MP_EMISSIVE_COLOR)
    rough=mat.shader(material,'return Gloss<.55 ? .074 : (min(UV.x,UV.y)>.625 ? .25 : .78);',
                     dict(Gloss=gloss,UV=uv),mat.OUTPUT.CMOT_FLOAT1)
    mat.assign(rough,PROP.MP_ROUGHNESS)
    specular=mat.shader(material,'return Gloss<.55 ? .42 : .28;',dict(Gloss=gloss),mat.OUTPUT.CMOT_FLOAT1)
    return color,normal,specular


def complexion(material,actor,uv,masks,color,normal,view):
    # Sample independently at pore and follicle scale. Both frequencies
    # retain derivative-based mip selection while the resident moves.
    zones=sample(material,'T_FaceZones',uv)
    def detail(scale):
        tiled=mat.shader(material,'return UV*Scale+Shift;',
                         dict(UV=uv,Scale=mat.number(material,scale),
                              Shift=mat.number(material,CAST.index(actor)*.137)),mat.OUTPUT.CMOT_FLOAT2)
        return sample(material,'T_SkinDetail',tiled)
    pores=detail(1.25)
    grain=detail(3.2)
    stubble=(.47+.42*actor.age) if actor.sex=='male' else 0.
    specular=mat.shader(material,'return .29+.12*Mask.g+.092*Oil;',
                        dict(Mask=masks,Oil=(zones,'A')),mat.OUTPUT.CMOT_FLOAT1)
    scatter=mat.shader(material,"return saturate(.38+.45*Mask.r+.13*Zones.g+.16*Blood-.13*Zones.b);",
                       dict(Mask=masks,Zones=zones,Blood=(pores,'A')),mat.OUTPUT.CMOT_FLOAT1)
    mat.assign(scatter,PROP.MP_OPACITY)
    normal=mat.shader(material,"""
        float2 relief=(Detail.xy-.5)*(.15+.11*Age)+(Fine.xy-.5)*.185;
        float2 slope=Base.xy*(1.32+.36*Age)+relief*(1.-.46*Mask.g);
        return normalize(float3(slope,Base.z));
        """,dict(Base=normal,Detail=pores,Fine=grain,Mask=masks,Age=mat.number(material,actor.age)),
        mat.OUTPUT.CMOT_FLOAT3)
    color=mat.shader(material,"""
        float3 warm=RGB*float3(.94,.89,.86);
        float fuzz=.16*pow(1.-saturate(ViewDir.z),3.6)*(1.-Mask.g);
        float flush=saturate(.6*Mask.r+Zones.g+.88*(Blood-.5));
        warm*=lerp(float3(1.,1.,1.),float3(1.11,.81,.75),flush);
        warm*=1.-Zones.b*float3(.29,.37,.31);
        float spots=smoothstep(.665,.91,Detail.z)*(1.-smoothstep(.24,.57,Blood));
        float whiskers=Beard*Zones.r*(1.-Mask.g);
        warm*=1.-whiskers*float3(.27,.18,.13);
        float pigment=(.28*Zones.g+.65*whiskers+.14)*spots;
        float variation=.19*(Detail.z-.5)+.075*(Fine.z-.5)+.145*(.5-Blood);
        return saturate(warm*(1.-variation+fuzz-.13*Mask.b-pigment));
        """,dict(RGB=color,Detail=pores,Fine=grain,Mask=masks,ViewDir=view,Blood=(pores,'A'),
                 Zones=zones,Beard=mat.number(material,stubble)),mat.OUTPUT.CMOT_FLOAT3)
    rough=mat.shader(material,"""
        return clamp(.53+.28*(Detail.z-.5)+.10*(Fine.z-.5)-.155*Mask.g-.107*Oil+.065*Shadow,
                     .275,.71);
        """,dict(Detail=pores,Fine=grain,Mask=masks,Oil=(zones,'A'),Shadow=(zones,'B')),mat.OUTPUT.CMOT_FLOAT1)
    mat.assign(rough,PROP.MP_ROUGHNESS)
    return color,normal,specular


def hairstyle(material,actor,uv,dye,color,normal):
    # Card root and tip UVs address eight clumps. The original hairstyle
    # underneath keeps its silhouette and gets finer breakup on the same pass.
    locks=mat.shader(material,'return step(.375,UV.x)*(1.-step(.5,UV.x))*step(.875,UV.y);',
                     dict(UV=uv),mat.OUTPUT.CMOT_FLOAT1)
    rest=mat.expression(material,u.MaterialExpressionVertexInterpolator)
    mat.link(mat.expression(material,u.MaterialExpressionPreSkinnedPosition),rest,"")
    coords=mat.shader(material,"""
        float2 tuft=(UV*2048.-float2(772,1796))/248.;
        // Comb the underlayer in head space, independent of atlas seams.
        float3 p=Rest-Centre;
        float a=atan2(p.x,p.y+.0001);
        // Offset the parting, then curve the fringe into the temples.
        float arc=atan2(p.z,max(.1,length(p.xy)));
        float comb=arc*(.26+Bob*.96*saturate(cos(a)));
        float u=(a-comb)*(9./6.2831853)+.008*sin(.61*p.z+a*3.);
        return lerp(float2(u,arc*.9),tuft,Lock);
        """,dict(UV=uv,Lock=locks,Rest=rest,
                 Centre=mat.number(material,(0.,4.,156.) if actor.sex=='female' else (0.,5.6,168.)),
                 Bob=mat.number(material,float(actor.hair.startswith('bob')))),mat.OUTPUT.CMOT_FLOAT2)
    cards=sample(material,'T_HairStrands',coords)
    base=sample(material,'T_HairBody',coords)
    strand=mat.shader(material,'return lerp(Body,Tuft,Lock);',
                      dict(Body=base,Tuft=cards,Lock=locks),mat.OUTPUT.CMOT_FLOAT3)
    lash_uv=mat.shader(material,'return (UV*2048.-float2(1796,772))/248.;',
                       dict(UV=uv),mat.OUTPUT.CMOT_FLOAT2)
    lashes=sample(material,'T_Lashes',lash_uv)
    coverage=mat.shader(material,"""
        float isLash=step(.875,UV.x);
        float isBrow=step(.625,UV.x)-isLash;
        return isLash>.5 ? Lashes-.13 : lerp(Alpha-.06*isBrow,Coverage,Lock);
        """,dict(UV=uv,Lock=locks,Alpha=(color,'A'),Coverage=(cards,'A'),Lashes=(lashes,'A')),mat.OUTPUT.CMOT_FLOAT1)
    mat.assign(coverage,PROP.MP_OPACITY_MASK)
    color=mat.shader(material,"""
        float3 mass=lerp(RGB,BaseTint,.81)*(.18+.64*Fibre.r);
        // FBX carries the card colour as sRGB vertex bytes.
        float3 lockColour=pow(saturate(Tint),2.2)*(.16+.96*Fibre.r);
        if(UV.x>=.875) return float3(.021,.012,.008);
        if(UV.x>=.625) return min(RGB,BaseTint)*.54+.12*BaseTint+float3(.013,.007,.004);
        return saturate(lerp(mass,lockColour,Lock));
        """,dict(RGB=color,UV=uv,Tint=dye,Fibre=strand,Lock=locks,
                 BaseTint=mat.number(material,tuple((c/255.)**2.2 for c in bytes.fromhex(actor.hair_tint)))),mat.OUTPUT.CMOT_FLOAT3)
    normal=mat.shader(material,"""
        if(UV.x>=.625) return float3(0,0,1);
        float3 n=lerp(Base,float3(0,0,1),Lock);
        n.x+=(Fibre.g-.5)*lerp(.54,1.56,Lock);
        return normalize(n);
        """,dict(Base=normal,Fibre=strand,UV=uv,Lock=locks),mat.OUTPUT.CMOT_FLOAT3)
    rough=mat.shader(material,"""
        return UV.x>=.625 ? .75 : lerp(.62,.49,Lock)+.19*(Fibre.b-.5);
        """,dict(Fibre=strand,UV=uv,Lock=locks),mat.OUTPUT.CMOT_FLOAT1)
    mat.assign(rough,PROP.MP_ROUGHNESS)
    mat.assign(mat.shader(material,'return -.69*Lock;',dict(Lock=locks),mat.OUTPUT.CMOT_FLOAT1),PROP.MP_ANISOTROPY)
    specular=mat.shader(material,'return UV.x<.625 ? .095+.061*Lock : .063;',
                        dict(UV=uv,Lock=locks),mat.OUTPUT.CMOT_FLOAT1)
    return color,normal,specular


def finish(name,section,maps):
    folder=ROOT+'/Materials'
    label=f'M_{name}_{section}'
    path=folder+'/'+label
    if LIB.does_asset_exist(path):
        material=LIB.load_asset(path)
        EDIT.delete_all_material_expressions(material)
    else:
        material=TOOLS.create_asset(label,folder,u.Material,u.MaterialFactoryNew())
    skin=section=='Skin'
    hair=section=='Hair'
    material.set_editor_property('two_sided',not skin)
    if skin:
        material.set_editor_property('shading_model',mat.MAT.MSM_SUBSURFACE_PROFILE)

    if hair:
        material.set_editor_property('blend_mode',u.BlendMode.BLEND_MASKED)
        material.set_editor_property('opacity_mask_clip_value',.29)
    nodes=mat.texture_nodes(material,dict(color=maps['Skin' if skin else 'Color'],
                                          normal=maps['Dermis' if skin else 'Normal']))
    color=nodes['color']
    normal=nodes['normal']
    uv=mat.expression(material,u.MaterialExpressionTextureCoordinate)
    actor=next(r for r in CAST if r.name==name)
    dye=mat.expression(material,u.MaterialExpressionVertexColor)
    if hair:
        color,normal,specular=hairstyle(material,actor,uv,dye,color,normal)
    else:
        view=surfaces.vector_space(material,mat.expression(material,u.MaterialExpressionCameraVectorWS),False)
        shade=complexion if skin else eyes_and_mouth
        color,normal,specular=shade(material,actor,uv,dye,color,normal,view)
    mat.assign(color,PROP.MP_BASE_COLOR)
    mat.assign(normal,PROP.MP_NORMAL)
    mat.assign(specular,PROP.MP_SPECULAR)
    for usage in (u.MaterialUsage.MATUSAGE_SKELETAL_MESH,u.MaterialUsage.MATUSAGE_MORPH_TARGETS):
        EDIT.set_base_material_usage(material,usage)
    EDIT.recompile_material(material)
    save(material)
    return material


def build(actor):
    name=actor.name
    target='SK_'+name
    path=f'{ROOT}/SK_{actor.frame}_Skeleton'
    skeleton=LIB.load_asset(path) if LIB.does_asset_exist(path) else None
    mesh=import_human_mesh(WORK/(name+'.fbx'),ROOT,target,skeleton,morphs=True)
    if mesh.skeleton.get_path_name().split('.')[0]!=path:
        raise ValueError(f'Unexpected skeleton on {name}: {mesh.skeleton}')
    keys=[str(k.get_name()) for k in mesh.get_editor_property('morph_targets')]
    u.log(f'Island {name} morph targets {keys}')
    if set(keys)!=set(FACE_SHAPES):
        raise ValueError(name)
    geometry_only=os.environ.get('ISLAND_GEOMETRY_ONLY')=='1'
    maps={} if geometry_only else {k:LIB.load_asset(f'{ROOT}/Textures/{name}_{k}') if os.environ.get('ISLAND_REUSE_MAPS') else import_texture(name,k,WORK,ROOT) for k in ('Color','Normal','Skin','Dermis')}
    slots=mesh.get_editor_property('materials')
    if len(slots)!=3:
        raise ValueError(f'Invalid material count on {name}')
    changed=False
    for i,slot in enumerate(slots):
        section=str(slot.get_editor_property('imported_material_slot_name'))
        if section not in ('Skin','Cloth','Hair'):
            raise ValueError(section)
        surface=LIB.load_asset(f'{ROOT}/Materials/M_{name}_{section}') if geometry_only else finish(name,section,maps)
        if not surface:
            raise ValueError(f'Missing {name} {section} material')
        if slot.get_editor_property('material_interface')!=surface:
            slot.set_editor_property('material_interface',surface)
            slots[i]=slot
            changed=True
    if changed:
        mesh.set_editor_property('materials',slots)
    # FBX reimport already rebuilds all generated LODs from the new LOD0.
    if MESHEditor.get_lod_count(mesh)!=4 and not MESHEditor.regenerate_lod(mesh,4):
        raise ValueError(f'Missing LODs on {name}')
    counts=[MESHEditor.get_num_verts(mesh,i) for i in range(4)]
    u.log(f'Island {name} vertices {counts}')
    if not all(a>b>0 for a,b in zip(counts,counts[1:])):
        raise ValueError(f'Invalid reduction on {name}: {counts}')
    body=mesh.get_editor_property('physics_asset')
    if mesh.get_editor_property('shadow_physics_asset')!=body:
        mesh.set_editor_property('shadow_physics_asset',body)
    if not skeleton:
        save(body)
    if not skeleton:
        save(mesh.skeleton)
    save(mesh)
    u.log(f'ISLAND CAST SAVED {name}')
    return mesh.skeleton


if __name__=='__main__':
    u.SystemLibrary.execute_console_command(None,'Interchange.FeatureFlags.Import.FBX 0')
    if os.environ.get('ISLAND_GEOMETRY_ONLY')!='1':
        import_detail()
    parents=json.loads((WORK/'parents.json').read_text())
    selected=os.environ.get('ISLAND_PEOPLE','').split(',')
    poses=WORK/'rigs.json'
    rigs=json.loads(poses.read_text()) if poses.exists() else {}
    for actor in CAST:
        if selected!=[''] and actor.name not in selected:
            continue
        if os.environ.get('ISLAND_FINISHES_ONLY')=='1':
            maps={k:LIB.load_asset(f'{ROOT}/Textures/{actor.name}_{k}') for k in ('Color','Normal','Skin','Dermis')}
            for section in ('Skin','Cloth','Hair'):
                finish(actor.name,section,maps)
            continue
        skeleton=build(actor)
        if actor.frame==actor.name:
            rigs[actor.frame]=reference_pose(skeleton,parents,actor.name)
            poses.write_text(json.dumps(rigs,indent=2))
