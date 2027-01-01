#include "SailingSandSpray.h"
#include "SailingHandTools.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
constexpr int32 Sides=7, Body=Sides*2+2, Specks=7, Stride=Body+4*Specks, Crumbs=24;
constexpr double Slide=.097;

// Project the view-model lip onto the same eye ray at arm's reach over
// the excavation. First-person depth compression would otherwise make
// the load drop almost vertically from the player's face.
FVector ReleasePoint(const FMinimalViewInfo& View,const FVector& Lip,const FVector& Start)
{
    const FVector Ray=View.TransformWorldToFirstPerson(Lip,true)-View.Location;
    const double Range=FMath::Clamp((View.Location.Z-Start.Z-37.)/FMath::Max(1.,-Ray.Z),1.,1.62);
    return View.Location+Ray*Range-Start;
}

// Two staggered rings with irregular shoulders, closed at both ends.
FVector GrainPoint(int32 I,int32 K)
{
    if (K>=2*Sides) return FVector(.09,0.,K==2*Sides ? .83 : -.71);
    const double A=(K%Sides+(K>=Sides ? .35 : 0.))*UE_TWO_PI/Sides;
    const double R=.86+.12*FMath::Sin(3.*A+I)+.08*FMath::Cos(2.*A-I*.4);
    return FVector(R*FMath::Cos(A),.78*R*FMath::Sin(A),
                   (K>=Sides ? -.36 : .39)+.09*FMath::Sin(2.*A+I));
}

const FVector SpeckCorners[]={{.81,.68,.77},{-.81,-.68,.77},{-.81,.68,-.77},{.81,-.68,-.77}};
}

USailingSandSpray::USailingSandSpray(const FObjectInitializer& ObjectInitializer)
    : Super(ObjectInitializer)
{
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> Sand(TEXT("/Game/Coastal/Materials/M_LooseSand"));
    SetMaterial(0,Sand.Object);
    SetCollisionEnabled(ECollisionEnabled::NoCollision);
    SetGenerateOverlapEvents(false);
    SetCanEverAffectNavigation(false);
    SetCastShadow(true);
    SetVisibility(false);
    SetVisibleInRayTracing(false);
}

void USailingSandSpray::BuildGrains()
{
    Positions.Init(FVector::ZeroVector,Count*Stride);
    Normals.Init(FVector::UpVector,Count*Stride);
    TArray<int32> Faces;
    TArray<FVector2D> UV;
    for (int32 I=0; I<Count; ++I)
    {
        const int32 V=I*Stride, Top=V+Sides*2;
        for (int32 K=0; K<Sides; ++K)
        {
            const int32 A=V+K,B=V+(K+1)%Sides;
            Faces.Append({A,Top,B, A,B,B+Sides, A,B+Sides,A+Sides, A+Sides,B+Sides,Top+1});
        }
        const FVector2D Patch(Random.FRand(),Random.FRand());
        for (int32 K=0; K<Body; ++K) UV.Add(Patch+FVector2D(GrainPoint(I,K))*.068);
        for (int32 J=0; J<Specks; ++J)
        {
            const int32 P=V+Body+J*4;
            Faces.Append({P,P+1,P+2, P,P+3,P+1, P,P+2,P+3, P+1,P+3,P+2});
            for (const FVector& Corner : SpeckCorners) UV.Add(Patch+FVector2D(Corner)*.012);
        }
    }
    CreateMeshSection(0,Positions,Faces,Normals,UV,{},{},false);
}

double USailingSandSpray::Height(const Sailing::Sand::FColumn& C,double Time) const
{
    // Let the shovel sweep from its tip to its heel. On the other side
    // of the rim, the crest lands first and the toe spreads out after it.
    const double Rise=C.bHeap ? FirstImpact : 0.;
    const double Span=C.bHeap ? .147 : Motion.Stroke.Release();
    const double T=(Time-Rise)/Span;
    const double Front=FMath::SmoothStep(.31*C.Lag,.69+.31*C.Lag,T);
    const double Rest=FMath::SmoothStep(.64,1.58,T);
    const double Delta=C.EndZ-C.StartZ;
    // Temporary, unsupported lips collapse back to the area-conserving shape.
    const double Lip=FMath::Clamp(C.RawDelta-Delta,-2.8,2.8);
    return C.StartZ+Front*(Delta+Lip*(1.-Rest));
}

