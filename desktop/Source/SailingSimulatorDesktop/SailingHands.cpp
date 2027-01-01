#include "SailingHands.h"
#include "ProceduralMeshComponent.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/MemoryReader.h"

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
void FSurface::Apply(UProceduralMeshComponent& Mesh,int32 Slot,bool bCollide) const
{
    if (Mesh.GetProcMeshSection(Slot))
        Mesh.UpdateMeshSection(Slot,Vertices,Normals,UV,Colors,{});
    else Mesh.CreateMeshSection(Slot,Vertices,Faces,Normals,UV,Colors,{},bCollide);
}

namespace
{
const FColor Jacket(47,75,86,54), Welting(180,126,68,54);
const FColor Neoprene(39,49,57,68), Binding(26,33,40,100), Webbing(62,73,77,88);
// Local inverse-bind coordinates from prepare_skipper_hands.py. Corners
// either side of a UV seam refer to a single, smoothly shaded skin point.
struct FPoint
{
    uint8 Bone[4];
    uint32 Nail;
    FVector4f Offset[4];
};
struct FCorner { int32 Point; float U,V; };
static_assert(sizeof(FVector4f)==16 && sizeof(FCorner)==12);

struct FGripSkin
{
    TArray<FPoint> Points;
    TArray<FCorner> Corners;
    TArray<int32> Triangles;
    // One directed edge per incident face at the thumb web.
    TArray<FIntPoint> WebEdges;
    TArray<int32> WebPoints;
    FGripSkin()
    {
        TArray<uint8> Bytes;
        const FString File=FPaths::ProjectContentDir()/TEXT("Coastal/Hands/Digits.bin");
        if (!FFileHelper::LoadFileToArray(Bytes,*File) || Bytes.Num()<16)
            UE_LOG(LogTemp,Fatal,TEXT("Missing skipper hand mesh %s"),*File);
        FMemoryReader Data(Bytes);
        int32 Version=0,N=0,M=0,K=0;
        Data << Version << N << M << K;
        if (Version!=0x32444e48 || N<1 || N>65000 || M<N || M>100000 || K<3 || K%3 || K>390000 ||
            Bytes.Num()!=16+72*N+12*M+4*K)
            UE_LOG(LogTemp,Fatal,TEXT("Invalid skipper hand mesh %s"),*File);
        Points.SetNumUninitialized(N);
        for (auto& P : Points)
        {
            Data.Serialize(P.Bone,4);
            Data << P.Nail;
            Data.Serialize(P.Offset,64);
            for (const uint8 B : P.Bone) if (B>20) UE_LOG(LogTemp,Fatal,TEXT("Invalid hand bone index"));
        }
        Corners.SetNumUninitialized(M);
        Data.Serialize(Corners.GetData(),M*sizeof(FCorner));
        Triangles.SetNumUninitialized(K);
        Data.Serialize(Triangles.GetData(),K*sizeof(int32));
        for (const auto& C : Corners) if (!Points.IsValidIndex(C.Point)) UE_LOG(LogTemp,Fatal,TEXT("Invalid hand point"));
        for (int32 I : Triangles) if (!Corners.IsValidIndex(I)) UE_LOG(LogTemp,Fatal,TEXT("Invalid hand corner"));
        TBitArray<> Web(false,N);
        for (int32 I=0; I<N; ++I)
            for (int32 B : Points[I].Bone)
                if (B==13 || B==14) { Web[I]=true; WebPoints.Add(I); break; }
        for (int32 I=0; I<K; ++I)
        {
            const int32 P=Corners[Triangles[I]].Point;
            if (Web[P]) WebEdges.Emplace(P,Corners[Triangles[I%3==2 ? I-2 : I+1]].Point);
        }
    }
};
}

