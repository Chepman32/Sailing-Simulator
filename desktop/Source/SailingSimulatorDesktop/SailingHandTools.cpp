#include "SailingHandTools.h"
#include "SailingHands.h"

#include "Camera/CameraTypes.h"
#include "Materials/MaterialInterface.h"
#include "Misc/App.h"
#include "ProceduralMeshComponent.h"
#include "UObject/ConstructorHelpers.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#endif

namespace
{
using Sailing::Hands::FSurface;
const FVector X=FVector::ForwardVector, Y=FVector::RightVector, Z=FVector::UpVector;
const FColor Navy(37,59,71,54), Gold(230,162,53,54), Bone(209,219,206,54), Orange(241,86,33,54);
enum EFinish { Grip, Rubber, Steel, Lens, Brass, FinishCount, Sleeves=FinishCount, SandLoad };
const FVector ShaftWrist(23.25,-3.8,-7.35), HandleWrist(-16.9,2.8,3.18);

const FVector BarrelTip(18.,0.,8.2);
const FVector Bridge(0.,0.,1.1);
const FTransform FlareRest(FRotator(14.,-12.,-7.),FVector(43.,17.,-17.5));
const FTransform SpadeRest(FRotator(-1.,-14.,-29.),FVector(33.,29.,-14.));
const FTransform OpticsRest(FRotator(-12.,-6.,-4.),FVector(31.,6.,-10.2));

// Cross sections are pairs of axial position and radius. Sweeping the profile
// through the bore gives the lens recesses and rubber lips their own normals.
struct FModel
{
    FSurface Parts[FinishCount];

    void Turn(EFinish Finish,FVector Start,FVector Axis,std::initializer_list<FVector2D> Profile,
              FColor Dye=FColor::White,int32 Sides=64,int32 Flutes=0)
    {
        auto& M=Parts[Finish];
        const int32 Count=int32(Profile.size());
        const FVector2D* Curve=Profile.begin();
        const FVector U=FVector::CrossProduct(Axis,FMath::Abs(Axis.Z)<.9 ? Z : X).GetSafeNormal();
        const FVector V=FVector::CrossProduct(Axis,U);
        for (int32 J=0; J<=Sides; ++J)
        {
            const double Angle=UE_TWO_PI*J/Sides;
            const FVector Radial=U*FMath::Cos(Angle)+V*FMath::Sin(Angle);
            const FVector Tangent=FVector::CrossProduct(Axis,Radial);
            const double Ripple=1.+.014*FMath::Sin(Flutes*Angle);
            const FVector Out=Radial-Tangent*(.014*Flutes*FMath::Cos(Flutes*Angle)/Ripple);
            for (int32 I=0; I<Count; ++I)
            {
                const auto& P=Curve[I];
                const auto T=Curve[FMath::Min(I+1,Count-1)]-Curve[FMath::Max(I-1,0)];
                const int32 K=M.Vertices.Num();
                M.Vertices.Add(Start+Axis*P.X+Radial*(P.Y*Ripple));
                M.Normals.Add((Out*T.X-Axis*(T.Y*Ripple)).GetSafeNormal());
                M.UV.Emplace(double(J)/Sides,double(I)/(Count-1));
                M.Colors.Add(Dye);
                if (!I || !J) continue;
                const int32 A=K-Count-1;
                if (Curve[I-1].Y>0.) M.Faces.Append({A,A+1,K-1});
                if (P.Y>0.) M.Faces.Append({K-1,A+1,K});
            }
        }
    }

    void Rod(EFinish Finish,FVector From,FVector To,double Radius,FColor Dye=FColor::White,int32 Sides=24)
    {
        const double L=(To-From).Size();
        const double B=FMath::Min(L*.22,Radius*.12);
        Turn(Finish,From,(To-From)/L,{{0,0},{0,Radius-B},{B,Radius},
             {L-B,Radius},{L,Radius-B},{L,0}},Dye,Sides);
    }

