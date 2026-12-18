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
constexpr double RailX=-21., RailY=30.5, CrownZ=65., Bend=23., RailBottom=-385., RungSpace=30.;
constexpr double LadderLandingX=81., MantleLandingX=73.;
// Include the 2.24 m east plinth during ascent. The current eye-to-lip
// distance still limits the grab, independent of the height at takeoff.
constexpr double ShoreMantleReach=116., ShoreMantleMinRise=56., ShoreMantleMaxRise=230.;
constexpr double MantleEyeClearance=14., MantleHandSpacing=26., UpperArmLength=32., ForearmLength=27.;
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
    void Rounded(TConstArrayView<FRing> Shape,FVector Across,int32 Sides,FColor Color)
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
                    FMath::Lerp(A.Width,B.Width,U),FMath::Lerp(A.Depth,B.Depth,U)});
        }
        Smooth.Add(Shape.Last());
        Loft(Smooth,Across,Sides,Color);
    }
    void Apply(UProceduralMeshComponent& Mesh,int32 Slot,bool bCollide=false) const
    {
        if (Mesh.GetProcMeshSection(Slot))
            Mesh.UpdateMeshSection(Slot,Vertices,Normals,UV,Colors,{});
        else Mesh.CreateMeshSection(Slot,Vertices,Faces,Normals,UV,Colors,{},bCollide);
    }
};

FVector RailGrip(double T,int32 Side,const FVector& Eye,double InitialHeight,int32 Pulls)
{
    const double Delay=Side>0 ? .038 : 0.;
    const double Reach=FMath::SmoothStep(.020+Delay,.15+Delay,T);
    const double Progress=FMath::Clamp((T-.14)/.59,0.,1.)*Pulls;
    const double Beats=FMath::Max(0.,(Progress-(Side>0 ? .59 : 0.))*.5);
    const double Completed=FMath::FloorToDouble(Beats);
    const double Catch=Completed+FMath::SmoothStep(.08,.43,Beats-Completed);
    const double High=FMath::Min(CrownZ,InitialHeight+Catch*2.*RungSpace);
    const double Over=FMath::SmoothStep(.68+Delay,.81+Delay,T);
    const double Release=FMath::SmoothStep(.82+Delay,.97+Delay,T);
    const double Angle=Over*UE_HALF_PI;
    const FVector Hold(RailX+Bend*(1.-FMath::Cos(Angle)),Side*RailY,
        FMath::Lerp(High,CrownZ,Over)+Bend*FMath::Sin(Angle));
    const FVector From=Eye+FVector(16.,Side*24.,-43.);
    const FVector Down=Eye+FVector(5.,Side*27.,-66.);
    return FMath::Lerp(FMath::Lerp(From,Hold,Reach),Down,Release);
}