void USailingSandSpray::Toss(UProceduralMeshComponent& Ground,FVector Eye,FVector Start,FVector Landing,
                             Sailing::Sand::FTransfer&& Transfer)
{
    Age=0.;
    Terrain=&Ground;
    Motion=MoveTemp(Transfer);
    const auto& S=Motion.Stroke;
    SetWorldLocation(Start);
    if (Positions.IsEmpty()) BuildGrains();
    const auto& V=Ground.GetProcMeshSection(0)->ProcVertexBuffer;
    GroundPositions.Reset(V.Num());
    for (const auto& Vertex : V) GroundPositions.Add(Vertex.Position);
    const auto& Frame=Ground.GetComponentTransform();

    // Apply just the view model's FOV correction, never the first-person
    // near-plane compression. The departing sand then has real world depth.
    FMinimalViewInfo View;
    View.Location=Eye;
    View.Rotation=(Start-Eye).Rotation();
    View.FirstPersonFOV=USailingHandTools::ToolFOV;
    if (const auto* PC=GetWorld()->GetFirstPlayerController(); PC && PC->PlayerCameraManager)
        View.FOV=PC->PlayerCameraManager->GetFOVAngle();
    const FTransform Camera(View.Rotation,Eye);
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(SandLanding),true);
    const FVector Up(0,0,Ground.Bounds.BoxExtent.Z+1.);
    const double Range=FVector::Dist2D(Start,Landing);
    const double Flight=.315+FMath::Min(.205,FMath::Max(0.,Range-75.)*.00078);
    FirstImpact=S.Release()+Flight;
    Settled=FirstImpact+.235;
    auto& Grains=GetProcMeshSection(0)->ProcVertexBuffer;
    for (int32 I=0; I<Count; ++I)
    {
        auto& C=Clumps[I];
        const bool bSpill=I<Crumbs;
        const double Fraction=bSpill ? double(I)/Crumbs : double(I-Crumbs)/(Count-Crumbs);
        const double Stream=FMath::Lerp(Fraction,FMath::SmoothStep(0.,1.,Fraction),.74*S.Damp);
        C.Delay=bSpill ? S.Release()*(.56+.48*Fraction) : S.Release()+Stream*S.Pour();
        C.Flight=bSpill ? .26+Random.FRand()*.082 : Flight+(I==Crumbs ? 0. : Random.FRand()*.059);
        Settled=FMath::Max(Settled,C.Delay+C.Flight+Slide);
        C.Radius=FMath::Sqrt(S.Load)*(bSpill ? (.16+.36*Random.FRand())*(1.-.48*S.Damp) :
            .21+FMath::Square(Random.FRand())*(1.06+.62*S.Damp));
        C.Spin=Random.FRandRange(-17.f,17.f)/(1.+C.Radius*.4);
        C.Drag=(.75-.39*S.Damp)/(.28+C.Radius);
        C.Bounce=(1.-.72*S.Damp)*Random.FRandRange(.24f,1.14f);
        const FTransform Spade=USailingHandTools::SpadePose(S.Phase(C.Delay),S);
        const FVector Lip=bSpill ? FVector(62.+Random.FRand()*9.,I%2 ? 8.6 : -8.6,1.) :
            FVector(65.+Random.FRandRange(-6.f,6.f)+S.Forward*6.,(4.7+3.8*Stream)*S.Side+Random.FRandRange(-2.f,2.f),2.1);
        C.LocalLip=Spade.TransformPosition(Lip);
        C.Origin=ReleasePoint(View,Camera.TransformPosition(C.LocalLip),Start);
        const double Scatter=bSpill ? 14. : Motion.PileRadius*(.09+(.87-.23*S.Damp)*FMath::Sqrt(Fraction));
        const double Angle=Random.FRand()*UE_TWO_PI;
        FVector Aim=(bSpill ? Start : Landing)+Scatter*FVector(FMath::Cos(Angle),FMath::Sin(Angle),0.);
        Aim.Z=Ground.Bounds.Origin.Z;
        FHitResult Hit;
        C.End=Ground.LineTraceComponent(Hit,Aim+Up,Aim-Up,Query) ? Hit.ImpactPoint : Start;
        const FVector Downhill=FVector::VectorPlaneProject(-FVector::UpVector,Hit.ImpactNormal);
        C.Roll=((Landing-Start).GetSafeNormal2D()*Random.FRandRange(.75f,3.8f)+Downhill*7.)*(1.-.65*S.Damp);
        const FVector Local=Frame.InverseTransformPosition(C.End);
        double Best=FMath::Square(Scatter+10.);
        double Rise=0.;
        for (const auto& Column : Motion.Columns)
        {
            const double D=FVector::DistSquared2D(V[Column.Index].Position,Local);
            if (D>=Best) continue;
            Best=D;
            Rise=Height(Column,C.Delay+C.Flight)-Column.StartZ;
        }
        C.End+=Frame.TransformVector(FVector(0,0,Rise))-Start;
        const FColor Tint(uint8(S.Damp*255.),Random.RandRange(207,255),0,255);
        for (int32 K=0; K<Stride; ++K) Grains[I*Stride+K].Color=Tint;
    }
}