void FSurface::Sleeve(FVector Shoulder,FVector Elbow,FVector Wrist,FVector Across)
{
    const FVector Fore=(Wrist-Elbow).GetSafeNormal();
    const auto At=[&](double D){return Wrist-Fore*D;};
    // The sleeve, forearm and wristband share their boundary rings, even
    // when looking directly along the arm during the draw.
    const FRing Rings[]={{Shoulder,8.4,9.3,Jacket},{FMath::Lerp(Shoulder,Elbow,.53),7.1,7.7,Jacket},
        {Elbow,6.4,6.2,Jacket},{Elbow+Fore*4.,6.2,5.8,Jacket},{At(12),5.35,4.8,Jacket},
        {At(10.6),5.06,4.6,Jacket},{At(10),5.25,4.84,Jacket},{At(9.6),5.03,4.61,Binding},
        {At(9.45),5.08,4.62,Welting},{At(8.3),4.93,4.53,Welting},{At(8.15),4.8,4.3,Binding},
        {At(8),4.68,4.14,Neoprene},{At(6),4.14,3.54,Neoprene},
        {At(4.2),3.79,3.17,Neoprene},{At(3.25),3.65,2.95,Binding},
        {At(3.2),3.66,2.97,Binding},{At(3.09),3.74,3.01,Neoprene},{At(2.93),3.75,3.02,Webbing},
        {At(2.81),3.77,3.04,Binding},{At(2.72),3.8,3.06,Welting},{At(2.64),3.8,3.06,Welting},
        {At(2.56),3.77,3.03,Binding},{At(2.49),3.77,3.02,Webbing},{At(.84),3.66,2.86,Neoprene},
        {At(.72),3.67,2.88,Binding},{At(.65),3.69,2.90,Welting},{At(.56),3.68,2.89,Welting},
        {At(.49),3.65,2.86,Binding},{At(.32),3.65,2.85,Webbing},{At(-.14),3.54,2.74,Binding},
        {At(-.26),3.18,2.44,Binding}};
    Loft(Rings,Across,SleeveSides);
}