    // One skin per hand with the skipper's normal-map UVs. The shaft frame
    // maps finger curl, opposition and index-to-little-finger spacing to each grip.
    enum class EHold { Normal, Trigger, Shaft, Handle };
    void Hand(FVector Center,FVector Curl,FVector Along,int32 Side,const FTransform& Rest,
              double Radius,EHold Hold=EHold::Normal)
    {
        const FVector Out=FVector::CrossProduct(Along,Curl)*Side;
        const auto Point=[&](double A,double B,double C){return Center+Curl*A+Out*B+Along*C;};
        // Bring the supporting forearm up from below the shaft. If the
        // cuff is nearly parallel to the palm its rim pinches the index
        // metacarpal as the hand closes around the shaft.
        const bool bShaft=Hold==EHold::Shaft;
        const bool bHandle=Hold==EHold::Handle;
        const FVector Wrist=bShaft ? ShaftWrist : bHandle ? HandleWrist : Point(-6.9,Radius+1.6,-2.8);
        // Keep the elbow below the view even at full extension as the
        // spade rolls over the lip of a hole.
        const FVector Shoulder=Rest.InverseTransformPosition({-9.,Side*19.,-34.});
        const FVector Elbow=bShaft ? Wrist-FVector(8.,17.,25.) :
            Wrist+Rest.InverseTransformVector({-22.,Side*11.,-22.});
        FSurface::FDigit Pose[5];
        for (int32 I=0; I<4; ++I)
        {
            const double H=2.91-I*1.94;
            const double L=I==3 ? .81 : I==1 ? 1. : .94;
            const FVector A=Point(-.68,Radius+1.25,H);
            const FVector B=Point(-.68+3.46*L,Radius+.45,H+.1);
            const FVector C=Point(Radius+.93,.05,H+.04);
            const FVector D=Point(Radius-.15,-1.96*L,H-.08);
            Pose[I]={A,B,C,D,Along};
        }
        if (Hold==EHold::Trigger) Pose[0]={Point(-.22,2.9,3.55),Point(3.,2.05,4.1),
            Point(4.44,.14,4.15),Point(3.21,-1.68,4.09),Along};
        Pose[4]={Point(-4.52,1.44,.18),Point(-Radius-1.11,-1.65,2.5),
                 Point(-.64,-Radius-1.21,3.36),Point(1.82,-Radius-.66,3.04),-Along};
        if (bShaft) Pose[4].D=Point(1.62,-Radius-.3,3.04);
        auto& Arm=Parts[Grip];
        Arm.Arm(Shoulder,Elbow,Wrist,Along,Pose,Side,false,!bShaft && !bHandle);
        // The inverse bind includes several centimetres of forearm. Keep
        // those vertices under the elliptical cuff when the wrist bends.
        const FVector Fore=(Wrist-Elbow).GetSafeNormal();
        const FVector V=FVector::CrossProduct(Fore,Along).GetSafeNormal();
        const FVector U=FVector::CrossProduct(V,Fore);
        for (int32 I=Arm.Fingers; I<Arm.Vertices.Num(); ++I)
        {
            const FVector Offset=Arm.Vertices[I]-Wrist;
            const double Height=Offset.Dot(Fore);
            if (Height>=1.4) continue;
            if ((bShaft || bHandle) && Height<.25)
            {
                // Tuck the skin under the wristband even at maximum roll.
                const double Tuck=FMath::SmoothStep(-2.,.25,Height);
                const double Limit=FMath::Lerp(.48,2.52,Tuck);
                Arm.Vertices[I]=Wrist+Fore*FMath::Max(-1.28,Height)
                    +(Offset-Fore*Height).GetClampedToMaxSize(Limit);
                continue;
            }
            const double R=FMath::Sqrt(FMath::Square(Offset.Dot(U)/3.08)+FMath::Square(Offset.Dot(V)/2.34));
            if (R>1.)
                Arm.Vertices[I]-=(Offset-Fore*Height)*((1.-1./R)*(1.-FMath::SmoothStep(.3,1.4,Height)));
        }
    }