void USailingSandSpray::AdvanceSurface(double Previous)
{
    auto* Ground=Terrain.Get();
    auto* Section=Ground ? Ground->GetProcMeshSection(0) : nullptr;
    if (!Section || GroundPositions.Num()!=Section->ProcVertexBuffer.Num()) return;
    if (Previous>Motion.Stroke.Release()*1.58 && Age<FirstImpact) return;
    for (const auto& C : Motion.Columns)
    {
        if (C.bHeap && Age<FirstImpact) continue;
        auto& V=Section->ProcVertexBuffer[C.Index];
        const double Span=C.bHeap ? .147 : Motion.Stroke.Release();
        const double T=(Age-(C.bHeap ? FirstImpact : 0.))/Span;
        const double Z=T>=1.58 ? C.EndZ : Height(C,Age);
        GroundPositions[C.Index].Z=Z;
        V.UV3.X=T>=1.58 ? C.EndOffset : C.StartOffset+(Z-C.StartZ);
        V.Normal=FMath::Lerp(C.StartNormal,C.EndNormal,FMath::SmoothStep(.1,1.14,T)).GetSafeNormal();
        V.Tangent.TangentX=FVector::VectorPlaneProject(FVector::ForwardVector,V.Normal).GetSafeNormal();
    }
    // Updates the existing Chaos triangle positions and render buffer together.
    Ground->UpdateMeshSection(0,GroundPositions,{},{},{},{});
}

