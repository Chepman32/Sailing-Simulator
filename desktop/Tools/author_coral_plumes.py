"""Build the bounded 3D density material used by exhaust and underwater plumes."""

from pathlib import Path
import sys

import unreal as u

sys.path.insert(0, str(Path(__file__).resolve().parent))
import coastal_materials as m


def build():
    asset = m.material("M_DiffusingPlume", m.MAT.MSM_UNLIT, u.BlendMode.BLEND_TRANSLUCENT, True)

    def primitive(name, index, value):
        return m.expression(asset, u.MaterialExpressionScalarParameter, parameter_name=name, default_value=value,
                            use_custom_primitive_data=True, primitive_data_index=index)

    tint = m.expression(asset, u.MaterialExpressionVectorParameter, parameter_name="Tint",
                        default_value=u.LinearColor(.27, .29, .31, 1.),
                        use_custom_primitive_data=True, primitive_data_index=5)
    layer = m.shader(asset, """
        struct DensityField
        {
            float Hash(float3 p) {
                p=frac(p*.3183099 + float3(.11,.37,.71))*17.;
                return frac(p.x*p.y*p.z*(p.x+p.y+p.z));
            }
            float Noise(float3 p) {
                float3 i=floor(p), f=frac(p);
                f=f*f*(3.-2.*f);
                return lerp(lerp(lerp(Hash(i),Hash(i+float3(1,0,0)),f.x),
                                 lerp(Hash(i+float3(0,1,0)),Hash(i+float3(1,1,0)),f.x),f.y),
                            lerp(lerp(Hash(i+float3(0,0,1)),Hash(i+float3(1,0,1)),f.x),
                                 lerp(Hash(i+float3(0,1,1)),Hash(i+1.),f.x),f.y),f.z);
            }
        };
        DensityField field;
        float3 ray=normalize(P-Eye);
        float3 camera=(Eye-Center)/max(Radius,1.);
        float3 surface=(P-Center)/max(Radius,1.);
        if (dot(camera,camera)>1. && dot(surface,ray)>0.) return float4(Color,0.);
        float b=dot(camera,ray);
        float closestSq=dot(cross(camera,ray),cross(camera,ray));
        float halfChord=sqrt(max(0.,1.-closestSq));
        float start=max(0.,-b-halfChord);
        float stepSize=max(0.,-b+halfChord-start)/12.;
        float density=0., tone=0.;
        [unroll] for (int j=0; j<12; ++j) {
            float3 p=camera+ray*(start+(j+.5)*stepSize);
            float3 uv=p*3.1+float3(Seed*.21,Seed*.47,-Age*.76);
            float turbulent=.64*field.Noise(uv)+.36*field.Noise(uv*2.49+float3(7.,3.,4.));
            float shape=(1.-smoothstep(.22,.99,length(p)))*smoothstep(.18,.78,turbulent);
            density+=shape;
            tone+=shape*saturate(.55+.45*p.z);
        }
        float extinction=1.-exp(-density*stepSize*Density*2.9);
        return float4(Color*lerp(.68,1.34,tone/max(density,.01)),extinction);
        """, {
        "P": m.expression(asset, u.MaterialExpressionWorldPosition),
        "Eye": m.expression(asset, u.MaterialExpressionCameraPositionWS),
        "Center": m.expression(asset, u.MaterialExpressionObjectPositionWS),
        "Density": primitive("Density", 1, .7),
        "Radius": primitive("RadiusCm", 2, 50.),
        "Seed": primitive("Seed", 3, 0.),
        "Age": primitive("Age", 4, 0.),
        "Color": (tint, "RGB"),
    }, m.OUTPUT.CMOT_FLOAT4)
    emissive = m.shader(asset, "return Layer.rgb;", {"Layer": layer}, m.OUTPUT.CMOT_FLOAT3)
    opacity = m.shader(asset, "return Layer.a;", {"Layer": layer}, m.OUTPUT.CMOT_FLOAT1)
    fade = m.expression(asset, u.MaterialExpressionDepthFade, fade_distance_default=18.)
    m.link(opacity, fade, "Opacity")
    m.assign(emissive, m.PROP.MP_EMISSIVE_COLOR)
    m.assign(fade, m.PROP.MP_OPACITY)
    m.save(asset)


if __name__ == "__main__":
    build()