    void Binocular(int32 Side);
    void Flare();
    void Shovel();
};

// Build the UV tangent frame just once, preserving splits at UV seams and
// the handedness of the mirrored skin. The default +X tangent is parallel
// to the normals of the optical end caps.
void ApplySection(const FSurface& M,UProceduralMeshComponent& Mesh,int32 Slot)
{
    TArray<FProcMeshTangent> Frames;
    Frames.Init(FProcMeshTangent(FVector::ZeroVector,false),M.Vertices.Num());
    for (int32 I=0; I<M.Faces.Num(); I+=3)
    {
        const int32 A=M.Faces[I],B=M.Faces[I+1],C=M.Faces[I+2];
        const FVector2D AB=M.UV[B]-M.UV[A],AC=M.UV[C]-M.UV[A];
        const double Area=AB.X*AC.Y-AB.Y*AC.X;
        if (FMath::Abs(Area)<UE_DOUBLE_SMALL_NUMBER) continue;
        const FVector U=((M.Vertices[B]-M.Vertices[A])*AC.Y-(M.Vertices[C]-M.Vertices[A])*AB.Y)/Area;
        const FVector Unit=U.GetSafeNormal();
        for (int32 Index : {A,B,C})
        {
            Frames[Index].TangentX+=Unit;
            Frames[Index].bFlipTangentY=Area>0.;
        }
    }
    for (int32 I=0; I<Frames.Num(); ++I)
    {
        const FVector N=M.Normals[I];
        FVector& T=Frames[I].TangentX;
        T-=N*FVector::DotProduct(N,T);
        if (!T.Normalize()) T=FVector::CrossProduct(N,FMath::Abs(N.Z)<.9 ? Z : X).GetSafeNormal();
    }
    Mesh.CreateMeshSection(Slot,M.Vertices,M.Faces,M.Normals,M.UV,M.Colors,Frames,false);
}

void FModel::Binocular(int32 Side)
{
    // Each half pivots about the central bridge. Both the grip and its
    // dioptre ring move with the corresponding optical axis.
    const FVector O=Y*(Side*3.22);
    Turn(Rubber,O,X,{{0,1.59},{0,1.8},{.06,1.9},{.24,1.96},{.57,1.96},
        {.79,1.87},{.88,1.78},{1.4,1.75},{1.53,1.83},{1.8,1.83},{1.82,1.38},
        {.67,1.38},{.3,1.46},{.07,1.53},{0,1.59}},FColor::White,112);
    Turn(Lens,O,X,{{.49,0},{.5,.34},{.53,.61},{.59,.88},{.69,1.09},{.83,1.41}},FColor::White,112);
    Turn(Brass,O,X,{{.71,1.19},{.7,1.28},{.69,1.42},{.8,1.46},{.84,1.19}},FColor::White,96);
    Turn(Rubber,O,X,{{1.55,1.53},{1.68,1.94},{1.8,2.01},{2.54,2.01},
        {2.65,1.94},{2.65,1.74}},FColor::White,240,40);
    Turn(Grip,O,X,{{2.55,1.67},{2.65,1.98},{3.47,1.98},{3.59,2.13},{3.75,2.25},
        {4.16,2.41},{4.78,2.48},{8.9,2.48},{9.5,2.4},{10.,2.39},
        {11.3,2.46},{13.6,2.76},{15.15,2.76},{15.32,2.67},{15.32,2.41}},Navy,112);
    for (int32 I=-7; I<=7; ++I)
    {
        const FVector Radial=Z*FMath::Cos(.116*I)+Y*FMath::Sin(.116*I);
        Rod(Grip,O+Radial*1.989+X*2.8,O+Radial*1.989+X*(I%3 ? 3.06 : 3.29),
            I ? .032 : .064,I ? Bone : Gold,8);
    }
    Turn(Brass,O,X,{{3.46,1.96},{3.49,2.054},{3.59,2.054},{3.65,1.98}},FColor::White,96);
    Turn(Rubber,O,X,{{5.06,2.43},{5.21,2.52},{5.46,2.59},{9.1,2.59},
        {9.28,2.52},{9.4,2.34}},FColor::White,288,48);
    Turn(Grip,O,X,{{12.11,2.54},{12.15,2.64},{12.36,2.67},{12.4,2.55}},Gold,96);
    Turn(Rubber,O,X,{{14.91,2.69},{14.98,2.81},{15.18,2.86},{16.2,2.86},
        {16.37,2.81},{16.44,2.58},{16.31,2.47},{15.05,2.47}},FColor::White,112);
    Turn(Lens,O,X,{{15.18,2.54},{15.35,2.19},{15.48,1.74},{15.56,1.2},
        {15.61,.62},{15.62,0}},FColor::White,112);

    for (double Axial : {5.4,10.6})
    {
        const FVector Pivot=Bridge+X*(Axial+Side*.39);
        Rod(Grip,Pivot,Pivot+FVector(0,Side*2.55,-.45),.59,Navy);
        Rod(Rubber,Pivot-X*.38,Pivot+X*.38,.86);
        Rod(Steel,Pivot-X*.411,Pivot+X*.411,.63);
    }
    if (Side<0)
    {
        Rod(Steel,Bridge+X*3.3,Bridge+X*11.6,.41);
        Turn(Rubber,Bridge,X,{{2.42,0},{2.42,.97},{2.47,1.12},{2.63,1.22},{4.14,1.22},
            {4.28,1.14},{4.33,.86},{4.33,0}},FColor::White,216,36);
        Rod(Brass,Bridge+X*2.37,Bridge+X*2.49,.78,FColor::White,64);
        Rod(Grip,Bridge+X*2.33,Bridge+X*2.41,.63,Navy,64);
        // A graduated compass rose stamped into the rear cap.
        for (int32 I=0; I<8; ++I)
        {
            const FVector R=Y*FMath::Cos(I*UE_PI/4.)+Z*FMath::Sin(I*UE_PI/4.);
            const FVector Cap=Bridge+X*2.32;
            Rod(Grip,Cap+R*.09,Cap+R*(I%2 ? .27 : .48),.035,I==2 ? Orange : Bone,8);
        }
    }
#if WITH_DEV_AUTOMATION_TESTS
    if (auto* Test=FAutomationTestFramework::Get().GetCurrentTest())
    {
        int32 Faces=0;
        for (const auto& Part : Parts) Faces+=Part.Faces.Num()/3;
        Test->AddInfo(FString::Printf(TEXT("Binocular %s assembly, excluding hand and sleeve: %d triangles"),
            Side<0 ? TEXT("left") : TEXT("right"),Faces));
    }
#endif
    Hand(O+X*7.83,Z,-X,Side,OpticsRest,2.59);
}

void FModel::Flare()
{
    const FVector Breech(0.,0.,BarrelTip.Z);
    Turn(Grip,Breech,X,{{-3.8,0},{-3.8,1.58},{-3.59,2.01},{-3.26,2.3},{2.25,2.3},
        {2.35,2.16},{2.44,2.21},{4.24,2.21},{4.69,2.12},{17.3,1.83},{17.95,1.71},
        {18.,1.61},{18.,1.29},{17.77,1.27}},Orange);
    Turn(Rubber,Breech,X,{{17.99,1.34},{17.92,1.21},{7.,1.21},{7.,0}});
    Rod(Steel,Breech-X*3.86,Breech-X*3.74,1.28);
    Rod(Brass,Breech-X*3.93,Breech-X*3.8,.82);
    for (double Axial : {2.2,15.87})
    {
        const double R=Axial<3. ? 2.31 : 1.94;
        Turn(Rubber,Breech,X,{{Axial,R-.17},{Axial,R},{Axial+.44,R},{Axial+.45,R-.17}});
    }
    const FVector Base(-1.6,0.,-5.8),Top(1.46,0.,6.86);
    Rod(Grip,Base,Top,1.84,Orange);
    Rod(Rubber,Base+Z*.6,Top-Z*3.8,1.88);
    Rod(Grip,Base-Z*.36,Base+Z*.58,2.07,Orange);
    Rod(Grip,{.5,0,5.9},{6.7,0,6.6},1.53,Orange);
    Rod(Steel,{5.41,-1.59,6.81},{5.41,1.59,6.81},.53);
    Rod(Rubber,{-2.88,0,7.85},{-4.34,0,10.92},.54);
    for (int32 I=0; I<5; ++I)
    {
        const FVector H(-4.3+.088*I,0.,10.88-.19*I);
        Rod(Steel,H-Y*.42,H+Y*.42,.105,FColor::White,12);
    }
    Rod(Rubber,{3.9,0,6.42},{3.59,0,4.87},.26);
    Rod(Rubber,{3.59,0,4.87},{4.08,0,3.54},.26);
    const FVector Guard[]={{1.66,0,2.69},{5.14,0,2.69},{5.94,0,3.3},{6.38,0,5.85}};
    for (int32 I=1; I<4; ++I) Rod(Grip,Guard[I-1],Guard[I],.35,Orange);
    Hand(FVector::ZeroVector,X,FVector(.235,0.,.972).GetSafeNormal(),1,FlareRest,1.82,EHold::Trigger);
}

// Shared by the steel skin and the granular load resting on it.
FVector Blade(double T,double U)
{
    const double V=U*U;
    return FVector(53.+T*(27.-8.7*V),U*(9.3+.8*FMath::Sin(T*UE_PI)),
        -2.72+3.1*V*(1.-.5*T)+3.6*T*T+.9*FMath::Exp(-28.*V)*(1.-T));
}

void FModel::Shovel()
{
    // D handle, ferrule and spring socket share the shaft axis.
    Rod(Grip,{-10,-6.,0},{-10,6.,0},1.5,Orange);
    Rod(Rubber,{-10,-4.8,0},{-10,4.8,0},1.58);
    for (double Sign : {-1.,1.})
    {
        Rod(Grip,{-10.,Sign*5.61,0},{-5.,Sign*5.61,0},1.34,Orange);
        Rod(Grip,{-5.36,Sign*5.61,0},{2.,Sign*.61,0},1.29,Orange);
        Rod(Steel,{-10.,Sign*6.67,0},{-10.,Sign*6.99,0},.47);
    }
    Rod(Grip,X,X*9.,1.89,Orange);
    Rod(Grip,X*8.,X*49.,1.59,Navy,48);
    for (double A : {9.,38.}) Rod(Grip,X*A,X*(A+.72),1.69,Gold);
    Turn(Rubber,{},X,{{15.,1.53},{15.15,1.75},{15.5,1.84},{30.,1.84},{30.4,1.75},{30.55,1.55}},
        FColor::White,128,16);
    Rod(Rubber,X*41.,X*42.5,1.99);
    Rod(Steel,X*42.,X*52.,1.85);
    Rod(Steel,X*50.,FVector(60.,0.,-1.6),1.62);
    Rod(Brass,{45.,0.,1.65},{45.,0.,2.01},.44);
    // Stamped concave steel blade. The rolled heel flattens into a
    // sharpened edge. Sharing edge positions keeps the blade watertight.
    auto& M=Parts[Steel];
    constexpr int32 Rows=22, Columns=44;
    for (int32 Side : {-1,1})
    {
        for (int32 I=0; I<=Rows; ++I)
        {
            const double T=double(I)/Rows;
            for (int32 J=0; J<=Columns; ++J)
            {
                const double U=2.*J/Columns-1.;
                const auto DT=Blade(T+.001,U)-Blade(T-.001,U);
                const auto DU=Blade(T,U+.001)-Blade(T,U-.001);
                const FVector Normal=FVector::CrossProduct(DT,DU).GetSafeNormal();
                const double Edge=FMath::Max(T,FMath::Abs(U));
                const double Thickness=.16*(1.-FMath::SmoothStep(.93,1.,Edge));
                const int32 A=M.Vertices.Num(),B=A-Columns-1;
                M.Vertices.Add(Blade(T,U)+Normal*(Side*Thickness));
                M.Normals.Add(Normal*Side);
                M.UV.Emplace(T,.5+.5*U);
                M.Colors.Add(FColor::White);
                if (!I || !J) continue;
                if (Side>0) M.Faces.Append({B-1,B,A-1,B,A,A-1});
                else M.Faces.Append({B-1,A-1,B,B,A-1,A});
            }
        }
    }
    for (double Sign : {-1.,1.})
    {
        Rod(Steel,Blade(0.,Sign*.09),Blade(0.,Sign*.98),.47);
        Rod(Rubber,Blade(0.,Sign*.28),Blade(0.,Sign*.97),.59);
    }
    Hand(X*23.,Z,-X,-1,SpadeRest,1.84,EHold::Shaft);
    Hand(-X*10.,X,-Y,1,SpadeRest,1.58,EHold::Handle);
}

// Keep the shoulders fixed relative to the eye. The grip and fingers turn
// with the spade, but the arm must not wind around the shaft during a cast.
void PoseSleeves(UProceduralMeshComponent& Spade,const FTransform& Pose)
{
    constexpr int32 Sides=FSurface::SleeveSides;
    auto* Section=Spade.GetProcMeshSection(Sleeves);
    const FVector Left(-9.,-19.,-34.);
    if (Section)
    {
        // The centre of the first ring identifies the unchanged rest pose
        // even while the player turns the camera.
        const auto& V=Section->ProcVertexBuffer;
        if (Pose.TransformPosition((V[0].Position+V[Sides/2].Position)*.5).Equals(Left,.0001)) return;
    }
    FSurface Cloth;
    for (int32 Side : {-1,1})
    {
        const FVector Wrist=Side<0 ? ShaftWrist : HandleWrist;
        const FVector Hand=Pose.TransformPosition(Wrist);
        const FVector Shoulder(Left.X,Side*19.,Left.Z);
        const FVector Reach=Shoulder-Hand;
        // Solve the arm in the shoulder/wrist plane. The pole keeps each
        // elbow low and outboard when the shaft rolls through the release.
        const FVector Axis=Reach.GetSafeNormal();
        const double Span=FMath::Max(4.,Reach.Size());
        const double Along=.5*(Span+(33.*33.-35.*35.)/Span);
        const FVector Pole=FVector::VectorPlaneProject(FVector(-7.,Side*16.,-24.),Axis).GetSafeNormal();
        const FVector Elbow=Hand+Axis*Along+Pole*FMath::Sqrt(FMath::Max(0.,33.*33.-Along*Along));
        Cloth.Sleeve(Pose.InverseTransformPosition(Shoulder),Pose.InverseTransformPosition(Elbow),
                     Wrist,Side<0 ? -X : -Y);
    }
    if (!Section)
    {
        ApplySection(Cloth,Spade,Sleeves);
        Spade.SetMaterial(Sleeves,Spade.GetMaterial(Grip));
        return;
    }
    for (int32 I=0; I<Cloth.Vertices.Num(); ++I)
    {
        const int32 Next=(I+1)%Sides ? I+1 : I+1-Sides;
        const FVector Along=Cloth.Vertices[Next]-Cloth.Vertices[I];
        Section->ProcVertexBuffer[I].Tangent.TangentX=FVector::VectorPlaneProject(Along,Cloth.Normals[I]).GetSafeNormal();
    }
    Spade.UpdateMeshSection(Sleeves,Cloth.Vertices,Cloth.Normals,{},{},{});
}

FTransform OpticsPose(int32 Side,double Lift)
{
    const double Raise=FMath::SmoothStep(0.,.75,Lift);
    const double Fold=FMath::SmoothStep(0.,.55,Lift);
    const FQuat Hinge(X,Side*FMath::DegreesToRadians(-6.*(1.-Fold)));
    const FQuat Facing=FQuat::Slerp(OpticsRest.GetRotation(),FQuat::Identity,Raise);
    const FVector Offset=FMath::Lerp(OpticsRest.GetLocation(),FVector(4.,0.,0.),Raise);
    return FTransform(Facing*Hinge,Offset+Facing.RotateVector(Bridge-Hinge.RotateVector(Bridge)));
}
}

