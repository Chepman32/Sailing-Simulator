#include "SailingExplorer.h"
#include "SailingMegaIsland.h"
#include "SailingMeridianAudio.h"
#include "SailingTrial.h"
#include "Engine/World.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"

namespace
{
// Ladder space is centimetres, facing inland. The origin is the top edge of the deck.
constexpr double RailX=-18., RailY=29., CrownZ=57., Bend=22., LandingX=81., ClimbDuration=2.85;
struct FRing { FVector Center; double Width, Depth; };

struct FSurface
{
    TArray<FVector> Vertices,Normals;
    TArray<FVector2D> UV;
    TArray<FColor> Colors;
    TArray<int32> Faces;

    void Loft(TConstArrayView<FRing> Path,FVector Across,int32 Sides,FColor Color=FColor::White)
    {
        const int32 Base=Vertices.Num();
        for (int32 I=0; I<Path.Num(); ++I)
        {
            const FRing& R=Path[I];
            const FVector Axis=(Path[FMath::Min(I+1,Path.Num()-1)].Center-Path[FMath::Max(0,I-1)].Center).GetSafeNormal();
            const FVector V=FVector::CrossProduct(Axis,Across).GetSafeNormal();
            const FVector U=FVector::CrossProduct(V,Axis);
            for (int32 J=0; J<Sides; ++J)
            {
                const double A=UE_TWO_PI*J/Sides,C=FMath::Cos(A),S=FMath::Sin(A);
                Vertices.Add(R.Center+U*(R.Width*C)+V*(R.Depth*S));
                Normals.Add((U*(C/R.Width)+V*(S/R.Depth)).GetSafeNormal());
                Colors.Add(Color);
                UV.Emplace(double(J)/Sides,double(I)/(Path.Num()-1));
                if (I==0) continue;
                const int32 P=Base+(I-1)*Sides+J,Q=Base+(I-1)*Sides+(J+1)%Sides;
                Faces.Append({P,P+Sides,Q,Q,P+Sides,Q+Sides});
            }
        }
    }
    void Rod(FVector A,FVector B,double Radius,FVector Across)
    {
        const FRing RodRings[]={{A,Radius,Radius},{B,Radius,Radius}};
        Loft(RodRings,Across,12);
    }
    void Apply(UProceduralMeshComponent& Mesh,int32 Slot,bool bCollide=false) const
    {
        if (Mesh.GetProcMeshSection(Slot))
            Mesh.UpdateMeshSection(Slot,Vertices,Normals,UV,Colors,{});
        else Mesh.CreateMeshSection(Slot,Vertices,Faces,Normals,UV,Colors,{},bCollide);
    }
};

FVector Grip(double T,int32 Side,const FVector& Eye)
{
    const double Delay=Side>0 ? .075 : 0.;
    const double Reach=FMath::SmoothStep(.01+Delay,.17+Delay,T);
    const double Shift=FMath::SmoothStep(.27+Delay,.41+Delay,T);
    const double Over=FMath::SmoothStep(.50+Delay,.65+Delay,T);
    const double Release=FMath::SmoothStep(.77+Delay,.96+Delay,T);
    const double Angle=Over*UE_HALF_PI;
    FVector Hold(RailX+Bend*(1.-FMath::Cos(Angle)),Side*RailY,21.+36.*Shift+Bend*FMath::Sin(Angle));
    Hold.X-=3.8*FMath::Sin(UE_PI*Shift);
    const FVector From=Eye+FVector(16.,Side*24.,-43.);
    const FVector Down=Eye+FVector(5.,Side*27.,-66.);
    return FMath::Lerp(FMath::Lerp(From,Hold,Reach),Down,Release);
}

void DrawArm(FSurface& Surface,const FVector& Eye,const FVector& GripCenter,int32 Side,double Closure,double RailAngle)
{
    const FVector Out(0,Side,0);
    const FQuat GripFrame(FVector::RightVector,RailAngle);
    const auto Hand=[&](double X,double Y,double Z){return GripCenter+GripFrame.RotateVector({X,Side*Y,Z});};
    const FVector Wrist=Hand(-7.,2.5,-4.);
    const FVector Shoulder=Eye+FVector(-9.,Side*19.,-25.);
    const FVector Reach=Wrist-Shoulder;
    const double Distance=FMath::Max(Reach.Size(),.01);
    const FVector Axis=Reach/Distance;
    const FVector Hint=Out*.53-FVector::UpVector;
    const FVector Pole=(Hint-Axis*FVector::DotProduct(Hint,Axis)).GetSafeNormal();
    const double Upper=32.,Lower=27.,Span=FMath::Clamp(Distance,Upper-Lower+.01,Upper+Lower-.01);
    const double Along=(Upper*Upper-Lower*Lower+Span*Span)/(2.*Span);
    const FVector Elbow=Shoulder+Axis*Along+Pole*FMath::Sqrt(FMath::Max(0.,Upper*Upper-Along*Along));
    const FVector Fore=(Wrist-Elbow).GetSafeNormal();
    const FColor Sleeve(45,76,88),Cuff(199,119,53),Skin(194,136,101),Leather(68,56,48);
    const FRing Jacket[]={{Shoulder,8.4,9.3},{FMath::Lerp(Shoulder,Elbow,.53),7.1,7.7},
        {Elbow,6.4,6.2},{Elbow+Fore*4.,6.2,5.8},{FMath::Lerp(Elbow,Wrist,.66),4.8,4.3}};
    Surface.Loft(Jacket,FVector::RightVector,12,Sleeve);
    const FVector Seam=Jacket[4].Center;
    const FRing Hem[]={{Seam-Fore*1.3,4.99,4.55},{Seam,5.,4.56},{Seam+Fore*1.2,4.5,4.1}};
    Surface.Loft(Hem,FVector::RightVector,12,Cuff);
    const FRing Arm[]={{Seam,4.4,3.9},{Wrist-Fore*3.,3.6,2.65},{Wrist,3.45,2.6}};
    Surface.Loft(Arm,FVector::RightVector,12,Skin);
    const FVector FingerUp=GripFrame.GetAxisZ();
    const FRing Palm[]={{Wrist-Fore*.5,3.55,2.8},{Hand(-5.,3.,-2.),3.8,3.3},
        {Hand(-2.6,4.,1.8),3.85,3.0},{Hand(-1.4,4.1,4.),3.0,1.85}};
    Surface.Loft(Palm,FingerUp,12,Leather);
    // The four fingertips curl around the steel with the thumb in opposition.
    for (int32 Finger=0; Finger<4; ++Finger)
    {
        const double Z=4.2-Finger*1.92,Length=1.-.065*FMath::Abs(Finger-1);
        const FVector Knuckle=Hand(-1.4,4.,Z);
        const FVector Mid=Hand(3.*Length,3.7,Z+.13);
        const FVector Tip=Hand(4.9*Length,FMath::Lerp(5.8,-1.8,Closure),Z-.58);
        const FRing Digit[]={{Knuckle,1.12,1.15},{Mid,.99,1.03},{FMath::Lerp(Mid,Tip,.66),.91,.91},{Tip,.32,.34}};
        Surface.Loft(Digit,FingerUp,8,Skin);
    }
    const FRing Thumb[]={{Hand(-4.8,1.4,-1.),1.68,1.4},
        {Hand(-3.,-2.9,1.4),1.42,1.23},{Hand(.5,-4.2,2.2),1.12,1.12},{Hand(2.2,-3.9,1.8),.45,.50}};
    Surface.Loft(Thumb,FingerUp,9,Skin);
}

bool ClearLanding(UWorld& World,const USceneComponent& Ladder,FVector& Foot)
{
    const FTransform Frame=Ladder.GetComponentTransform();
    Foot=Frame.TransformPositionNoScale({LandingX,0,0});
    FCollisionQueryParams Query(SCENE_QUERY_STAT(PierLadderLanding),true);
    if (auto* Rails=Cast<UPrimitiveComponent>(&Ladder)) Query.AddIgnoredComponent(Rails);
    FHitResult Floor;
    if (!World.LineTraceSingleByChannel(Floor,Foot+FVector(0,0,24),Foot-FVector(0,0,24),ECC_Visibility,Query) ||
        Floor.ImpactNormal.Z<.72 || FMath::Abs(Floor.ImpactPoint.Z-Foot.Z)>15.) return false;
    Foot.Z=Floor.ImpactPoint.Z;
    const FVector Over=Foot+FVector(0,0,89.);
    return !World.SweepTestByChannel(Over-Frame.GetUnitAxis(EAxis::X)*112.,Over,FQuat::Identity,
        ECC_Pawn,FCollisionShape::MakeCapsule(23.,80.),Query);
}
}