void DrawArm(FSurface& Surface,const FVector& Eye,const FVector& GripCenter,int32 Side,double Closure,double Angle,bool bLedge=false)
{
    const FVector Out(0,Side,0);
    const FQuat GripFrame(FVector::RightVector,Angle);
    const auto Hand=[&](double X,double Y,double Z) {
        return GripCenter+GripFrame.RotateVector(bLedge ? FVector(X,-Side*Z,Y) : FVector(X,Side*Y,Z));
    };
    const FVector Wrist=Hand(-7.,2.5,-4.);
    const FVector Shoulder=Eye+FVector(-9.,Side*19.,bLedge ? -38. : -28.);
    const FVector Reach=Wrist-Shoulder;
    const double Distance=FMath::Max(Reach.Size(),.01);
    const FVector Axis=Reach/Distance;
    const FVector Hint=Out*.53-FVector::UpVector;
    const FVector Pole=(Hint-Axis*FVector::DotProduct(Hint,Axis)).GetSafeNormal();
    const double Upper=UpperArmLength, Lower=ForearmLength;
    const double Span=FMath::Clamp(Distance,Upper-Lower+.01,Upper+Lower-.01);
    const double Along=(Upper*Upper-Lower*Lower+Span*Span)/(2.*Span);
    const FVector Elbow=Shoulder+Axis*Along+Pole*FMath::Sqrt(FMath::Max(0.,Upper*Upper-Along*Along));
    const FVector Fore=(Wrist-Elbow).GetSafeNormal();
    const FColor Sleeve(51,78,88,54),Cuff(174,125,74,54),Skin(188,139,108,234),Leather(113,87,68,130);
    const FRing Jacket[]={{Shoulder,8.4,9.3},{FMath::Lerp(Shoulder,Elbow,.53),7.1,7.7},
        {Elbow,6.4,6.2},{Elbow+Fore*4.,6.2,5.8},{FMath::Lerp(Elbow,Wrist,.66),4.8,4.3}};
    Surface.Loft(Jacket,FVector::RightVector,12,Sleeve);
    const FVector Seam=Jacket[4].Center;
    const FRing Hem[]={{Seam-Fore*1.3,4.99,4.55},{Seam,5.,4.56},{Seam+Fore*1.2,4.5,4.1}};
    Surface.Loft(Hem,FVector::RightVector,12,Cuff);
    const FRing Arm[]={{Seam,4.4,3.9},{Wrist-Fore*3.,3.6,2.65},{Wrist,3.45,2.6}};
    Surface.Rounded(Arm,FVector::RightVector,14,Skin);
    const FVector FingerUp=bLedge ? GripFrame.GetAxisY() : GripFrame.GetAxisZ();
    const FRing Palm[]={{Wrist-Fore*.5,3.55,2.8},{Hand(-5.,3.,-2.),3.8,3.3},
        {Hand(-2.6,4.,1.8),3.85,3.0},{Hand(-1.4,4.1,4.),3.0,1.85}};
    Surface.Rounded(Palm,FingerUp,16,Leather);
    // The four fingertips curl around the steel with the thumb in opposition.
    for (int32 Finger=0; Finger<4; ++Finger)
    {
        const double Z=4.2-Finger*1.91;
        const double Lengths[]={.93,1.00,.95,.77};
        const double L=Lengths[Finger];
        const FRing Digit[]={
            {Hand(-1.65,3.7,Z),1.03,1.10},
            {Hand(1.36*L,FMath::Lerp(4.45,4.0,Closure),Z+.12),.97,.94},
            {Hand(3.31*L,FMath::Lerp(5.18,1.05,Closure),Z+.06),.81,.76},
            {Hand(4.70*L,FMath::Lerp(5.65,-1.32,Closure),Z-.14),.66,.53},
            {Hand(5.25*L,FMath::Lerp(5.69,-1.64,Closure),Z-.21),.12,.11}};
        Surface.Rounded(Digit,FingerUp,10,Skin);
    }
    const FRing Thumb[]={{Hand(-4.8,1.4,-1.),1.68,1.4},
        {Hand(-3.,-2.9,1.4),1.42,1.23},{Hand(.5,-4.2,2.2),1.12,1.12},{Hand(2.2,-3.9,1.8),.45,.50}};
    Surface.Rounded(Thumb,FingerUp,11,Skin);
}

FTransform NoScale(const USceneComponent& Component)
{
    return FTransform(Component.GetComponentQuat(),Component.GetComponentLocation());
}

bool FindClimbFloor(UWorld& World,const FCollisionQueryParams& Query,FVector& Foot,
    const UPrimitiveComponent* Support,double MinNormal=.72,int32 Instance=INDEX_NONE)
{
    FHitResult Floor;
    if (!World.LineTraceSingleByChannel(Floor,Foot+FVector(0,0,24),Foot-FVector(0,0,24),ECC_Visibility,Query) ||
        Floor.ImpactNormal.Z<MinNormal || FMath::Abs(Floor.ImpactPoint.Z-Foot.Z)>17. ||
        (Support && Floor.GetComponent()!=Support) ||
        (Instance!=INDEX_NONE && Floor.Item!=INDEX_NONE && Floor.Item!=Instance)) return false;
    Foot.Z=Floor.ImpactPoint.Z;
    return true;
}

bool ClearLanding(UWorld& World,const ASailingYachtPawn& Yacht,const FTransform& Frame,double X,FVector& Foot,
    const UPrimitiveComponent* Rail,const UPrimitiveComponent* Support=nullptr)
{
    Foot=Frame.TransformPositionNoScale({X,0,0});
    FCollisionQueryParams Query(SCENE_QUERY_STAT(PierLadderLanding),true);
    Query.AddIgnoredComponent(Cast<UPrimitiveComponent>(Yacht.GetRootComponent()));
    if (Rail) Query.AddIgnoredComponent(Rail);
    if (!FindClimbFloor(World,Query,Foot,Support)) return false;
    const FVector Over=Foot+FVector(0,0,89.);
    return !World.SweepTestByChannel(Over-Frame.GetUnitAxis(EAxis::X)*112.,Over,FQuat::Identity,
        ECC_Pawn,FCollisionShape::MakeCapsule(23.,80.),Query);
}

double MantlePull(double T,bool bFromShore)
{
    return bFromShore ? FMath::SmoothStep(.23,.54,T) : FMath::SmoothStep(.15,.59,T);
}

double MantleStand(double T)
{
    return FMath::SmoothStep(.68,1.,T);
}

double MantleBrace(double T)
{
    return FMath::SmoothStep(.12,.33,T)-FMath::SmoothStep(.46,.75,T);
}

double MantleReachHeight(double StartZ)
{
    return FMath::Clamp(StartZ,12.,58.);
}