FTransform USailingHandTools::SpadePose(double T,const Sailing::Sand::FStroke& Scoop)
{
    // Let the wrists lead the drive, catch the weight, then roll the lip
    // toward the actual spoil site. All offsets vanish at both loop ends.
    const auto Pulse=[T](double Begin,double Peak,double End)
    { return FMath::SmoothStep(Begin,Peak,T)-FMath::SmoothStep(Peak,End,T); };
    const double Wind=Pulse(0.,.155,.37);
    const double Push=FMath::SmoothStep(.16,.40,T)-FMath::SmoothStep(.445,.65,T);
    const double Bite=Pulse(.4,.456,.555)*Scoop.Load;
    const double Weight=Scoop.Load*(.65+.35*Scoop.Damp);
    const double Lever=Pulse(.43,.515,.625)*Weight;
    const double Raise=Pulse(.445,.617,.82);
    const double Release=Scoop.ReleasePhase();
    const double Cast=Pulse(Release-.101,Release+.108,.94);
    const double Roll=Pulse(Release-.076,Release+.113,.925);
    const double Follow=Pulse(.74,.857,1.);
    const double Recover=Pulse(.862,.935,1.);
    const double Side=Scoop.Side;
    const FRotator Rotate(-8.*Wind+8.*Push-4.2*Bite-2.1*Lever+14.*Raise+7.*Cast-4.*Follow+1.4*Recover,
        -5.*Wind-7.25*Push-4.*Raise+(21.*Side+1.6*Scoop.Twist)*Cast+5.*Side*Follow-1.2*Side*Recover,
        -7.*Wind+18.*Push+22.*Raise+7.*Lever+(21.+40.*Side)*Roll+6.*Follow-3.*Recover);
    const FVector Offset(-7.*Wind+16.*Push+2.*Bite-4.*Lever-8.*Raise+(1.+8.*Scoop.Forward)*Cast-4.*Follow,
        4.*Wind-6.*Raise+(8.*Side-6.)*Cast+2.*Side*Follow,
        3.*Wind+3.*Push-2.4*Bite-3.*Lever+6.*Raise+(4.+1.2*Scoop.Twist)*Cast-3.*Follow+Recover);
    return FTransform(SpadeRest.Rotator()+Rotate,SpadeRest.GetLocation()+Offset);
}

