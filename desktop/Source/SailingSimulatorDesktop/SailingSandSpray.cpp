#include "SailingSandSpray.h"
#include "SailingHandTools.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
constexpr int32 Sides=7, Body=Sides*2+2, Specks=3, Stride=Body+4*Specks, Crumbs=14;
constexpr double Slide=.065;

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
    FirstImpact=S.Release()+.315;
    Settled=FirstImpact+.235;
    auto& Grains=GetProcMeshSection(0)->ProcVertexBuffer;
    for (int32 I=0; I<Count; ++I)
    {
        auto& C=Clumps[I];
        const bool bSpill=I<Crumbs;
        const double Fraction=bSpill ? double(I)/Crumbs : double(I-Crumbs)/(Count-Crumbs);
        C.Delay=bSpill ? S.Release()*(.56+.48*Fraction) : S.Release()+Fraction*S.Pour();
        C.Flight=bSpill ? .26+Random.FRand()*.082 : .315+(I==Crumbs ? 0. : Random.FRand()*.051);
        C.Radius=FMath::Sqrt(S.Load)*(bSpill ? .16+.36*Random.FRand() :
            .19+FMath::Square(Random.FRand())*(1.12+.20*S.Damp));
        C.Spin=Random.FRandRange(-10.f,10.f);
        const FTransform Spade=USailingHandTools::SpadePose(S.Phase(C.Delay),S);
        const FVector Lip=bSpill ? FVector(62.+Random.FRand()*9.,I%2 ? 8.6 : -8.6,1.) :
            FVector(67.+Random.FRandRange(-6.f,6.f)+S.Forward*6.,5.6*S.Side+Random.FRandRange(-3.f,3.f),2.1);
        C.LocalLip=Spade.TransformPosition(Lip);
        C.Origin=View.TransformWorldToFirstPerson(Camera.TransformPosition(C.LocalLip),true)-Start;
        const double Scatter=bSpill ? 14. : Motion.PileRadius*(.11+.73*FMath::Sqrt(Fraction));
        const double Angle=Random.FRand()*UE_TWO_PI;
        FVector Aim=(bSpill ? Start : Landing)+Scatter*FVector(FMath::Cos(Angle),FMath::Sin(Angle),0.);
        Aim.Z=Ground.Bounds.Origin.Z;
        FHitResult Hit;
        C.End=Ground.LineTraceComponent(Hit,Aim+Up,Aim-Up,Query) ? Hit.ImpactPoint : Start;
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
                C.Origin=View.TransformWorldToFirstPerson(Lip,true)-Start;
            }
        }
        const double Flight=FMath::Min(Time,C.Flight);
        FVector Centre=FMath::Lerp(C.Origin,C.End,Flight/C.Flight);
        Centre.Z+=.5*Gravity*Flight*(C.Flight-Flight);
        const double Settle=FMath::SmoothStep(0.,Slide,After);
        Centre+=(C.End-C.Origin).GetSafeNormal2D()*Settle*C.Radius*1.4;
        if (After>-.04 && Ground)
        {
            // The crest continues rising during the short roll. Follow
            // the actual triangle instead of vanishing at a preset height.
            FHitResult Hit;
            const FVector Up(0,0,45.);
            const FVector P=Start+Centre;
            if (Ground->LineTraceComponent(Hit,P+Up,P-Up,Query))
                Centre.Z+=FMath::SmoothStep(-.04,0.,After)*(Hit.ImpactPoint.Z-Start.Z-C.End.Z);
        }
        Centre.Z+=C.Radius*(.44+Settle*(1.-Settle)*1.75);
        const double Radius=C.Radius*(1.-Settle)*FMath::SmoothStep(0.,.024,Time);
        const FQuat Turn(FVector(.6,.8,0.),Time*C.Spin);
        for (int32 K=0; K<Body; ++K)
        {
            const FVector Offset=Turn.RotateVector(GrainPoint(I,K));
            Positions[I*Stride+K]=Centre+Offset*Radius;
            Normals[I*Stride+K]=Offset.GetSafeNormal();
        }
        // A small fraction breaks away in the slipstream. Flecks fan out
        // around the arc then join their parent on the moving surface.
        const double U=Flight/C.Flight;
        const double Split=4.*U*(1.-U);
        const FVector Velocity=(C.End-C.Origin)/C.Flight+FVector(0,0,Gravity*(.5*C.Flight-Flight));
        for (int32 J=0; J<Specks; ++J)
        {
            const FVector Offset=Turn.RotateVector(GrainPoint(I,J+Sides))*(1.4+J);
            const FVector Grain=Centre+Split*(Offset-Velocity*(.008+.009*J));
            const double Size=FMath::Min(.205,Radius*.29)*Split;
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