FVector MantleEyeAt(const FVector& Start,double T,bool bFromShore,double StandingEye,double CrouchedEye)
{
    const double Reach=FMath::SmoothStep(0.,.22,T);
    const double Across=FMath::SmoothStep(bFromShore ? .46 : .38,.88,T);
    const double ReachZ=bFromShore ? FMath::Lerp(Start.Z,MantleReachHeight(Start.Z),Reach) : Start.Z;
    return FVector(FMath::Lerp(FMath::Lerp(Start.X,bFromShore ? -31. : -43.,Reach),MantleLandingX,Across),
        Start.Y*(1.-Reach)-3.6*MantleBrace(T),
        FMath::Lerp(ReachZ,CrouchedEye,MantlePull(T,bFromShore))+(StandingEye-CrouchedEye)*MantleStand(T));
}

struct FMantleHand
{
    FVector Centre;
    double Closure, Angle;
};

FMantleHand MantleHandAt(const FVector& Eye,double T,int32 Side,bool bFromShore)
{
    const double Delay=Side>0 ? (bFromShore ? .048 : .088) : 0.;
    FVector From=Eye+FVector(20.,Side*MantleHandSpacing,-47.);
    FVector Recover=Eye+FVector(5.,Side*30.,-81.);
    if (bFromShore)
    {
        // Bring the palm above the lip before it moves across the edge.
        From.X=FMath::Min(From.X,-6.);
        const double Raise=FMath::SmoothStep(.020+Delay,.15+Delay,T);
        From=FMath::Lerp(From,FVector(-8.,Side*MantleHandSpacing,8.),Raise);
        Recover.Z=FMath::Max(6.,Recover.Z);
    }
    const double Contact=FMath::SmoothStep((bFromShore ? .125 : .015)+Delay,(bFromShore ? .235 : .20)+Delay,T);
    const double Transfer=FMath::SmoothStep((bFromShore ? .34 : .45)+Delay,(bFromShore ? .51 : .66)+Delay,T);
    const double Release=FMath::SmoothStep((bFromShore ? .298 : .63)+Delay,(bFromShore ? .535 : .91)+Delay,T);
    const FVector Palm(3.+(Side>0 ? 27. : 10.)*Transfer,Side*MantleHandSpacing,(bFromShore ? 3.4 : 2.7)+2.4*Transfer);
    return {FMath::Lerp(FMath::Lerp(From,Palm,Contact),Recover,Release),
        Contact*(1.-Transfer),.17*(1.-Contact)-.14*Release};
}

bool DryMantleGrip(UWorld& World,const FCollisionQueryParams& Query,const FTransform& Frame,
    const UPrimitiveComponent& Support,int32 Instance=INDEX_NONE)
{
    for (int32 Side : {-1,1})
    {
        FVector Top=Frame.TransformPositionNoScale({8.,Side*MantleHandSpacing,0.});
        const double ExpectedZ=Top.Z;
        if (!FindClimbFloor(World,Query,Top,&Support,.78,Instance) || FMath::Abs(Top.Z-ExpectedZ)>5.) return false;
        const FVector Front=Frame.TransformPositionNoScale({-10.,Side*MantleHandSpacing,-5.});
        const FVector Back=Frame.TransformPositionNoScale({12.,Side*MantleHandSpacing,-5.});
        FHitResult Face;
        if (!World.LineTraceSingleByChannel(Face,Front,Back,ECC_Visibility,Query) || !Face.IsValidBlockingHit() ||
            Face.GetComponent()!=&Support || FMath::Abs(Face.ImpactNormal.Z)>.42 ||
            (Instance!=INDEX_NONE && Face.Item!=INDEX_NONE && Face.Item!=Instance)) return false;
    }
    return true;
}

bool DryMantleHandsClear(UWorld& World,const FCollisionQueryParams& Query,const FTransform& Frame,
    const FVector& From,const FVector& To,double Before,double After)
{
    for (int32 Side : {-1,1})
    {
        const FMantleHand A=MantleHandAt(From,Before,Side,true), B=MantleHandAt(To,After,Side,true);
        const FVector Shoulder=To+FVector(-9.,Side*19.,-38.);
        const FVector Wrist=B.Centre+FQuat(FVector::RightVector,B.Angle).RotateVector({-7.,Side*4.,2.5});
        if (FVector::DistSquared(Shoulder,Wrist)>FMath::Square(UpperArmLength+ForearmLength+1.) ||
            World.SweepTestByChannel(Frame.TransformPositionNoScale(A.Centre),Frame.TransformPositionNoScale(B.Centre),
                FQuat::Identity,ECC_Pawn,FCollisionShape::MakeSphere(2.),Query) ||
            World.LineTraceTestByChannel(Frame.TransformPositionNoScale(Shoulder),Frame.TransformPositionNoScale(Wrist),
                ECC_Pawn,Query)) return false;
    }
    return true;
}
}