void USailingHandTools::PoseLoad(double T,const Sailing::Sand::FStroke& Scoop)
{
    constexpr int32 Rows=26, Across=22, Stride=Across+1, Count=(Rows+1)*Stride;
    const double Amount=Scoop.OnBlade(T);
    if (Amount<.003)
    {
        if (Spade->IsMeshSectionVisible(SandLoad)) Spade->SetMeshSectionVisible(SandLoad,false);
        return;
    }

    // Draw the moving skin in the blade's own section and projection.
    // The footprint narrows and slides across the steel as the wrists turn.
    const double Off=FMath::SmoothStep(Scoop.ReleasePhase(),Scoop.Phase(Scoop.Release()+Scoop.Pour()),T);
    LoadVertices.SetNumUninitialized(Count);
    LoadNormals.SetNumUninitialized(Count);
    TArray<FColor> Colors;
    Colors.Reserve(Count);
    for (int32 I=0; I<=Rows; ++I)
    {
        for (int32 J=0; J<=Across; ++J)
        {
            const double U=double(J)*2./Across-1., V=double(I)/Rows;
            const double Slip=FMath::SmoothStep(.52,Scoop.ReleasePhase()+.11,T);
            const double A=U*(.94-.60*Off)+Scoop.Side*(.12*Slip+.55*Off);
            const double B=.05+.93*V+Off*.19*(1.-V)+.047*Slip*FMath::Sin(UE_PI*V);
            const double Grain=FMath::Sin(19.*U+Scoop.Twist)*FMath::Cos(31.*V-2.*U);
            const double D=FMath::Square(U+.06*FMath::Sin(7.*V))+
                FMath::Square((V-.53)*2.02)+.047*Grain;
            const double H=FMath::Max(0.,1.-D);
            FVector P=Blade(B,A);
            P.Z+=.035+Amount*H*(6.1+.68*Grain+.63*FMath::Sin(8.*U+13.*V));
            LoadVertices[I*Stride+J]=P;
            Colors.Emplace(uint8(255.*Scoop.Damp),uint8(142.+99.*H+11.*Grain),0,255);
        }
    }
    for (int32 K=0; K<Count; ++K)
    {
        const int32 J=K%Stride;
        const FVector Along=LoadVertices[K+(K<Count-Stride ? Stride : 0)]-LoadVertices[K-(K>=Stride ? Stride : 0)];
        const FVector AcrossBlade=LoadVertices[K+(J<Across)]-LoadVertices[K-(J>0)];
        LoadNormals[K]=FVector::CrossProduct(Along,AcrossBlade).GetSafeNormal();
    }
    if (!Spade->GetProcMeshSection(SandLoad))
    {
        TArray<int32> Faces;
        TArray<FVector2D> UV;
        TArray<FProcMeshTangent> Tangents;
        for (int32 K=0; K<Count; ++K)
        {
            UV.Emplace(double(K/Stride)/Rows,double(K%Stride)/Across);
            Tangents.Emplace(FVector::VectorPlaneProject(X,LoadNormals[K]).GetSafeNormal(),false);
            if (K>=Stride && K%Stride)
                Faces.Append({K-Stride-1,K-Stride,K-1,K-Stride,K,K-1});
        }
        Spade->CreateMeshSection(SandLoad,LoadVertices,Faces,LoadNormals,UV,Colors,Tangents,false);
        Spade->SetMaterial(SandLoad,Finishes.Last());
    }
    else
    {
        auto& V=Spade->GetProcMeshSection(SandLoad)->ProcVertexBuffer;
        for (int32 K=0; K<Count; ++K)
            V[K].Tangent.TangentX=FVector::VectorPlaneProject(X,LoadNormals[K]).GetSafeNormal();
        Spade->UpdateMeshSection(SandLoad,LoadVertices,LoadNormals,{},Colors,{});
        if (!Spade->IsMeshSectionVisible(SandLoad)) Spade->SetMeshSectionVisible(SandLoad,true);
    }
}