void FSurface::Arm(FVector Shoulder,FVector Elbow,FVector Wrist,FVector Across,
                   const FDigit (&Pose)[5],int32 Side,bool bPhone,bool bWithSleeve)
{
    const FVector Fore=(Wrist-Elbow).GetSafeNormal();
    if (bWithSleeve) Sleeve(Shoulder,Elbow,Wrist,Across);
    Fingers=Vertices.Num();
    if (bPhone)
        for (auto& V : Vertices)
        {
            const double Gap=FMath::Max(FMath::Abs(V.X)-3.72,FMath::Abs(V.Z)-8.12);
            V.Y=FMath::Lerp(FMath::Min(-.95,V.Y),V.Y,FMath::SmoothStep(0.,1.1,Gap));
        }

    struct FBasis
    {
        FVector Origin,Length,Width,Back;
        FVector Map(FVector4f P) const { return (Origin+Length*P.X+Width*P.Y+Back*P.Z)*P.W; }
    };
    FBasis Bones[21];
    const auto Set=[&](int32 Index,FVector A,FVector B,FVector Width,double Scale=1.)
    {
        const FVector Axis=(B-A).GetSafeNormal();
        const FVector Normal=FVector::CrossProduct(Axis,Width).GetSafeNormal(UE_SMALL_NUMBER,FVector::UpVector);
        Bones[Index]={A,B-A,FVector::CrossProduct(Normal,Axis)*Scale,Normal*(-Side*Scale)};
    };
    const FVector Center=(Pose[0].A+Pose[1].A+Pose[2].A+Pose[3].A)*.25;
    const FVector Span=Pose[0].A-Pose[3].A;
    Set(0,Wrist,Center,Span);
    Set(20,Wrist,Wrist-Fore,-Across);
    for (int32 D=0; D<5; ++D)
    {
        const auto& F=Pose[D];
        if (D!=4) Set(16+D,Wrist,F.A,Span);
        const double Scale=bPhone && D!=4 ? 1.025 : 1.;
        Set(1+D*3,F.A,F.B,F.Across,Scale);
        Set(2+D*3,F.B,F.C,F.Across,Scale);
        Set(3+D*3,F.C,F.D,F.Across,Scale);
    }
    static const FGripSkin Skin;
    TArray<FVector> P,N;
    P.Reserve(Skin.Points.Num());
    N.SetNumZeroed(Skin.Points.Num());
    const double Opposition=bPhone ? FMath::SmoothStep(-1.35,.55,Pose[4].A.Y) : 0.;
    const FVector Out=FVector::CrossProduct(FVector::RightVector,Pose[4].B-Pose[4].A).GetSafeNormal();
    for (const auto& Point : Skin.Points)
    {
        FVector V=FVector::ZeroVector;
        double Pad=0.,Palm=0.,Root=0.;
        for (int32 J=0; J<4 && Point.Offset[J].W>0; ++J)
        {
            const int32 Index=Point.Bone[J];
            V+=Bones[Index].Map(Point.Offset[J]);
            if (Index==14 || Index==15) Pad+=Point.Offset[J].W;
            if (Index==13) Root+=Point.Offset[J].W;
            if (Index==0 || Index>=16) Palm+=Point.Offset[J].W;
        }
        if (bPhone)
        {
            // Use the continuous skin weights around the web and the pad.
            // A hard choice of one bone tears the contour at the glass edge.
            const double Gap=FMath::Max(FMath::Abs(V.X)-3.72,FMath::Abs(V.Z)-8.12);
            const double Cover=1.-FMath::SmoothStep(-.18,1.,Gap);
            V.Y+=Cover*(Pad*FMath::Max(.04-V.Y,0.)-Palm*FMath::Max(V.Y+.92,0.));
            // Roll the web around the right rail as the CMC comes forward.
            // The heel is behind the case, the two distal links are above it.
            if (Root+Pad>0.)
            {
                const double Web=Opposition*FMath::SmoothStep(0.,.67,Root+Pad);
                V.Y+=Web*FMath::Max(.12-V.Y,0.);
                const double Border=4.13;
                V.X+=FMath::Max(Border-V.X,0.)*4.*Web*(1.-Web)*Opposition;
                const double Radius=(V-Pose[4].A).Dot(Out);
                // Let the first metacarpal draw the web with it. Constrain
                // the outer fold softly where the thumb crosses the case.
                const double Over=Radius-1.10;
                const double Arc=.5*(Over+FMath::Sqrt(Over*Over+.11));
                V-=Out*Arc*Opposition*FMath::SmoothStep(0.,.20,Root+Pad);
            }
        }
        P.Add(V);
    }
    if (Opposition>0.)
    {
        // Relax the stretched web across adjacent faces, preserving the
        // crease at the next joint and sharing positions across UV cuts.
        TArray<FVector4f> Sum;
        Sum.SetNumUninitialized(P.Num());
        for (int32 Pass=0; Pass<4; ++Pass)
        {
            for (int32 I : Skin.WebPoints) Sum[I]=FVector4f(0.f,0.f,0.f,0.f);
            for (const auto& Edge : Skin.WebEdges)
                Sum[Edge.X]+=FVector4f(FVector3f(P[Edge.Y]),1.f);
            for (int32 I : Skin.WebPoints)
            {
                const double Blend=1.-FMath::SmoothStep(2.5,4.7,FVector::Distance(P[I],Pose[4].A));
                if (Blend>0. && Sum[I].W>0.f)
                    P[I]=FMath::Lerp(P[I],FVector(FVector3f(Sum[I]))/Sum[I].W,.75*Blend*Opposition);
            }
        }
    }
    Faces.Reserve(Faces.Num()+Skin.Triangles.Num());
    for (int32 I=0; I<Skin.Triangles.Num(); I+=3)
    {
        const int32 A=Skin.Triangles[I],B=Skin.Triangles[I+(Side>0 ? 1 : 2)],C=Skin.Triangles[I+(Side>0 ? 2 : 1)];
        const int32 IA=Skin.Corners[A].Point,IB=Skin.Corners[B].Point,IC=Skin.Corners[C].Point;
        const FVector Normal=FVector::CrossProduct(P[IC]-P[IA],P[IB]-P[IA]);
        N[IA]+=Normal; N[IB]+=Normal; N[IC]+=Normal;
        Faces.Add(Fingers+A); Faces.Add(Fingers+B); Faces.Add(Fingers+C);
    }
    for (const auto& C : Skin.Corners)
    {
        Vertices.Add(P[C.Point]);
        Normals.Add(N[C.Point].GetSafeNormal(UE_SMALL_NUMBER,Bones[0].Back));
        UV.Emplace(C.U,C.V);
        const uint32 Nail=Skin.Points[C.Point].Nail;
        Colors.Emplace(255,255,255,Nail ? 245+Nail : 234);
    }
}