void ASailingMegaIsland::AddPierLadder(FVector EdgeM,FVector2D Inland)
{
    auto* Ladder=NewObject<UProceduralMeshComponent>(this);
    Ladder->SetMobility(EComponentMobility::Static);
    Ladder->ComponentTags.Add(TEXT("PierLadder"));
    Ladder->SetCanEverAffectNavigation(false);
    Ladder->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
    Ladder->SetCollisionResponseToAllChannels(ECR_Ignore);
    Ladder->SetCollisionResponseToChannel(ECC_Pawn,ECR_Block);
    Ladder->SetCullDistance(30000.);
    Ladder->SetupAttachment(GetRootComponent());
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
            Tube.Add({{RailX,Y,RailBottom},2.7,2.7});
            for (int32 I=0; I<=16; ++I)
            {
                const double A=UE_PI*I/16.;
                Tube.Add({{RailX+Bend*(1.-FMath::Cos(A)),Y,CrownZ+Bend*FMath::Sin(A)},2.7,2.7});
            }
            Tube.Add({{RailX+2.*Bend,Y,0},2.7,2.7});
            Steel.Loft(Tube,FVector::RightVector,14);
            for (double Z : {43.,49.}) Markings.Rod({RailX,Y,Z},{RailX,Y,Z+3.4},2.86,FVector::RightVector);
            Steel.Rod({RailX+2.*Bend,Y,0},{RailX+2.*Bend,Y,2.1},6.,FVector::RightVector);
            for (double Z : {-310.,-215.,-119.,-37.})
            {
                Steel.Rod({RailX,Y,Z},{.1,Y,Z},2.2,FVector::UpVector);
                Steel.Rod({-2.2,Y,Z},{.4,Y,Z},5.35,FVector::UpVector);
            }
        }
        for (double Z=RailBottom+12.;Z<0.;Z+=RungSpace)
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
        if (P.X>-5. || P.X< -213. || FMath::Abs(P.Y)>104. || P.Z<RailBottom+33. || P.Z>110.) continue;
        const double Distance=P.SizeSquared2D();
        if (Distance<Nearest) { Choice=Ladder;Nearest=Distance; }
    }
    return Choice;
}

void USailingExplorer::FoldClimbingArms()
{
    ClimbSupport.Reset();
    MantleStartEyeHeight.Reset();
    if (ClimbingArms) ClimbingArms->SetVisibility(false);
}

void USailingExplorer::BeginPierMotion(USceneComponent& Support,const FTransform& Frame,double Duration,ESkipperMode Mode)
{
    ClimbStartEye=Frame.InverseTransformPositionNoScale(GetComponentLocation());
    ClimbStartView=GetComponentRotation();
    ClimbSupport=&Support;
    ClimbAnchor=Frame.GetRelativeTransform(NoScale(Support));
    ClimbTime=0.;
    ClimbDuration=Duration;
    bClimbReturning=false;
    PendingImpact=EntryGlide=WaterHopTime=0.;
    Velocity=FVector::ZeroVector;
    ClearInput();
    if (!ClimbingArms)
    {
        ClimbingArms=NewObject<UProceduralMeshComponent>(GetOwner());
        ClimbingArms->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        ClimbingArms->SetCanEverAffectNavigation(false);
        ClimbingArms->SetVisibleInRayTracing(false);
        ClimbingArms->ComponentTags.Add(TEXT("ClimbingHands"));
        ClimbingArms->SetMaterial(0,ClimbHandsMaterial);
        ClimbingArms->RegisterComponent();
    }
    ClimbingArms->SetVisibility(true);
    State=Mode;
}

bool USailingExplorer::StartPierClimb(const ASailingYachtPawn& Yacht,USceneComponent& Ladder)
{
    if (State!=ESkipperMode::Swim) return false;
    const FTransform Frame=NoScale(Ladder);
    FVector Foot;
    if (!ClearLanding(*GetWorld(),Yacht,Frame,LadderLandingX,Foot,Cast<UPrimitiveComponent>(&Ladder))) return false;
    const FVector Eye=GetComponentLocation();
    const double LocalZ=Frame.InverseTransformPositionNoScale(Eye).Z;
    const FVector Mount=Frame.TransformPositionNoScale({-63.,0.,LocalZ});
    FCollisionQueryParams Query(SCENE_QUERY_STAT(PierLadderApproach),true);
    Query.AddIgnoredComponent(Cast<UPrimitiveComponent>(Yacht.GetRootComponent()));
    if (GetWorld()->SweepTestByChannel(Eye,Mount,FQuat::Identity,ECC_Pawn,FCollisionShape::MakeSphere(17.),Query)) return false;
    BeginPierMotion(Ladder,Frame,FMath::Clamp(2.4-LocalZ/136.,3.1,5.25),ESkipperMode::PierLadder);
    StepPierClimb(Yacht,0.);
    return true;
}