USailingHandTools::USailingHandTools()
{
    for (const TCHAR* Name : {TEXT("ClimbHands"),TEXT("MarineRubber"),TEXT("MarineSteel"),
                              TEXT("SmokedGlazing"),TEXT("StationBrass"),TEXT("LooseSand")})
    {
        const ConstructorHelpers::FObjectFinder<UMaterialInterface> Material(
            *(FString(TEXT("/Game/Coastal/Materials/M_"))+Name));
        Finishes.Add(Material.Object);
    }
}

void USailingHandTools::BeginPlay()
{
    Super::BeginPlay();
#if WITH_EDITOR
    // The hand material is absent from the initial scene. Warm its shaders
    // during loading so equipping an item never shows the editor checker.
    if (FApp::CanEverRender())
    {
        Finishes[Grip]->EnsureIsComplete();
        if (Finishes.Last()) Finishes.Last()->EnsureIsComplete();
    }
#endif
}

UProceduralMeshComponent* USailingHandTools::Build(ESailingTool Tool,int32 Side)
{
    FModel Model;
    switch (Tool)
    {
        case ESailingTool::Binoculars: Model.Binocular(Side); break;
        case ESailingTool::Flare: Model.Flare(); break;
        case ESailingTool::Shovel: Model.Shovel(); break;
        default: return nullptr;
    }
    auto* Mesh=NewObject<UProceduralMeshComponent>(GetOwner());
    Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Mesh->SetCanEverAffectNavigation(false);
    Mesh->SetAbsolute(true,true,true);
    Mesh->SetOnlyOwnerSee(true);
    Mesh->SetHiddenInSceneCapture(true);
    Mesh->SetCastShadow(false);
    Mesh->SetVisibleInRayTracing(false);
    Mesh->SetFirstPersonPrimitiveType(EFirstPersonPrimitiveType::FirstPerson);
    for (int32 I=0; I<FinishCount; ++I)
    {
        if (Model.Parts[I].Faces.IsEmpty()) continue;
        ApplySection(Model.Parts[I],*Mesh,I);
        Mesh->SetMaterial(I,Finishes[I]);
    }
    Mesh->RegisterComponent();
    return Mesh;
}