void ASailingMegaIsland::AddPierLadder(FVector EdgeM,FVector2D Inland,USceneComponent* Float)
{
    auto* Ladder=NewObject<UProceduralMeshComponent>(this);
    Ladder->SetMobility(Float ? EComponentMobility::Movable : EComponentMobility::Static);
    Ladder->ComponentTags.Add(TEXT("PierLadder"));
    Ladder->SetCanEverAffectNavigation(false);
    Ladder->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
    Ladder->SetCollisionResponseToAllChannels(ECR_Ignore);
    Ladder->SetCollisionResponseToChannel(ECC_Pawn,ECR_Block);
    Ladder->SetCullDistance(30000.);
    Ladder->SetupAttachment(Float ? Float : GetRootComponent());
    Ladder->SetAbsolute(false,false,true);
    Ladder->SetWorldLocationAndRotation(Sailing::Meridian::At(EdgeM),FVector(Inland,0).Rotation());
    Ladder->SetMaterial(0,LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Coastal/Materials/M_MarineSteel")));
    Ladder->SetMaterial(1,LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Coastal/Materials/M_MarineRubber")));
    Ladder->SetMaterial(2,Finish(TEXT("Yellow")));
    if (PierLadders.Num())
    {
        for (int32 Slot=0;Slot<3;++Slot) Ladder->SetProcMeshSection(Slot,*PierLadders[0]->GetProcMeshSection(Slot));
    }
    else
    {
        FSurface Steel,Treads,Markings;
        for (double Y : {-RailY,RailY})
        {
            TArray<FRing> Tube;
            Tube.Add({{RailX,Y,-144},2.7,2.7});
            for (int32 I=0; I<=16; ++I)
            {
                const double A=UE_PI*I/16.;
                Tube.Add({{RailX+Bend*(1.-FMath::Cos(A)),Y,CrownZ+Bend*FMath::Sin(A)},2.7,2.7});
            }
            Tube.Add({{RailX+2.*Bend,Y,0},2.7,2.7});
            Steel.Loft(Tube,FVector::RightVector,14);
            for (double Z : {43.,49.}) Markings.Rod({RailX,Y,Z},{RailX,Y,Z+3.4},2.86,FVector::RightVector);
            Steel.Rod({RailX+2.*Bend,Y,0},{RailX+2.*Bend,Y,2.1},6.,FVector::RightVector);
        }
        for (double Z=-135.;Z<0.;Z+=30.)
        {
            Steel.Rod({RailX,-RailY,Z},{RailX,RailY,Z},2.2,FVector::ForwardVector);
            const FRing Tread[]={{{RailX,-24,Z},4.2,2.2},{{RailX,24,Z},4.2,2.2}};
            Treads.Loft(Tread,FVector::ForwardVector,12);
        }
        Steel.Apply(*Ladder,0,true);
        Treads.Apply(*Ladder,1);
        Markings.Apply(*Ladder,2);
    }
    Ladder->RegisterComponent();
    PierLadders.Add(Ladder);
}

USceneComponent* ASailingMegaIsland::NearbyPierLadder(const USailingExplorer& Explorer) const
{
    if (Explorer.Mode()!=ESkipperMode::Swim) return nullptr;
    const FVector Eye=Explorer.GetComponentLocation();
    USceneComponent* Choice=nullptr;
    double Nearest=215.*215.;
    for (const auto& Ladder : PierLadders)
    {
        const FVector P=Ladder->GetComponentTransform().InverseTransformPositionNoScale(Eye);
        if (P.X>-5. || P.X< -213. || FMath::Abs(P.Y)>115. || P.Z< -133. || P.Z>110.) continue;
        const double Distance=P.SizeSquared2D();
        if (Distance<Nearest) { Choice=Ladder;Nearest=Distance; }
    }
    return Choice;
}

void USailingExplorer::FoldClimbingArms()
{
    ClimbingLadder.Reset();
    if (ClimbingArms) ClimbingArms->SetVisibility(false);
}

bool USailingExplorer::StartPierClimb(const ASailingYachtPawn& Yacht,USceneComponent& Ladder)
{
    if (State!=ESkipperMode::Swim) return false;
    FVector Foot;
    if (!ClearLanding(*GetWorld(),Ladder,Foot)) return false;
    const FTransform Frame=Ladder.GetComponentTransform();
    ClimbStartEye=Frame.InverseTransformPositionNoScale(GetComponentLocation());
    const FVector Mount=Frame.TransformPositionNoScale({-63.,0.,ClimbStartEye.Z});
    FCollisionQueryParams Query(SCENE_QUERY_STAT(PierLadderApproach),true);
    if (GetWorld()->SweepTestByChannel(GetComponentLocation(),Mount,FQuat::Identity,ECC_Pawn,
        FCollisionShape::MakeSphere(17.),Query)) return false;
    ClimbStartView=GetComponentRotation();
    ClimbingLadder=&Ladder;
    ClimbTime=0.;
    bClimbReturning=false;
    Velocity=FVector::ZeroVector;
    ClearInput();
    if (!ClimbingArms)
    {
        ClimbingArms=NewObject<UProceduralMeshComponent>(GetOwner());
        ClimbingArms->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        ClimbingArms->SetCanEverAffectNavigation(false);
        ClimbingArms->SetVisibleInRayTracing(false);
        ClimbingArms->ComponentTags.Add(TEXT("ClimbingHands"));
        ClimbingArms->SetMaterial(0,LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Coastal/Materials/M_AircraftPaint")));
        ClimbingArms->RegisterComponent();
    }
    ClimbingArms->SetVisibility(true);
    State=ESkipperMode::PierLadder;
    StepPierClimb(Yacht,0.);
    return true;
}

void USailingExplorer::StepPierClimb(const ASailingYachtPawn& Yacht,float Dt)
{
    auto* Ladder=ClimbingLadder.Get();
    if (!Ladder)
    {
        FoldClimbingArms();
        EnterWater(Yacht,GetComponentLocation(),FVector::ZeroVector,0.);
        return;
    }
    const FTransform Frame(Ladder->GetComponentQuat(),Ladder->GetComponentLocation());
    const double Before=ClimbTime/ClimbDuration;
    FVector Foot;
    if (Before>=.69 && !bClimbReturning && !ClearLanding(*GetWorld(),*Ladder,Foot)) bClimbReturning=true;
    ClimbTime=FMath::Max(0.,ClimbTime+(bClimbReturning ? -Dt : Dt));
    const double T=FMath::Min(1.,ClimbTime/ClimbDuration);
    const double Mount=FMath::SmoothStep(0.,.20,T),Over=FMath::SmoothStep(.71,.98,T);
    const double Pull=FMath::SmoothStep(.15,.34,T)+FMath::SmoothStep(.34,.54,T)+FMath::SmoothStep(.54,.77,T);
    const double Sway=FMath::Sin((T-.13)*6.*UE_PI)*(Mount*(1.-Over));
    const FVector Local=FMath::Lerp(ClimbStartEye,FVector(-63.+(LandingX+63.)*Over,2.15*Sway,
        12.+54.*Pull-12.*Over),Mount);
    const double ViewPitch=-15.-24.*FMath::SmoothStep(.22,.74,T)+33.*Over;
    const FRotator Pose(FMath::Lerp(ClimbStartView.Pitch,ViewPitch,Mount),
        ClimbStartView.Yaw+Mount*FMath::FindDeltaAngleDegrees(double(ClimbStartView.Yaw),Frame.Rotator().Yaw),
        FMath::Lerp(ClimbStartView.Roll,1.15*Sway,Mount));
    SetWorldLocationAndRotation(Frame.TransformPosition(Local),Pose);
    Yaw=Pose.Yaw; Pitch=Pose.Pitch;
    Depth=FMath::Max(0.,Yacht.RenderedSurfaceHeightM(FVector2D(GetComponentLocation())*.01)-GetComponentLocation().Z*.01);
    FSurface Arms;
    for (int32 Side : {-1,1})
    {
        const double Delay=Side>0 ? .075 : 0.;
        const double Angle=UE_HALF_PI*FMath::SmoothStep(.50+Delay,.65+Delay,T)*(1.-Over);
        DrawArm(Arms,Local,Grip(T,Side,Local),Side,FMath::SmoothStep(.06,.22,T)*(1.-Over),Angle);
    }
    ClimbingArms->SetWorldTransform(Frame);
    Arms.Apply(*ClimbingArms,0);
    if (auto* City=Yacht.Meridian())
    {
        auto* Audio=City->IslandAudio();
        if (Before<.12 && T>=.12) Audio->Event(TEXT("Move_SwimStroke"),Frame.TransformPosition({-54.,0.,-40.}),.25f);
        for (int32 I=0; I<3; ++I)
        {
            const double Beat=.25+I*.20;
            if (Before<Beat && T>=Beat)
                Audio->Event(TEXT("Step_Metal"),Frame.TransformPosition({RailX,I%2 ? 12. : -12.,-75.+30.*I}),.23f+.04f*I);
        }
    }
    if (bClimbReturning && T<=0.)
    {
        FoldClimbingArms();
        EnterWater(Yacht,GetComponentLocation(),FVector::ZeroVector,0.);
        return;
    }
    if (T<1.) return;
    if (!ClearLanding(*GetWorld(),*Ladder,Foot)) { bClimbReturning=true;return; }
    FoldClimbingArms();
    State=ESkipperMode::Shore;
    StandAt(Foot,FVector::ZeroVector);
    SetWorldLocation(Foot+FVector(0.,0.,EyeHeightCm));
    if (auto* City=Yacht.Meridian()) City->IslandAudio()->Event(TEXT("Step_WoodPier"),Foot,.34f);
}