void USailingExplorer::StepPierClimb(const ASailingYachtPawn& Yacht,float Dt)
{
    auto* Ladder=ClimbSupport.Get();
    if (!Ladder)
    {
        FoldClimbingArms();
        EnterWater(Yacht,GetComponentLocation(),FVector::ZeroVector,0.);
        return;
    }
    const FTransform Frame=NoScale(*Ladder);
    const auto* Rail=Cast<UPrimitiveComponent>(Ladder);
    const double Before=ClimbTime/ClimbDuration;
    FVector Foot;
    if (Before>=.70 && !bClimbReturning && !ClearLanding(*GetWorld(),Yacht,Frame,LadderLandingX,Foot,Rail))
        bClimbReturning=true;
    ClimbTime=FMath::Max(0.,ClimbTime+(bClimbReturning ? -Dt : Dt));
    const double T=FMath::Min(1.,ClimbTime/ClimbDuration);
    const double Mount=FMath::SmoothStep(0.,.17,T),Over=FMath::SmoothStep(.735,.985,T);
    const double InitialGrip=FMath::Clamp(ClimbStartEye.Z+11.,RailBottom+21.,CrownZ-45.);
    const int32 Pulls=FMath::Clamp(FMath::CeilToInt((CrownZ-InitialGrip)/RungSpace),4,13);
    const double Progress=FMath::Clamp((T-.10)/.655,0.,1.)*Pulls;
    const double Rung=FMath::FloorToDouble(Progress);
    const double Lift=(Rung+FMath::SmoothStep(.075,.88,Progress-Rung))/Pulls;
    const double Sway=FMath::Sin(Progress*UE_PI)*(Mount*(1.-Over));
    const FVector Local(FMath::Lerp(FMath::Lerp(ClimbStartEye.X,-62.,Mount),LadderLandingX,Over),
        ClimbStartEye.Y*(1.-Mount)+2.6*Sway,FMath::Lerp(ClimbStartEye.Z,139.,Lift)+(EyeHeight-139.)*Over);
    const double ViewPitch=13.-42.*FMath::SmoothStep(.44,.77,T)+19.*Over;
    const FRotator Pose(FMath::Lerp(ClimbStartView.Pitch,ViewPitch,Mount),
        ClimbStartView.Yaw+Mount*FMath::FindDeltaAngleDegrees(double(ClimbStartView.Yaw),Frame.Rotator().Yaw),
        FMath::Lerp(ClimbStartView.Roll,1.8*Sway,Mount));
    SetWorldLocationAndRotation(Frame.TransformPosition(Local),Pose);
    Yaw=Pose.Yaw; Pitch=Pose.Pitch;
    Depth=FMath::Max(0.,Yacht.RenderedSurfaceHeightM(FVector2D(GetComponentLocation())*.01)-GetComponentLocation().Z*.01);
    FSurface Arms;
    for (int32 Side : {-1,1})
    {
        const double Delay=Side>0 ? .038 : 0.;
        const double Angle=UE_HALF_PI*FMath::SmoothStep(.68+Delay,.81+Delay,T)*(1.-Over);
        DrawArm(Arms,Local,RailGrip(T,Side,Local,InitialGrip,Pulls),Side,
            FMath::SmoothStep(.06+Delay,.16+Delay,T)*(1.-Over),Angle);
    }
    ClimbingArms->SetWorldTransform(Frame);
    Arms.Apply(*ClimbingArms,0);
    if (auto* City=Yacht.Meridian())
    {
        auto* Audio=City->IslandAudio();
        if (Before<.10 && T>=.10) Audio->Event(TEXT("Move_SwimStroke"),Frame.TransformPosition({-54.,0.,ClimbStartEye.Z-43.}),.27f);
        for (int32 I=0; I<Pulls; ++I)
        {
            const double Beat=.17+.56*(I+.27)/Pulls;
            if (Before<Beat && T>=Beat)
                Audio->Event(TEXT("Step_Metal"),Frame.TransformPosition({RailX,I%2 ? 12. : -12.,InitialGrip-89.+RungSpace*I}),.26f);
        }
    }
    if (bClimbReturning && T<=0.)
    {
        FoldClimbingArms();
        EnterWater(Yacht,GetComponentLocation(),FVector::ZeroVector,0.);
        return;
    }
    if (T<1.) return;
    if (!ClearLanding(*GetWorld(),Yacht,Frame,LadderLandingX,Foot,Rail)) { bClimbReturning=true;return; }
    FoldClimbingArms();
    State=ESkipperMode::Shore;
    StandAt(Foot,FVector::ZeroVector);
    SetWorldLocation(Foot+FVector(0.,0.,EyeHeightCm));
    if (auto* City=Yacht.Meridian()) City->IslandAudio()->Event(TEXT("Step_Asphalt"),Foot,.37f);
}