void USailingSandSpray::AdvanceGrains(double Previous)
{
    bool bFlying=false;
    const double Gravity=-GetWorld()->GetGravityZ();
    const FVector Start=GetComponentLocation();
    auto* Ground=Terrain.Get();
    const auto* PC=GetWorld()->GetFirstPlayerController();
    const auto* Camera=PC ? PC->PlayerCameraManager.Get() : nullptr;
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(SandRoll),true);
    for (int32 I=0; I<Count; ++I)
    {
        auto& C=Clumps[I];
        const double Time=Age-C.Delay;
        const double After=Time-C.Flight;
        if (Time<=0. || After>=Slide)
        {
            for (int32 K=0; K<Stride; ++K) Positions[I*Stride+K]=FVector::ZeroVector;
            continue;
        }
        bFlying=true;
        if (Previous<=C.Delay && Camera)
        {
            // Track the wrist up to release only. Turning to look at the
            // heap must never drag already airborne grains along with it.
            const auto& View=Camera->GetCameraCacheView();
            if (View.bUseFirstPersonParameters && FVector::DistSquared(View.Location,Start)<FMath::Square(340.))
            {
                const FVector Lip=View.Location+View.Rotation.RotateVector(C.LocalLip);
                C.Origin=ReleasePoint(View,Lip,Start);
            }
        }
        const double Flight=FMath::Min(Time,C.Flight);
        // Analytic linear drag, with launch velocity chosen to reach the
        // intended pile. Small dry grains slow fastest. Frame-rate independent.
        const double Decay=FMath::Exp(-C.Drag*Flight);
        const double Duration=(1.-FMath::Exp(-C.Drag*C.Flight))/C.Drag;
        const FVector Fall(0.,0.,-Gravity/C.Drag);
        const FVector Launch=(C.End-C.Origin-Fall*C.Flight)/Duration;
        FVector Centre=C.Origin+Launch*((1.-Decay)/C.Drag)+Fall*Flight;
        const double Settle=FMath::SmoothStep(0.,Slide,After);
        Centre+=C.Roll*(1.-FMath::Square(1.-Settle));
        if (After>-.04 && Ground)
        {
            // The crest continues rising during the short roll. Follow
            // the actual triangle instead of vanishing at a preset height.
            FHitResult Hit;
            const FVector Up(0,0,45.);
            const FVector P=Start+Centre;
            if (Ground->LineTraceComponent(Hit,P+Up,P-Up,Query))
                Centre.Z=FMath::Lerp(Centre.Z,Hit.ImpactPoint.Z-Start.Z,FMath::SmoothStep(-.04,0.,After));
        }
        const double Hop=FMath::Clamp(After/.078,0.,1.);
        Centre.Z+=C.Radius*.44+4.*C.Bounce*Hop*(1.-Hop);
        const double Radius=C.Radius*(1.-Settle)*FMath::SmoothStep(0.,.024,Time);
        const FQuat Turn(FVector(.6,.8,0.),Time*C.Spin+Settle*C.Roll.Size()/FMath::Max(.4,C.Radius));
        for (int32 K=0; K<Body; ++K)
        {
            const FVector Offset=Turn.RotateVector(GrainPoint(I,K));
            Positions[I*Stride+K]=Centre+Offset*Radius;
            Normals[I*Stride+K]=Offset.GetSafeNormal();
        }
        // Flecks leave the clump at different times. The lightest fall
        // behind it and settle short, instead of converging back in midair.
        const double U=Flight/C.Flight;
        const double Loose=1.-.55*Motion.Stroke.Damp;
        const FVector Along=FVector(Launch.X,Launch.Y,0.)*Duration;
        for (int32 J=0; J<Specks; ++J)
        {
            const double Fine=double((I*31+J*7)%23)/22.;
            const double Split=FMath::SmoothStep(.02+.19*Fine,.52+.32*Fine,U);
            const FVector Scatter=GrainPoint(I,J+Sides)*(1.5+.94*J);
            const FVector Drift=Scatter+FVector(0.,0.,(1.-U)*(2.+8.*Fine))-
                Along*(U*(.025+.13*Fine));
            const FVector Grain=Centre+Loose*Split*Drift;
            const double Size=FMath::Min(.32,Radius*(.34+.13*Fine))*Loose*
                FMath::SmoothStep(0.,.2,U)*(1.-FMath::SmoothStep(.83+.1*Fine,1.,U));
            for (int32 K=0; K<4; ++K)
            {
                const int32 Index=I*Stride+Body+J*4+K;
                Positions[Index]=Grain+SpeckCorners[K]*Size;
                Normals[Index]=SpeckCorners[K].GetSafeNormal();
            }
        }
    }
    if (bFlying) UpdateMeshSection(0,Positions,Normals,{},{},{});
    if (bFlying!=GetVisibleFlag()) SetVisibility(bFlying);
}

bool USailingSandSpray::Advance(double Dt)
{
    const double Previous=Age;
    Age+=Dt;
    AdvanceSurface(Previous);
    AdvanceGrains(Previous);
    if (Age<Settled) return true;
    Motion.Columns.Reset();
    GroundPositions.Reset();
    Terrain.Reset();
    return false;
}

void USailingSandSpray::Finish()
{
    if (Age<Settled) Advance(Settled-Age+.001);
}