FTransform USailingHandTools::Muzzle(const FVector& Eye,const FRotator& View)
{
    const FTransform Launch=FlareRest*FTransform(View,Eye);
    return FTransform(Launch.GetRotation(),Launch.TransformPosition(BarrelTip));
}

void USailingHandTools::Pose(FMinimalViewInfo& View,ESailingTool Tool,float Lift,float Stroke,
                            const Sailing::Sand::FStroke& Scoop,float ShovelDraw)
{
    const bool bOptics=Tool==ESailingTool::Binoculars && Lift<.75f;
    const bool bFlare=Tool==ESailingTool::Flare;
    const bool bSpade=Tool==ESailingTool::Shovel;
    if (bOptics && !LeftBarrel)
    {
        LeftBarrel=Build(Tool,-1);
        RightBarrel=Build(Tool,1);
    }
    if (bFlare && !Launcher) Launcher=Build(Tool,1);
    if (bSpade && (!Spade || !Spade->GetVisibleFlag()))
    {
        if (!Spade) Spade=Build(Tool,1);
        if (Finishes.Last() && FApp::CanEverRender())
            Finishes.Last()->SetForceMipLevelsToBeResident(false,false,6.f);
    }
    if (LeftBarrel)
    {
        LeftBarrel->SetVisibility(bOptics);
        RightBarrel->SetVisibility(bOptics);
    }
    if (Launcher) Launcher->SetVisibility(bFlare);
    if (Spade) Spade->SetVisibility(bSpade);
    if (!bOptics && !bFlare && !bSpade) return;
    const FTransform Camera(View.Rotation,View.Location);
    if (bOptics)
    {
        LeftBarrel->SetWorldTransform(OpticsPose(-1,Lift)*Camera);
        RightBarrel->SetWorldTransform(OpticsPose(1,Lift)*Camera);
    }
    if (bFlare) Launcher->SetWorldTransform(FlareRest*Camera);
    if (bSpade)
    {
        FTransform LocalPose=SpadePose(Stroke,Scoop);
        if (ShovelDraw<1.f)
        {
            const double D=ShovelDraw;
            const double Reach=1.-FMath::SmoothStep(0.,.82,D);
            const double Tip=1.-FMath::SmoothStep(.12,.92,D);
            const double Catch=FMath::SmoothStep(.51,.76,D)-FMath::SmoothStep(.76,1.,D);
            LocalPose.AddToTranslation(FVector(-17.*Reach+2.*Catch,16.*Reach-2.*Catch,-30.*Reach+2.3*Catch));
            LocalPose.SetRotation((LocalPose.Rotator()+FRotator(-42.*Tip+3.*Catch,26.*Reach,-36.*Tip+4.*Catch)).Quaternion());
        }
        Spade->SetWorldTransform(LocalPose*Camera);
        PoseSleeves(*Spade,LocalPose);
        PoseLoad(Stroke,Scoop);
    }
    View.bUseFirstPersonParameters=true;
    View.FirstPersonFOV=bFlare ? View.FOV : ToolFOV;
    View.FirstPersonScale=.21f;
    View.PerspectiveNearClipPlane=.5f;
}