bool USailingExplorer::TryPierMantle(const ASailingYachtPawn& Yacht)
{
    const FVector Eye=GetComponentLocation();
    const double Water=100.*Yacht.RenderedSurfaceHeightM(FVector2D(Eye)*.01);
    if (Eye.Z<Water-19.) return false;
    const FVector Looking=FRotator(0,Yaw,0).Vector();
    const FVector Forward=Movement.X>.15 ? MoveDirection().GetSafeNormal2D() : Looking;
    return TryMantle(Yacht,Forward,Water,false);
}

double USailingExplorer::MantleBodyDepth(double StartHeight,double LocalStartZ,double Progress)
{
    // When reaching down for a low edge, bend the legs while the feet keep
    // their height. The same capsule then follows the pull over the lip.
    const double Duck=FMath::Min(0.,MantleReachHeight(LocalStartZ)-LocalStartZ)*FMath::SmoothStep(0.,.22,Progress);
    return FMath::Lerp(StartHeight+Duck,CrouchEyeHeight,MantlePull(Progress,true))+
        (EyeHeight-CrouchEyeHeight)*MantleStand(Progress);
}

bool USailingExplorer::MantleSegmentClear(const FCollisionQueryParams& Query,FVector From,FVector To,
    double Before,double After,TOptional<double> StartHeight,double LocalStartZ) const
{
    if (!StartHeight)
        return !GetWorld()->SweepTestByChannel(From,To,FQuat::Identity,ECC_Pawn,
            FCollisionShape::MakeSphere(MantleEyeClearance),Query);

    const double FromDepth=MantleBodyDepth(*StartHeight,LocalStartZ,Before);
    const double ToDepth=MantleBodyDepth(*StartHeight,LocalStartZ,After);
    // The legs tuck during the pull. Sweep the taller capsule from the two
    // poses with its base at the height of the feet at each endpoint.
    constexpr double FloorClearance=4.;
    const double HalfHeight=.5*(FMath::Max(FromDepth,ToDepth)+CrownAboveEyeCm-FloorClearance);
    From.Z+=HalfHeight+FloorClearance-FromDepth;
    To.Z+=HalfHeight+FloorClearance-ToDepth;
    return !GetWorld()->SweepTestByChannel(From,To,FQuat::Identity,ECC_Pawn,
        FCollisionShape::MakeCapsule(BodyRadius,HalfHeight),Query);
}