// The CMC sits at the root of the thumb. Its opposition and the slide of
// the whole grasp provide the extra reach. Link lengths are fixed, in cm.
FThumbPose PhoneThumb(FVector Contact,double Reach)
{
    constexpr double Metacarpal=4.12,Proximal=3.18,ToPad=2.14;
    const double Across=FMath::SmoothStep(2.,7.4,4.35-Contact.X);
    const double Arch=FMath::Sin(UE_PI*Reach);
    FThumbPose Pose;
    Pose.Pad=FMath::Lerp(FVector(4.19,.96,.20),Contact,Reach)+FVector(.34,1.32,.19)*Arch;
    // Keep margin for a bent IP joint even on the opposite top corner.
    const double Turn=Across*Reach;
    Pose.Base=FVector(4.43-.13*Turn,-1.38+2.10*Turn,-7.24-.72*(1.-Reach));
    const double Radius=Metacarpal+Proximal+ToPad-.26;
    const double MaxHeight=FMath::Sqrt(FMath::Max(.01,Radius*Radius-FVector::DistSquaredXY(Pose.Pad,Pose.Base)));
    const double Shift=FMath::Max(Pose.Pad.Z-Pose.Base.Z-MaxHeight,
        Reach*FMath::Clamp(Contact.Z+.2+Across*1.1,-.72,7.6));
    Pose.Slide=FMath::Min(6.48,Shift*.83);
    Pose.Base.Z+=Shift;

    const FVector Chord=Pose.Pad-Pose.Base;
    const double D=Chord.Size();
    const FVector Aim=Chord/D;
    // Project the preferred knuckle position onto the reachable cone of the
    // two shorter links. The thumb swings out from the rail before flexing.
    const FVector Preferred=FVector(.24+.09*Reach-.88*Turn,.44+.29*Reach,.97-.06*Reach-.48*Turn).GetSafeNormal();
    const auto Pole=[](FVector Direction,FVector Hint)
    {
        return (Hint-Direction*Hint.Dot(Direction)).GetSafeNormal(UE_SMALL_NUMBER,FVector::UpVector);
    };
    const double MinSpan=FMath::Lerp(5.15,3.8,Reach), MaxSpan=Proximal+ToPad-.09;
    const double Span=FMath::Clamp((Chord-Preferred*Metacarpal).Size(),MinSpan,MaxSpan);
    const double Along=(D*D+Metacarpal*Metacarpal-Span*Span)/(2.*D);
    Pose.Knuckle=Pose.Base+Along*Aim+Pole(Aim,Preferred)*FMath::Sqrt(FMath::Max(0.,Metacarpal*Metacarpal-Along*Along));
    const FVector Axis=(Pose.Pad-Pose.Knuckle).GetSafeNormal();
    const double Run=(Span*Span+Proximal*Proximal-ToPad*ToPad)/(2.*Span);
    const FVector Hinge=Pole(Axis,FVector(.48,.83,.44));
    Pose.Joint=Pose.Knuckle+Run*Axis+Hinge*FMath::Sqrt(FMath::Max(0.,Proximal*Proximal-Run*Run));
    Pose.Tip=Pose.Pad+(Pose.Pad-Pose.Joint)*(.55/ToPad);
    return Pose;
}

