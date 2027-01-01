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
STRIPES=('Mara','Ren','Inez','Teo','Pia')


def import_detail():
    folder=ROOT+'/Textures'
    selected=os.environ.get('ISLAND_PEOPLE','').split(',')
    for name,file in FACE_TEXTURES.items():
        if name.startswith('T_Dermis_') and selected!=[''] and name[9:] not in selected:
            continue
        refresh=name.startswith('T_Dermis_') and os.environ.get('ISLAND_REFRESH_COMPLEXION')=='1'
        if not refresh and os.environ.get('ISLAND_REUSE_MAPS') and LIB.does_asset_exist(folder+'/'+name):
            continue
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
    # Garment alpha encodes yarn type and proximity to a cut edge. The
    # cloth UV islands are preserved through skinning, including on sleeves.
    rest=mat.expression(material,u.MaterialExpressionVertexInterpolator)
    mat.link(mat.expression(material,u.MaterialExpressionPreSkinnedPosition),rest,"")
    loom=mat.shader(material,"return UV*13.4;",dict(UV=uv),mat.OUTPUT.CMOT_FLOAT2)
    jersey=sample(material,'T_Jersey',loom)
    twill=sample(material,'T_Twill',loom)
    weave=mat.shader(material,"return lerp(Denim,Cotton,step(.82,Grade));",
                     dict(Denim=twill,Cotton=jersey,Grade=gloss),mat.OUTPUT.CMOT_FLOAT3)
    # Compression at the belt and behind the knee is in centimetres.
    # Return the wide fold, local pucker and boundary binding separately.
    seams=mat.shader(material,"""
        float x=Rest.x, y=Rest.z-Waist;
        float z=Rest.y;
        float shirt=step(.82,Grade);
        float hem=saturate((.74+.24*shirt-Grade)*8.06);
        float h=y+.018*x*x+.79*sin(.37*x+Phase)+.48*cos(.37*z+.21*x);
        float belt=exp(-pow(abs(y-11.)/10.6,2.))*saturate((20.-abs(x))*.24);
        float hip=exp(-pow(abs(y+8.)/6.5,2.))*saturate(.22*z);
        float knees=exp(-pow(abs(y+Waist*.50)/6.,2.));
        float diagonal=1.61*y+.71*abs(x)+.27*z+Phase;
        float knit=belt*(.67*sin(h*1.52)+.29*sin(2.24*h+.32*x));
        float denim=(hip+.72*knees)*sin(diagonal);
        return float3(lerp(denim,knit,shirt),h,hem);
        """,dict(Rest=rest,Grade=gloss,Waist=mat.number(material,97. if actor.sex=='male' else 87.6),
                 Phase=mat.number(material,.87*CAST.index(actor))),mat.OUTPUT.CMOT_FLOAT3)
    color=mat.shader(material,"""
        if(max(UV.x,UV.y)>.625) return RGB;
        float shirt=step(.82,Grade);
        float h=(Rest.z+.85+S.x*.42+.16*cos(.23*Rest.x+.37*Rest.y))/9.3;
        float w=clamp(fwidth(h)*.51,.006,.37);
        float band=1.-smoothstep(.187-w,.187+w,abs(frac(h)-.5));
        float stripe=1.-smoothstep(.018-w,.018+w,abs(frac(h+.242)-.5));
        float seams=1.-.29*S.z+.12*exp(-pow(abs(S.z-.28)*9.,2.));
        float stitch=Rest.x*2.65+Rest.y*1.64+Rest.z*1.23;
        float thread=smoothstep(.15,.43,abs(frac(stitch)-.5))*(1.-smoothstep(.21,.6,fwidth(stitch)));
        seams+=.31*thread*exp(-pow(abs(S.z-.56)*10.,2.));
        float wear=saturate(.68*S.z+.19*S.x);
        float3 yarn=lerp(RGB,lerp(float3(.64,.74,.81),float3(.88,.81,.74),shirt),(.22-.16*shirt)*wear);
        float nap=pow(1.-saturate(V.z),3.);
        return saturate(yarn*seams*(1.+.129*S.x+.87*(W.z-.5)+.195*nap)
                *(1.-shirt*Striped*(.395*band+.17*stripe)));
        """,dict(RGB=color,UV=uv,Rest=rest,S=seams,W=weave,Grade=gloss,V=view,
                 Striped=mat.number(material,float(actor.name in STRIPES))),mat.OUTPUT.CMOT_FLOAT3)
    normal=mat.shader(material,"""
        if(max(UV.x,UV.y)>.625) return Base;
        float2 relief=(Yarn.xy-.5)*lerp(.54,.43,step(.82,Grade));
        float2 wrinkle=float2(.048*S.x,.138*S.x+.097*sin(S.z*10.));
        return normalize(float3(Base.xy+relief+wrinkle,Base.z));
        """,dict(Base=normal,Yarn=weave,S=seams,UV=uv,Grade=gloss),mat.OUTPUT.CMOT_FLOAT3)
    iris_uv=mat.shader(material,"""
        float2 p=(UV*2048.-float2(772,1284))/504.;
        float2 pivot=p.x>p.y ? float2(.708,.297) : float2(.290,.710);
        float2 q=p-pivot;
        float cap=1.-smoothstep(.085,.136,length(q));
        // Recessed pigment seen through the corneal bulge. Keep the
        // source limbus fixed while the pupil contracts in daylight.
        q-=.011*ViewDir.xy*cap;
        float r=max(length(q),.00001);
        float pupil=lerp(.052,.031,smoothstep(0.,26000.,Sun.g));
        float radial=r<pupil ? .037*r/pupil : .037+(r-pupil)*.079/(.116-pupil);
        return pivot+q*lerp(1.,radial/r,cap);
        """,dict(UV=uv,ViewDir=view,Sun=light),mat.OUTPUT.CMOT_FLOAT2)
    iris=sample(material,'T_Iris_'+actor.iris,iris_uv)
    fibres=sample(material,'T_IrisFibre',iris_uv)
    # These source photographs have different exposures. Balance the
    # pigment only, leaving reflected light and the sclera independent.
    iris_gain={'brownlight':(.29,.215,.169),'green':(.64,.477,.56),
               'bluegreen':(.59,.48,.53),'blue':(.67,.62,.56),
               'grey':(.72,.695,.67)}.get(actor.iris,(1.,1.,1.))
    oral_uv=mat.shader(material,"""
        float2 p=UV*2048.;
        return (p-float2(p.x>1664.?1668.:1284.,1284.))/376.;
        """,dict(UV=uv),mat.OUTPUT.CMOT_FLOAT2)
    teeth=sample(material,'T_Enamel',oral_uv)
    tongue=sample(material,'T_Tongue',oral_uv)
    color=mat.shader(material,"""
        if(Gloss>.55) {
            if(min(UV.x,UV.y)<.625) return RGB*Tint;
            return UV.x<.8125 ? saturate(pow(abs(Teeth),.73)*float3(1.09,1.02,.92)) : Tongue*float3(.63,.42,.42);
        }
        float2 q=P-(P.x>P.y ? float2(.708,.297) : float2(.290,.710));
        float r=length(q);
        float pigment=1.-smoothstep(.107,.124,r);
        float ring=exp(-pow(abs(r-.108)*113.,2.));
        // Retain a narrow soft shadow across the upper cornea and grade
        // both corners towards the tear ducts.
        float lid=lerp(.39,.89,smoothstep(-.079,.039,q.y))*(1.-.56*smoothstep(.12,.22,r));
        float luma=dot(Eye,float3(.28,.62,.1));
        float3 iris=lerp(Eye,luma.xxx,.46)*float3(.924,1.046,1.06);
        float inner=smoothstep(.032,.05,r)*(1.-smoothstep(.05,.085,r));
        iris*=lerp(1.02,.52,smoothstep(.058,.26,luma))+inner*float3(.24,.17,.08);
        iris*=.45+1.12*Fibre.r;
        iris+=Fibre.g*float3(.019,.015,.008);
        iris*=PigmentGain;
        iris*=.061+.939*smoothstep(.034,.043,r);
        float3 white=Eye*float3(.409,.372,.348);
        white*=1.-Fibre.b*float3(.045,.27,.25);
        float corners=smoothstep(.123,.207,abs(q.x));
        white*=1.-float3(.13,.41,.38)*corners;
        return saturate(lerp(white,iris,pigment)*lid*(1.-.49*ring));
        """,dict(RGB=color,Tint=dye,Gloss=gloss,UV=uv,Eye=iris,Fibre=fibres,
                 PigmentGain=mat.number(material,iris_gain),P=iris_uv,Teeth=teeth,Tongue=tongue),
        mat.OUTPUT.CMOT_FLOAT3)
    normal=mat.shader(material,"""
        float2 p=(UV*2048.-float2(772,1284))/504.;
        p-=p.x>p.y ? float2(.708,.297) : float2(.290,.710);
        // Smooth convex optical cap. The slight additional central
        // curvature is blended out before reaching the sclera.
        float3 wet=normalize(float3(p*1.03*(1.-smoothstep(.056,.118,length(p))),1.));
        return Gloss<.55 ? wet : (min(UV.x,UV.y)>.625 ? float3(0,0,1) : Base);
        """,dict(Base=normal,UV=uv,Gloss=gloss),mat.OUTPUT.CMOT_FLOAT3)
    # A sky reflection supplements the direct-light GGX lobe at subpixel
    # roughness. The lobe follows the world-space reflected view, solar
    # azimuth and actual ground illuminance. It disappears at night.
    catch=mat.shader(material,"""
        // Approximate light scattered into the oral cavity by the lips.
        // Modulate with enamel albedo and incident light, leaving gums dark.
        if(Gloss>.55) {
            if(min(UV.x,UV.y)<.625 || UV.x>=.8125) return float3(0,0,0);
            float enamel=smoothstep(.075,.35,Teeth.g);
            return Teeth*Sun.g*float3(.008,.0064,.0053)*enamel;
        }
        float3 ray=normalize(R);
        float3 sky=normalize(float3(SunDir.xy,.24));
        float sunArc=saturate(dot(ray,sky));
        float lobe=pow(sunArc,335.);
        float3 high=normalize(float3(-.31*SunDir.xy,.37));
        float second=pow(saturate(dot(ray,high)),122.);
        float arc=smoothstep(.03,.24,ray.z)*(1.-smoothstep(.31,.59,ray.z));
        float side=dot(normalize(ray.xy+1e-6),sky.xy);
        float skyBand=arc*(.26+.74*pow(saturate(side*.5+.5),3.));
        float fresnel=.022+.978*pow(1.-saturate(ViewDir.z),5.);
        // The bright band of sky above the sea is visible even when the
        // main solar highlight is hidden behind the upper eyelid.
        float horizon=smoothstep(.025,.16,ray.z)*(1.-smoothstep(.19,.35,ray.z));
        float reflection=.058*lobe+.014*second+.0009*skyBand+.00029*horizon;
        float2 cap=(UV*2048.-float2(772,1284))/504.;
        cap-=cap.x>cap.y ? float2(.708,.297) : float2(.290,.710);
        reflection*=smoothstep(-.089,-.041,cap.y)*(1.-smoothstep(.12,.204,length(cap)));
        float3 skyLight=float3(.82,.93,1.)*reflection*(1.+min(.88,4.*fresnel));
        // Broad sky and sand bounce through the exposed cornea. Preserve
        // the pupil, iris fibres and the warmer occluded canthi in shade.
        float aperture=1.-smoothstep(.133,.216,abs(cap.x));
        float lens=1.-smoothstep(.096,.134,length(cap));
        float3 diffuse=Surface*lerp(float3(.008,.007,.006),float3(.014,.015,.017),aperture)*(1.+.41*lens);
        return (diffuse+skyLight)*Sun.g;
        """,dict(Gloss=gloss,Surface=color,ViewDir=view,Teeth=teeth,UV=uv,R=mat.expression(material,u.MaterialExpressionReflectionVectorWS),
                 SunDir=mat.expression(material,u.MaterialExpressionSkyAtmosphereLightDirection),Sun=light),
        mat.OUTPUT.CMOT_FLOAT3)
    mat.assign(catch,PROP.MP_EMISSIVE_COLOR)
    rough=mat.shader(material,'''
        if(Gloss<.55) return .088;
        if(min(UV.x,UV.y)>.625) return .275;
        if(max(UV.x,UV.y)>.625) return .72;
        return .559+.255*lerp(Jeans,Knit,step(.82,Gloss))+.06*S.z;
        ''',dict(Gloss=gloss,UV=uv,Knit=(jersey,'A'),Jeans=(twill,'A'),S=seams),mat.OUTPUT.CMOT_FLOAT1)
    mat.assign(rough,PROP.MP_ROUGHNESS)
    specular=mat.shader(material,'return Gloss<.55 ? .235 : .28;',dict(Gloss=gloss),mat.OUTPUT.CMOT_FLOAT1)
    return color,normal,specular