bool USailingExplorer::TryMantle(const ASailingYachtPawn& Yacht,FVector Direction,double ReferenceZ,bool bFromShore)
{
    const FVector Eye=GetComponentLocation();
    const FVector Looking=FRotator(0,Yaw,0).Vector();
    FCollisionQueryParams Query(SCENE_QUERY_STAT(SailingMantle),true);
    Query.AddIgnoredComponent(Cast<UPrimitiveComponent>(Yacht.GetRootComponent()));
    TOptional<double> StartHeight;
    if (bFromShore) StartHeight=Eye.Z-Feet.Z;
    constexpr double ShoreProbes[]={55.,75.,95.,115.,135.,155.,175.}, PierProbes[]={26.,49.,73.,94.};
    const auto Heights=bFromShore ? MakeArrayView(ShoreProbes) : MakeArrayView(PierProbes);
    for (double Height : Heights)
    {
        const FVector From(Eye.X,Eye.Y,ReferenceZ+Height);
        FHitResult Ledge;
        if (!GetWorld()->LineTraceSingleByChannel(Ledge,From,From+Direction*(bFromShore ? ShoreMantleReach : 128.),
            ECC_Visibility,Query) || Ledge.bStartPenetrating || FMath::Abs(Ledge.ImpactNormal.Z)>.42) continue;
        auto* Support=Ledge.GetComponent();
        if (!Support || Support->GetCollisionResponseToChannel(ECC_Pawn)!=ECR_Block ||
            Support->IsSimulatingPhysics() || (!bFromShore && !Support->ComponentHasTag(TEXT("ClimbablePierDeck")))) continue;
        const FVector Inland=-Ledge.ImpactNormal.GetSafeNormal2D();
        if (FVector::DotProduct(Direction,Inland)<.47 || (!bFromShore && FVector::DotProduct(Looking,Inland)<.53)) continue;

        const FVector Probe=Ledge.ImpactPoint+Inland*(bFromShore ? 9. : MantleLandingX);
        const double Upper=ReferenceZ+(bFromShore ? ShoreMantleMaxRise+8. : 122.);
        const double Lower=ReferenceZ+(bFromShore ? ShoreMantleMinRise-4. : -9.);
        FHitResult Top;
        if (!GetWorld()->LineTraceSingleByChannel(Top,FVector(Probe.X,Probe.Y,Upper),FVector(Probe.X,Probe.Y,Lower),
            ECC_Visibility,Query) || Top.GetComponent()!=Support || Top.ImpactNormal.Z<.78 ||
            (Top.Item!=INDEX_NONE && Ledge.Item!=INDEX_NONE && Top.Item!=Ledge.Item)) continue;
        const double Rise=Top.ImpactPoint.Z-ReferenceZ;
        if (bFromShore)
        {
            if (Rise<ShoreMantleMinRise || Rise>ShoreMantleMaxRise ||
                // Wait for the shoulder to rise within arm's reach. At first
                // contact the wrist has to clear the lip as well as reach it.
                Top.ImpactPoint.Z<Feet.Z+18. || Top.ImpactPoint.Z>Eye.Z+15.) continue;
        }
        else if (Rise<4.) continue;

        const FTransform Frame(Inland.Rotation(),FVector(Ledge.ImpactPoint.X,Ledge.ImpactPoint.Y,Top.ImpactPoint.Z));
        FVector Foot;
        if (!ClearLanding(*GetWorld(),Yacht,Frame,MantleLandingX,Foot,nullptr,Support)) continue;
        if (bFromShore)
        {
            if (!DryMantleGrip(*GetWorld(),Query,Frame,*Support,Top.Item)) continue;
            const auto HasFooting=[&](FVector Offset)
            {
                FVector Edge=Foot+Frame.TransformVectorNoScale(Offset);
                return FindClimbFloor(*GetWorld(),Query,Edge,Support,.78,Top.Item) && FMath::Abs(Edge.Z-Foot.Z)<9.;
            };
            constexpr double Footprint=BodyRadius-3.;
            if (!HasFooting({Footprint,0,0}) || !HasFooting({-Footprint,0,0}) ||
                !HasFooting({0,Footprint,0}) || !HasFooting({0,-Footprint,0})) continue;
        }

        const FVector LocalStart=Frame.InverseTransformPositionNoScale(Eye);
        // Peak wrist extension can fall between the 10% and 15% poses.
        // Sample the initial reach at 1% intervals before committing to the
        // pull. A jump can then keep rising until both arms reach safely.
        const int32 ReachSamples=bFromShore ? 25 : 0;
        const int32 PathSamples=bFromShore ? ReachSamples+15 : 20;
        FVector Previous=LocalStart;
        double Before=0.;
        bool bPathClear=true;
        for (int32 I=1; I<=PathSamples; ++I)
        {
            const double T=I<=ReachSamples ? I*.01 : 1.-(PathSamples-I)*.05;
            const FVector Next=MantleEyeAt(LocalStart,T,bFromShore,EyeHeight,CrouchEyeHeight);
            if (!MantleSegmentClear(Query,Frame.TransformPosition(Previous),Frame.TransformPosition(Next),
                    Before,T,StartHeight,LocalStart.Z) ||
                (bFromShore && !DryMantleHandsClear(*GetWorld(),Query,Frame,Previous,Next,Before,T)))
            {
                bPathClear=false;
                break;
            }
            Previous=Next;
            Before=T;
        }
        if (!bPathClear) continue;

        const double Duration=FMath::Lerp(1.21,1.48,FMath::SmoothStep(bFromShore ? ShoreMantleMinRise : 32.,
            bFromShore ? ShoreMantleMaxRise : 104.,Rise));
        BeginPierMotion(*Support,Frame,Duration,ESkipperMode::PierMantle);
        MantleStartEyeHeight=StartHeight;
        StepMantle(Yacht,0.);
        return true;
    }
    return false;
}

void USailingExplorer::FallFromMantle(const ASailingYachtPawn& Yacht,double Progress)
{
    const FVector Eye=GetComponentLocation();
    if (!MantleStartEyeHeight)
    {
        FoldClimbingArms();
        EnterWater(Yacht,Eye,FVector::ZeroVector,0.);
        return;
    }

    const double BodyDepth=MantleBodyDepth(*MantleStartEyeHeight,ClimbStartEye.Z,Progress);
    FoldClimbingArms();
    State=ESkipperMode::Shore;
    StandAt(Eye-FVector(0,0,BodyDepth),FVector::ZeroVector);
    bGrounded=false;
    bStandWhenClear=bCrouched=!HasHeadroom(Feet,EyeHeight);
    EyeHeightCm=BodyDepth;
}