void FSurface::PhoneGrip(FVector Contact,double Reach,double Flex)
{
    Vertices.Reset(); Normals.Reset(); Colors.Reset(); UV.Reset(); Faces.Reset();
    Vertices.Reserve(29000); Normals.Reserve(29000); UV.Reserve(29000);
    Colors.Reserve(29000); Faces.Reserve(166000);
    const auto Pose=PhoneThumb(Contact,Reach);
    const double Slide=Pose.Slide,Roll=FMath::SmoothStep(0.,6.,Slide);
    const FVector Wrist(4.52-.57*Roll,-2.36-1.52*Roll,-9.75+.86*Slide);
    const FVector Across(.83,0,.56);
    FDigit Grip[5];

    // Stagger the fingers as they roll onto the far rail. The little finger
    // moves from the bottom support to the side when the palm rides up.
    const auto Curl=[&](int32 I,FVector Root,FVector P,FVector Q,FVector End)
    {
        const double Lag=FMath::Sin(UE_PI*Reach)*(.20-.13*I);
        const FVector Delta(0.,0.,Slide+Lag);
        Root.Z+=Slide;
        P+=Delta; Q+=Delta; End+=Delta;
        // Release the top fingertip first, then squeeze the case from below.
        const double Unload=FMath::Sin(UE_PI*Reach)*(.14-.032*I);
        Q.X-=Unload;
        Q.Y+=Flex*.065;
        End.Y+=Unload-.055*Flex;
        End.Z+=Flex*(.068-.052*I);
        End.X+=.12*Reach;
        End.Z-=.11*Reach*(I-1);
        Grip[I]={Root,P,Q,End,FVector(.044*(I-1),.25-.19*I,1.)};
    };
    Curl(0,{1,-2.56,-.82},{-2.47,-1.89,.43},{-5.01,.12,1.25},{-3.38,.88,.57});
    Curl(1,{.38,-2.82,-2.67},{-2.91,-2.,-1.53},{-5.22,.19,-1.05},{-3.22,.93,-1.08});
    Curl(2,{-.04,-2.81,-4.61},{-2.73,-1.91,-3.55},{-4.93,.11,-3.31},{-3.35,.86,-3.84});
    const double Swap=FMath::SmoothStep(.25,3.75,Slide);
    const FVector Lift(0,0,Slide);
    Grip[3]={FVector(.09,-2.71,-6.44)+Lift,
        FMath::Lerp(FVector(-.95,-1.64,-8.12),FVector(-2.01,-2.1,-6.18)+Lift,Swap),
        FMath::Lerp(FVector(-1.48,-.10,-8.88),FVector(-4.42,-.33,-5.75)+Lift,Swap)+FVector(-1.35,0.,-.56)*FMath::Sin(Swap*UE_PI),
        FMath::Lerp(FVector(-3.08,.56,-8.36),FVector(-3.59,.66,-5.85)+Lift,Swap)+FVector(-1.01,0.,-.4)*FMath::Sin(Swap*UE_PI),
        FVector(.1,-.38-FMath::Sin(UE_PI*Swap),2.*Swap-1.)};

    const FVector Direction=(Pose.Tip-Pose.Joint).GetSafeNormal();
    const FVector NailFacing=FVector(-.42,.91,.12);
    const FVector ThumbWidth=FVector::CrossProduct(NailFacing,Direction).GetSafeNormal();
    Grip[4]={Pose.Base,Pose.Knuckle,Pose.Joint,Pose.Tip,-ThumbWidth};
    Arm({20,26,-32},{13,5,-32},Wrist,Across,Grip,1,true);
}
}
