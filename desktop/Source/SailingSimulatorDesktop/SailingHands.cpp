#include "SailingHands.h"
#include "ProceduralMeshComponent.h"

namespace Sailing::Hands
{
void FSurface::Loft(TConstArrayView<FRing> Path,FVector Across,int32 Sides,FColor Color)
{
    const int32 Base=Vertices.Num();
    for (int32 I=0; I<Path.Num(); ++I)
    {
        const FRing& R=Path[I];
        const FVector Axis=(Path[FMath::Min(I+1,Path.Num()-1)].Center-Path[FMath::Max(0,I-1)].Center).GetSafeNormal();
        const FVector V=FVector::CrossProduct(Axis,Across).GetSafeNormal(UE_SMALL_NUMBER,
            FVector::CrossProduct(Axis,FVector::UpVector).GetSafeNormal());
        const FVector U=FVector::CrossProduct(V,Axis);
        for (int32 J=0; J<Sides; ++J)
        {
            const double A=UE_TWO_PI*J/Sides,C=FMath::Cos(A),S=FMath::Sin(A);
            Vertices.Add(R.Center+U*(R.Width*C)+V*(R.Depth*S));
            Normals.Add((U*(C/R.Width)+V*(S/R.Depth)).GetSafeNormal());
            Colors.Add(R.Dye==FColor::White ? Color : R.Dye);
            UV.Emplace(double(J)/Sides,double(I)/(Path.Num()-1));
            if (I==0) continue;
            const int32 P=Base+(I-1)*Sides+J,Q=Base+(I-1)*Sides+(J+1)%Sides;
            Faces.Append({P,P+Sides,Q,Q,P+Sides,Q+Sides});
        }
    }
}
void FSurface::Rod(FVector A,FVector B,double Radius,FVector Across)
{
    const FRing RodRings[]={{A,Radius,Radius},{B,Radius,Radius}};
    Loft(RodRings,Across,12);
}
void FSurface::Rounded(TConstArrayView<FRing> Shape,FVector Across,int32 Sides)
{
    TArray<FRing,TInlineAllocator<24>> Smooth;
    for (int32 I=1; I<Shape.Num(); ++I)
    {
        const auto& A=Shape[I-1];
        const auto& B=Shape[I];
        const FVector ADir=(B.Center-Shape[FMath::Max(0,I-2)].Center)*.5;
        const FVector BDir=(Shape[FMath::Min(I+1,Shape.Num()-1)].Center-A.Center)*.5;
        for (double U : {0.,.33,.67})
            Smooth.Add({FMath::CubicInterp(A.Center,ADir,B.Center,BDir,U),
                FMath::Lerp(A.Width,B.Width,U),FMath::Lerp(A.Depth,B.Depth,U),
                FMath::Lerp(A.Dye.ReinterpretAsLinear(),B.Dye.ReinterpretAsLinear(),float(U)).ToFColor(false)});
    }
    Smooth.Add(Shape.Last());
    Loft(Smooth,Across,Sides);
}
void FSurface::Apply(UProceduralMeshComponent& Mesh,int32 Slot,bool bCollide) const
{
    if (Mesh.GetProcMeshSection(Slot))
        Mesh.UpdateMeshSection(Slot,Vertices,Normals,UV,Colors,{});
    else Mesh.CreateMeshSection(Slot,Vertices,Faces,Normals,UV,Colors,{},bCollide);
}

namespace
{
const FColor Jacket(47,75,86,54), Welting(180,126,68,54), Stitch(215,171,111,90);
const FColor Neoprene(39,49,57,68), Binding(26,33,40,100), Webbing(62,73,77,88);
const FColor Leather(111,80,59,130), Suede(138,100,70,130);
const FColor Skin(194,136,104,234), Blush(196,118,91,234), Fold(155,88,68,234);

FColor Blend(FColor A,FColor B,double T)
{
    auto Mix=[T](uint8 X,uint8 Y){return uint8(FMath::Lerp(double(X),double(Y),T));};
    return {Mix(A.R,B.R),Mix(A.G,B.G),Mix(A.B,B.B),A.A};
}
}

void FSurface::Arm(FVector Shoulder,FVector Elbow,FVector Wrist,FVector Across,TConstArrayView<FRing> Palm)
{
    const FVector Fore=(Wrist-Elbow).GetSafeNormal();
    const auto At=[&](double D){return Wrist-Fore*D;};
    // The sleeve, forearm and wristband share their boundary rings, even
    // when looking directly along the arm during the draw.
    const FRing Sleeve[]={{Shoulder,8.4,9.3,Jacket},{FMath::Lerp(Shoulder,Elbow,.53),7.1,7.7,Jacket},
        {Elbow,6.4,6.2,Jacket},{Elbow+Fore*4.,6.2,5.8,Jacket},{At(12),5.35,4.8,Jacket},
        {At(10.6),5.06,4.6,Jacket},{At(10),5.25,4.84,Jacket},{At(9.6),5.03,4.61,Binding},
        {At(9.45),5.08,4.62,Welting},{At(8.3),4.93,4.53,Welting},{At(8.15),4.8,4.3,Binding},
        {At(8),4.2,3.7,Fold},{At(7.5),4.1,3.55,Skin},{At(6),3.8,3.18,Skin},
        {At(4.2),3.51,2.85,Skin},{At(3.45),3.44,2.8,Blush},{At(3.25),3.43,2.78,Binding},
        {At(3.2),3.66,2.97,Binding},{At(3.09),3.74,3.01,Neoprene},{At(2.93),3.75,3.02,Webbing},
        {At(2.81),3.77,3.04,Binding},{At(2.72),3.8,3.06,Welting},{At(2.64),3.8,3.06,Welting},
        {At(2.56),3.77,3.03,Binding},{At(2.49),3.77,3.02,Webbing},{At(.84),3.66,2.86,Neoprene},
        {At(.72),3.67,2.88,Binding},{At(.65),3.69,2.90,Welting},{At(.56),3.68,2.89,Welting},
        {At(.49),3.65,2.86,Binding},{At(.32),3.65,2.85,Webbing},{At(-.14),3.54,2.74,Binding},
        {At(-.26),3.18,2.44,Binding}};
    Loft(Sleeve,Across,40);
    Glove=Vertices.Num();
    TArray<FRing,TInlineAllocator<12>> PalmRings;
    PalmRings.Add({At(.75),3.31,2.61,Neoprene});
    for (int32 I=0; I<Palm.Num(); ++I)
    {
        const auto& Ring=Palm[I];
        PalmRings.Add({Ring.Center,Ring.Width,Ring.Depth,I==1 ? Suede : Leather});
    }
    Rounded(PalmRings,Across,32);
    Fingers=Vertices.Num();
}

// Anatomical landmarks are the knuckle, the two bends and the pad tip.
// A single continuous surface runs from the short leather finger to the nail.
void FSurface::Digit(FVector Base,FVector Proximal,FVector Distal,FVector Tip,FVector Across,int32 Dorsal,double Scale,bool bThumb)
{
    if (bThumb) Thumb=Vertices.Num();
    const FVector A=Proximal-Base,B=Distal-Proximal,C=Tip-Distal;
    const auto Joint=[&](double T)
    {
        if (T<1.) return FMath::CubicInterp(Base,A,Proximal,(A+B)*.5,T);
        if (T<2.) return FMath::CubicInterp(Proximal,(A+B)*.5,Distal,(B+C)*.5,T-1.);
        return FMath::CubicInterp(Distal,(B+C)*.5,Tip,C,T-2.);
    };
    struct FSection { double T,Width,Depth; FColor Color; };
    const FSection Profile[]={
        {0,1.08,1.10,Leather},{.32,1.04,1.05,Suede},{.56,1.,1.,Leather},
        {.59,1.02,1.02,Binding},{.65,1.04,1.03,Neoprene},{.68,1.05,1.04,Stitch},
        {.71,1.04,1.03,Neoprene},{.75,1.01,1.,Binding},{.77,.90,.89,Fold},
        {.82,.91,.89,Skin},{.93,.92,.9,Blush},{1.,.92,.9,Skin},{1.07,.9,.89,Skin},
        {1.1,.88,.85,Blush},{1.13,.89,.87,Skin},{1.38,.85,.83,Skin},{1.66,.81,.8,Skin},
        {1.87,.81,.79,Blush},{1.92,.8,.78,Skin},{1.96,.79,.765,Blush},{2.,.795,.74,Fold},
        {2.025,.8,.765,Skin},{2.08,.79,.765,Blush},{2.11,.785,.75,Skin},{2.15,.778,.74,Blush},
        {2.22,.76,.72,Skin},{2.28,.75,.71,Skin},{2.34,.74,.7,Skin},{2.45,.73,.7,Skin},
        {2.65,.715,.68,Blush},{2.76,.68,.63,Blush},{2.82,.635,.58,Blush},
        {2.86,.582,.524,Blush},{2.91,.49,.44,Skin},{2.96,.35,.31,Skin},{2.99,.18,.15,Skin},
        {3.,.001,.001,Skin}};
    constexpr int32 Sides=28;
    const int32 Start=Vertices.Num();
    TArray<FRing,TInlineAllocator<40>> Path;
    for (const auto& P : Profile)
        Path.Add({Joint(P.T),P.Width*Scale,P.Depth*Scale,P.Color});
    Loft(Path,Across,Sides);
    for (int32 I=0; I<Path.Num(); ++I)
    {
        const double T=Profile[I].T;
        for (int32 J=0; J<Sides; ++J)
        {
            const int32 K=Start+I*Sides+J;
            const double D=Dorsal*FMath::Sin(UE_TWO_PI*J/Sides);
            if (T<.76) continue;
            if (D<0. && T>=1.92 && T<=2.15)
                Colors[K]=Blend(Colors[K],Blush,-D*.74);
            const double Edge=(1.-D)*(bThumb ? 1.9 : 2.4);
            const double Nail=FMath::Max((2.55-T)/.30,(T-2.55)/.35);
            if (Nail*Nail+Edge<1.)
            {
                const FColor Bed(210,141,122,246), Moon(222,164,144,246), Rim(224,179,152,246);
                Colors[K]=T>2.81 ? Rim : T<2.34 ? Moon : Bed;
                Vertices[K]+=Normals[K]*.029;
            }
        }
    }
    // Include the changing radius in the normal at the nail, joint folds and rounded tip.
    for (int32 I=1; I<Path.Num()-1; ++I)
        for (int32 J=0; J<Sides; ++J)
        {
            const int32 K=Start+I*Sides+J;
            const FVector Along=Vertices[K+Sides]-Vertices[K-Sides];
            const FVector Around=Vertices[K+(J==Sides-1 ? 1-Sides : 1)]-Vertices[K+(J==0 ? Sides-1 : -1)];
            Normals[K]=FVector::CrossProduct(Around,Along).GetSafeNormal();
        }
    for (int32 J=0; J<Sides; ++J) Normals[Normals.Num()-1-J]=C.GetSafeNormal();
}

void FSurface::PhoneGrip()
{
    // Local origin on the display. +Y points towards the reader and +Z towards the earpiece.
    const FVector Wrist(4.52,-.36,-9.75), Across(.83,0,.56);
    const FRing Palm[]={{Wrist,3.22,2.55},{{3.4,-1.45,-7.49},4.1,2.26},
        {{1.59,-2.42,-5.15},4.63,1.55},{{.05,-2.6,-3.55},4.12,1.4},{{-.66,-2.52,-3.13},3.77,.36}};
    Arm({20,26,-32},{16,6,-32},Wrist,Across,Palm);
    // The index, middle and ring fingers wrap the far rail. The little finger
    // carries the bottom edge. The thumb rests clear of the active glass.
    Digit({1,-2.56,-.82},{-2.50,-1.98,.75},{-4.64,-.18,1.26},{-3.45,.87,.75},
        FVector::UpVector,-1,.96,false);
    Digit({.38,-2.82,-2.67},{-2.85,-1.99,-1.34},{-4.87,-.14,-1.12},{-3.31,.92,-1.16},
        FVector::UpVector,-1,1.,false);
    Digit({-.04,-2.81,-4.61},{-2.65,-1.93,-3.49},{-4.60,-.13,-3.28},{-3.45,.84,-3.60},
        FVector::UpVector,-1,.92,false);
    Digit({.09,-2.71,-6.44},{-.84,-1.55,-8.72},{-2.37,-.35,-8.61},{-3.55,.12,-8.51},
        FVector::UpVector,1,.84,false);
    Digit({4.1,-1.6,-6.72},{5.26,-.15,-4.22},{5.08,.56,-1.64},{4.16,.72,.36},
        FVector(1.,-.51,0.),1,1.19,true);
}
}