void USailingExplorer::StepMantle(const ASailingYachtPawn& Yacht,float Dt)
{
    const double Before=ClimbTime/ClimbDuration;
    auto* Support=Cast<UPrimitiveComponent>(ClimbSupport.Get());
    if (!Support || !Support->IsQueryCollisionEnabled() || Support->GetCollisionResponseToChannel(ECC_Pawn)!=ECR_Block)
    {
        FallFromMantle(Yacht,Before);
        return;
    }

    const bool bFromShore=MantleStartEyeHeight.IsSet();
    const FTransform Frame=ClimbAnchor*NoScale(*Support);
    FVector Foot;
    if ((bFromShore || Before>.43) && !bClimbReturning &&
        !ClearLanding(*GetWorld(),Yacht,Frame,MantleLandingX,Foot,nullptr,Support))
        bClimbReturning=true;
    const double Time=FMath::Clamp(ClimbTime+(bClimbReturning ? -Dt : Dt),0.,ClimbDuration);
    const double T=Time/ClimbDuration;
    const double Reach=FMath::SmoothStep(0.,.22,T), Stand=MantleStand(T), Brace=MantleBrace(T);
    const FVector Local=MantleEyeAt(ClimbStartEye,T,bFromShore,EyeHeight,CrouchEyeHeight);
    const double Tilt=FMath::SmoothStep(.20,.58,T)-FMath::SmoothStep(.67,.99,T);
    const double PitchUp=FMath::SmoothStep(.0,.19,T)-FMath::SmoothStep(.21,.40,T);
    const FRotator Pose(FMath::Lerp(ClimbStartView.Pitch,-7.,Reach)+16.*PitchUp-31.*Tilt,
        ClimbStartView.Yaw+Reach*FMath::FindDeltaAngleDegrees(double(ClimbStartView.Yaw),Frame.Rotator().Yaw),
        ClimbStartView.Roll*(1.-Reach)-4.6*Brace+1.4*(FMath::SmoothStep(.49,.66,T)-Stand));
    const FVector NextEye=Frame.TransformPosition(Local);
    FCollisionQueryParams Query(SCENE_QUERY_STAT(SailingMantlePath),true);
    Query.AddIgnoredComponent(Cast<UPrimitiveComponent>(Yacht.GetRootComponent()));
    if (bFromShore && !bClimbReturning && Before<.59 && !DryMantleGrip(*GetWorld(),Query,Frame,*Support))
    {
        bClimbReturning=true;
        return;
    }
    if (Dt>0. && (!MantleSegmentClear(Query,GetComponentLocation(),NextEye,Before,T,MantleStartEyeHeight,ClimbStartEye.Z) ||
        (bFromShore && !DryMantleHandsClear(*GetWorld(),Query,Frame,
            Frame.InverseTransformPosition(GetComponentLocation()),Local,Before,T))))
    {
        if (bClimbReturning) FallFromMantle(Yacht,Before);
        else bClimbReturning=true;
        return;
    }
    ClimbTime=Time;
    SetWorldLocationAndRotation(NextEye,Pose);
    Yaw=Pose.Yaw; Pitch=Pose.Pitch;
    Depth=bFromShore ? 0. : FMath::Max(0.,Yacht.RenderedSurfaceHeightM(FVector2D(NextEye)*.01)-NextEye.Z*.01);
    FSurface Arms;
    for (int32 Side : {-1,1})
    {
        const FMantleHand Hand=MantleHandAt(Local,T,Side,bFromShore);
        DrawArm(Arms,Local,Hand.Centre,Side,Hand.Closure,Hand.Angle,true);
    }
    ClimbingArms->SetWorldTransform(Frame);
    Arms.Apply(*ClimbingArms,0);
    if (auto* City=Yacht.Meridian(); City && !bFromShore)
    {
        auto* Audio=City->IslandAudio();
        if (Before<.08 && T>=.08) Audio->Event(TEXT("Move_SwimStroke"),Frame.TransformPosition({-52.,0.,-37.}),.36f);
        if (Before<.23 && T>=.23) Audio->Event(TEXT("Step_WoodPier"),Frame.TransformPosition({4.,-26.,0.}),.23f);
        if (Before<.72 && T>=.72) Audio->Event(TEXT("Step_WoodPier"),Frame.TransformPosition({51.,13.,0.}),.43f);
    }
    if (bClimbReturning)
    {
        if (T<=0.) FallFromMantle(Yacht,0.);
        return;
    }
    if (T<1.) return;
    if (!ClearLanding(*GetWorld(),Yacht,Frame,MantleLandingX,Foot,nullptr,Support)) { bClimbReturning=true; return; }
    const FVector StandingPosition=Foot+FVector(0,0,EyeHeight);
    if (bFromShore && !MantleSegmentClear(Query,NextEye,StandingPosition,1.,1.,MantleStartEyeHeight,ClimbStartEye.Z))
    {
        bClimbReturning=true;
        return;
    }
    FoldClimbingArms();
    State=ESkipperMode::Shore;
    StandAt(Foot,FVector::ZeroVector);
    GroundSupport=Support;
    SetWorldLocationAndRotation(StandingPosition,FRotator(Pitch,Yaw,0.));
}