def complexion(material,actor,uv,masks,color,normal,view):
    # Sample independently at pore and follicle scale. Both frequencies
    # retain derivative-based mip selection while the resident moves.
    zones=sample(material,'T_FaceZones',uv)
    layout=json.loads((WORK/(actor.name+'.json')).read_text())
    rest=mat.expression(material,u.MaterialExpressionVertexInterpolator)
    mat.link(mat.expression(material,u.MaterialExpressionPreSkinnedPosition),rest,"")
    atlas=mat.shader(material,"""
        float2 d=float2(Rest.x,Eye.z-Rest.z-2.5);
        float mask=(1.-smoothstep(6.1,8.85,max(abs(d.x),abs(d.y))))*smoothstep(-4.3,-1.7,Rest.y-Eye.y);
        return float3(.5+d/18.,mask);
        """,dict(Rest=rest,Eye=mat.number(material,tuple(layout['eye']))),mat.OUTPUT.CMOT_FLOAT3)
    face_uv=mat.shader(material,'return Chart.xy;',dict(Chart=atlas),mat.OUTPUT.CMOT_FLOAT2)
    cutis=sample(material,'T_Dermis_'+actor.name,face_uv)
    sun=mat.expression(material,u.MaterialExpressionSkyAtmosphereLightIlluminanceOnGround)
    # Control the diffuse response independently of freckles and lip tint.
    albedo={'caucasian':.458,'african':.734,'asian':.432}[actor.skin.split('_')[1]]
    def detail(scale):
        tiled=mat.shader(material,'return UV*Scale+Shift;',
                         dict(UV=uv,Scale=mat.number(material,scale),
                              Shift=mat.number(material,CAST.index(actor)*.137)),mat.OUTPUT.CMOT_FLOAT2)
        return sample(material,'T_SkinDetail',tiled)
    pores=detail(1.25)
    grain=detail(3.2)
    stubble=(.47+.42*actor.age) if actor.sex=='male' else 0.
    specular=mat.shader(material,'return .227+.141*Mask.g+.103*Oil;',
                        dict(Mask=masks,Oil=(zones,'A')),mat.OUTPUT.CMOT_FLOAT1)
    scatter=mat.shader(material,"return saturate(.48+.4*Mask.r+.085*Zones.g+.12*Blood-.12*Zones.b);",
                       dict(Mask=masks,Zones=zones,Blood=(pores,'A')),mat.OUTPUT.CMOT_FLOAT1)
    mat.assign(scatter,PROP.MP_OPACITY)
    normal=mat.shader(material,"""
        float2 relief=(Detail.xy-.5)*(.13+.12*Age)+(Fine.xy-.5)*.135;
        float2 slope=Base.xy*(.91+.29*Age)+relief*(1.-.46*Mask.g);
        slope+=Chart.z*(Skin.xy-.5)*(.654+.19*Age);
        return normalize(float3(slope,Base.z));
        """,dict(Base=normal,Chart=atlas,Skin=cutis,Detail=pores,Fine=grain,Mask=masks,Age=mat.number(material,actor.age)),
        mat.OUTPUT.CMOT_FLOAT3)
    color=mat.shader(material,"""
        float3 warm=RGB*Scale*float3(.962,.851,.809);
        float melanin=(Skin.b-.5)*Chart.z;
        float blood=(Perfusion-.5)*Chart.z;
        warm*=saturate(1.+melanin*float3(1.13,1.39,1.53))*(1.+.38*max(melanin,0.));
        warm*=1.+blood*float3(.19,-.23,-.27);
        warm*=lerp(float3(1,1,1),float3(1.108,.88,.90),Mask.g);
        float fuzz=.32*pow(1.-saturate(ViewDir.z),3.6)*(1.-Mask.g);
        float flush=saturate(.6*Mask.r+Zones.g+.88*(Blood-.5));
        warm*=lerp(float3(1.,1.,1.),float3(1.11,.81,.75),flush);
        warm*=1.-Zones.b*float3(.126,.19,.175);
        float spots=smoothstep(.665,.91,Detail.z)*(1.-smoothstep(.24,.57,Blood));
        float whiskers=Beard*Zones.r*(1.-Mask.g);
        warm*=1.-whiskers*float3(.27,.18,.13);
        float pigment=(.43*Zones.g+.66*whiskers+.17)*spots;
        float freckles=smoothstep(.77,.96,Detail.z)*smoothstep(.42,.73,Blood);
        warm*=1.-freckles*Zones.g*float3(.28,.42,.49);
        float variation=.22*(Detail.z-.5)+.095*(Fine.z-.5)+.162*(.5-Blood);
        return saturate(warm*(1.-variation+fuzz-.13*Mask.b-pigment));
        """,dict(RGB=color,Detail=pores,Fine=grain,Mask=masks,ViewDir=view,Blood=(pores,'A'),
                 Chart=atlas,Skin=cutis,Perfusion=(cutis,'A'),Scale=mat.number(material,albedo),
                 Zones=zones,Beard=mat.number(material,stubble)),mat.OUTPUT.CMOT_FLOAT3)
    rough=mat.shader(material,"""
        float tissue=Chart.z*(Skin.b-.5);
        return clamp(.516+.218*(Detail.z-.5)+.097*(Fine.z-.5)-.154*Mask.g-.115*Oil+.033*Shadow-.17*tissue,
                     .258,.71);
        """,dict(Detail=pores,Fine=grain,Mask=masks,Oil=(zones,'A'),Shadow=(zones,'B'),
                 Chart=atlas,Skin=cutis),mat.OUTPUT.CMOT_FLOAT1)
    mat.assign(rough,PROP.MP_ROUGHNESS)
    # A thin, warm transmission lobe at grazing incidence falls with the
    # incident solar irradiance. Pigment remains visible in the penumbra.
    scatter_light=mat.shader(material,"""
        float edge=pow(1.-saturate(ViewDir.z),3.7);
        float3 through=float3(1.,.36,.196)*edge*(.012+.033*Mask.r);
        float2 p=(Chart.xy-.5)*18.+float2(0,2.5);
        float2 socket=(float2(abs(p.x),p.y)-float2(Pupil,.0))/float2(1.98,1.27);
        float orbit=exp(-dot(socket,socket))*Chart.z;
        float broad=.6+.4*Chart.z;
        float3 bounce=float3(.016,.013,.012)*broad+float3(.014,.013,.012)*orbit;
        return Surface*Sun.g*(bounce+through);
        """,dict(Surface=color,Sun=sun,Mask=masks,ViewDir=view,Chart=atlas,
                 Pupil=mat.number(material,layout['eye'][0])),mat.OUTPUT.CMOT_FLOAT3)
    mat.assign(scatter_light,PROP.MP_EMISSIVE_COLOR)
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
        float comb=arc*(.26+Bob*.96*saturate(cos(a)))*smoothstep(-2.,4.,p.z);
        float u=(a-comb)*(9./6.2831853)+.008*sin(.61*p.z+a*3.);
        return lerp(float2(u,arc*.9),tuft,Lock);
        """,dict(UV=uv,Lock=locks,Rest=rest,
                 Centre=mat.number(material,(0.,4.,156.) if actor.sex=='female' else (0.,5.6,168.)),
                 Bob=mat.number(material,float(actor.hair.startswith('bob')))),mat.OUTPUT.CMOT_FLOAT2)
    cards=sample(material,'T_HairStrands',coords)
    base=sample(material,'T_HairBody',coords)
    strand=mat.shader(material,'return lerp(Body,Tuft,Lock);',
                      dict(Body=base,Tuft=cards,Lock=locks),mat.OUTPUT.CMOT_FLOAT3)
    coverage=mat.shader(material,"""
        // Individual lashes and brows have their own tapered silhouette.
        if (UV.x>=.5) return 1.;
        if (Lock>.5) {
            float2 root=(UV*2048.-float2(772,1796))/248.;
            float edge=abs(frac(root.x*8.)*2.-1.);
            float tip=lerp(.96,.72,frac(floor(root.x*8.)*.3819));
            float feather=(1.-smoothstep(.56,.98,edge))*(1.-smoothstep(tip-.38,tip,root.y));
            return smoothstep(.065,.64,Coverage*feather);
        }
        // Break up the ends of the broad guide panels with combed fibres.
        float border=smoothstep(.074,.86,Tint.g);
        return smoothstep(.074,.92,Alpha*(.145+1.17*border+(1.-border)*1.95*(Fibre.r-.48)));
        """,dict(UV=uv,Lock=locks,Alpha=(color,'A'),Coverage=(cards,'A'),Tint=dye,Fibre=strand),mat.OUTPUT.CMOT_FLOAT1)
    dither=mat.expression(material,u.MaterialExpressionMaterialFunctionCall)
    if not dither.set_material_function(u.load_asset("/Engine/Functions/Engine_MaterialFunctions02/Utility/DitherTemporalAA.DitherTemporalAA")):
        raise RuntimeError(f"Could not bind temporal hair coverage for {actor.name}")
    mat.link(coverage,dither,"Alpha Threshold")
    mat.assign(dither,PROP.MP_OPACITY_MASK)
    # Attenuate light on the back of the cap. A two-sided inner face can
    # otherwise reflect the sun like the outermost layer of the bob.
    facing=mat.expression(material,u.MaterialExpressionTwoSidedSign)
    color=mat.shader(material,"""
        if(UV.x>=.875) {
            float tone=(UV.x-.875)*8.;
            return (float3(.011,.006,.004)+.062*BaseTint)*(.65+.81*tone);
        }
        if(UV.x>=.625) {
            float2 strand=(UV*2048.-float2(1284,772))/504.;
            float3 brow=BaseTint*.51+float3(.014,.007,.004);
            return brow*(.43+.75*strand.x+.23*strand.y);
        }
        if (UV.x>=.5) {
            float2 hair=(UV*2048.-float2(1028,1796))/248.;
            return BaseTint*(.181+.593*hair.x)*(.86+.24*hair.y);
        }
        float3 mass=BaseTint*(.132+.673*Fibre.r)*lerp(.38,1.,saturate(Side));
        float root=smoothstep(0.,.58,(UV.y*2048.-1796.)/248.);
        float3 lockColour=BaseTint*(.149+.634*Fibre.r)*(.91+.15*root);
        return saturate(lerp(mass,lockColour,Lock));
        """,dict(UV=uv,Fibre=strand,Lock=locks,Side=facing,
                 BaseTint=mat.number(material,tuple((c/255.)**2.2 for c in bytes.fromhex(actor.hair_tint)))),mat.OUTPUT.CMOT_FLOAT3)
    normal=mat.shader(material,"""
        if(UV.x>=.5) return float3(0,0,1);
        float3 n=lerp(Base,float3(0,0,1),Lock);
        n.x+=(Fibre.g-.5)*lerp(.71,1.29,Lock);
        return normalize(n);
        """,dict(Base=normal,Fibre=strand,UV=uv,Lock=locks),mat.OUTPUT.CMOT_FLOAT3)
    rough=mat.shader(material,"""
        return UV.x>=.625 ? .69 : UV.x>=.5 ? .536 : lerp(.659,.587,Lock)+.16*(Fibre.b-.5);
        """,dict(Fibre=strand,UV=uv,Lock=locks),mat.OUTPUT.CMOT_FLOAT1)
    mat.assign(rough,PROP.MP_ROUGHNESS)
    mat.assign(mat.shader(material,'return -.69*Lock-.74*step(.5,UV.x)*(1.-step(.625,UV.x));',dict(Lock=locks,UV=uv),mat.OUTPUT.CMOT_FLOAT1),PROP.MP_ANISOTROPY)
    specular=mat.shader(material,'return UV.x<.5 ? .058*lerp(.19,1.,saturate(Side))+.048*Lock : UV.x<.625 ? .108 : .092;',
                        dict(UV=uv,Lock=locks,Side=facing),mat.OUTPUT.CMOT_FLOAT1)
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
            if actor.name in STRIPES and os.environ.get('ISLAND_REFRESH_FABRIC')=='1':
                maps['Color']=import_texture(actor.name,'Color',WORK,ROOT)
            for section in ('Skin','Cloth','Hair'):
                finish(actor.name,section,maps)
            continue
        skeleton=build(actor)
        if actor.frame==actor.name:
            rigs[actor.frame]=reference_pose(skeleton,parents,actor.name)
            poses.write_text(json.dumps(rigs,indent=2))
