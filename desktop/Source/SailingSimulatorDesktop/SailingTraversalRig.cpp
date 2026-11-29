#include "SailingExplorer.h"

#include "Engine/World.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"
#include "SailingMegaIsland.h"
#include "SailingMeridianAudio.h"
#include "SailingTrial.h"

namespace
{
constexpr double Gravity=981.;
constexpr int32 LineSections=10, LineSides=5;
}

void USailingExplorer::PackTraversal()
{
    if (Traversal==ETraversal::Packed) return;
    Traversal=ETraversal::Packed;
    if (TraversalMesh) TraversalMesh->SetVisibility(false);
    const auto* Yacht=Cast<ASailingYachtPawn>(GetOwner());
    if (Yacht && Yacht->Meridian()) Yacht->Meridian()->IslandAudio()->SetTraversalAudio(0,LineEnd,0,Feet);
}

FString USailingExplorer::UseTraversalKit(const ASailingYachtPawn& Yacht,bool bGlider)
{
    auto* City=Yacht.Meridian();
    if (!City || !City->HasTraversalKit() || State!=ESkipperMode::Shore) return {};
    if ((!bGlider && (Traversal==ETraversal::Attached || Traversal==ETraversal::Casting)) ||
        (bGlider && Traversal==ETraversal::Gliding)) { PackTraversal();return {}; }
    if (bGlider)
    {
        const FVector Forward=FRotator(0,Yaw,0).Vector();
        if (Feet.Z-GroundAt(Feet,Feet.Z+28.)<85. && Feet.Z-GroundAt(Feet+Forward*230.,Feet.Z+35.)<135.)
            return TEXT("Open the glider above a drop");
        PackTraversal();
        Traversal=ETraversal::Gliding;bGrounded=false;bCrouched=false;
        Velocity+=Forward*270.;
        DrawTraversal();
        return {};
    }
    PackTraversal();
    const FVector Eye=GetComponentLocation();
    City->IslandAudio()->Event(TEXT("Gadget_GrappleCast"),Eye+GetForwardVector()*42.,.46f);
    FHitResult Hit;
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(MeridianClimbingAnchor),true,&Yacht);
    if (!GetWorld()->LineTraceSingleByChannel(Hit,Eye,Eye+GetForwardVector()*3900.,ECC_Visibility,Query) ||
        Hit.Distance<120. || Hit.ImpactPoint.Z<Feet.Z+95. || Hit.ImpactNormal.Z<-.25 ||
        (Hit.GetActor()!=City && (!Hit.Component.IsValid() || Hit.Component->Mobility!=EComponentMobility::Static)))
        return TEXT("Aim at a ledge or a rock within 39 m");
    LineEnd=Hit.ImpactPoint;
    PullTarget=LineEnd+Hit.ImpactNormal*(Hit.ImpactNormal.Z>.65 ? 8. : 48.)-
        FVector(0,0,Hit.ImpactNormal.Z>.65 ? 0. : 76.);
    CastDuration=LineDelay=FMath::Clamp(Hit.Distance/8700.,.075,.45);
    Traversal=ETraversal::Casting;
    DrawTraversal();
    return {};
}

void USailingExplorer::StepTraversal(const ASailingYachtPawn& Yacht,float Dt,FVector& Horizontal)
{
    auto* Audio=Yacht.Meridian()->IslandAudio();
    if (Traversal==ETraversal::Casting)
    {
        LineDelay-=Dt;
        if (LineDelay>0.) return;
        Traversal=ETraversal::Attached;
        Audio->Event(TEXT("Gadget_GrappleCatch"),LineEnd,.52f);
    }
    if (Traversal==ETraversal::Attached)
    {
        const FVector Delta=PullTarget-Feet;
        const double Range=Delta.Size();
        const FVector Tow=Delta.GetSafeNormal()*FMath::Min(1140.,Range*3.4);
        const FVector Side=MoveDirection()*105.;
        Horizontal=FMath::VInterpTo(Horizontal,FVector(Tow.X+Side.X,Tow.Y+Side.Y,0.),Dt,5.8);
        Velocity.Z=FMath::FInterpTo(Velocity.Z,Tow.Z,Dt,5.8)+Gravity*Dt;
        if (Tow.Z>38.) bGrounded=false;
        Audio->SetTraversalAudio(FMath::Clamp(Range/570.,.14,1.),LineEnd,0,Feet);
    }
    else if (Traversal==ETraversal::Gliding)
    {
        const double Dive=FMath::Clamp(-Pitch/65.,-.32,1.);
        const double Cruise=895.+Dive*410.;
        const FVector Course=FRotator(0,Yaw+Movement.Y*11.,0).Vector();
        Horizontal=FMath::VInterpTo(Horizontal,Course*Cruise,Dt,1.7);
        Velocity.Z=FMath::FInterpTo(Velocity.Z,-(180.+210.*Dive),Dt,2.)+Gravity*Dt;
        Audio->SetTraversalAudio(0,LineEnd,Horizontal.Size()*.01,GetComponentLocation());
    }
}

void USailingExplorer::DrawTraversal()
{
    if (!TraversalMesh)
    {
        TraversalMesh=NewObject<UProceduralMeshComponent>(GetOwner());
        TraversalMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        TraversalMesh->SetCanEverAffectNavigation(false);
        TraversalMesh->SetCastShadow(true);
        TraversalMesh->RegisterComponent();
        for (const auto& Pair : {TPair<int32,const TCHAR*>{0,TEXT("Rail")},{1,TEXT("Coral")},{2,TEXT("White")}})
            TraversalMesh->SetMaterial(Pair.Key,LoadObject<UMaterialInterface>(nullptr,*(FString(TEXT("/Game/MegaIsland/Materials/M_"))+Pair.Value)));
        for (int32 Stripe=0;Stripe<2;++Stripe)
        {
            TArray<FVector> Vertices,Normals;TArray<int32> Triangles;
            for (int32 Rib=-7;Rib<7;++Rib)
            {
                if ((FMath::Abs(Rib)%5==2)!=(Stripe==1)) continue;
                const int32 First=Vertices.Num();
                for (int32 Across : {Rib,Rib+1})
                {
                    const double Y=Across/7., Span=FMath::Abs(Y);
                    const double Leading=116.-Span*175.,Chord=145.-Span*74.;
                    for (int32 J=0;J<5;++J)
                    {
                        const double U=J*.25;
                        Vertices.Add({Leading-Chord*U,Y*235.,127.-53.*Span*Span+12.*FMath::Sin(UE_PI*U)-14.*U});
                        Normals.Add(FVector(-.09,Y*.3,1.).GetSafeNormal());
                    }
                }
                for (int32 J=0;J<4;++J)
                {
                    const int32 A=First+J;
                    Triangles.Append({A,A+5,A+1,A+1,A+5,A+6,A+1,A+5,A,A+6,A+5,A+1});
                }
            }
            TraversalMesh->CreateMeshSection(Stripe+1,Vertices,Triangles,Normals,{},{},{},false);
        }
    }
    TraversalMesh->SetVisibility(true);
    const bool bWing=Traversal==ETraversal::Gliding;
    TraversalMesh->SetMeshSectionVisible(1,bWing);
    TraversalMesh->SetMeshSectionVisible(2,bWing);
    TraversalMesh->SetMeshSectionVisible(0,!bWing);
    const FVector Pilot=Feet+FVector(0,0,EyeHeightCm);
    if (bWing)
    {
        TraversalMesh->SetWorldLocationAndRotation(Pilot,FRotator(-Pitch*.12,Yaw,-Movement.Y*14.));
        return;
    }
    const FRotator Facing(0,Yaw,0);
    const FVector Hand=Pilot+Facing.RotateVector(FVector(48,28,-36));
    TraversalMesh->SetWorldLocationAndRotation(Hand,FRotator::ZeroRotator);
    const FVector Full=LineEnd-Hand;
    const double Progress=Traversal==ETraversal::Casting ? FMath::Clamp(1.-LineDelay/CastDuration,.015,1.) : 1.;
    const FVector Tip=Full*Progress;
    const double Sag=FMath::Min(36.,Tip.Size()*(Traversal==ETraversal::Casting ? .037 : .009));
    FVector Side=FVector::CrossProduct(Tip.GetSafeNormal(),FVector::UpVector).GetSafeNormal();
    if (Side.IsNearlyZero()) Side=FVector::RightVector;
    TArray<FVector> V,N; TArray<int32> Indices;
    for (int32 I=0;I<=LineSections;++I)
    {
        const double T=double(I)/LineSections;
        const FVector Centre=Tip*T-FVector(0,0,4.*Sag*T*(1.-T));
        const FVector Up=FVector::CrossProduct(Side,Tip-FVector(0,0,4.*Sag*(1.-2.*T))).GetSafeNormal();
        for (int32 J=0;J<LineSides;++J)
        {
            const double Angle=J*UE_TWO_PI/LineSides;
            const FVector Radial=FMath::Cos(Angle)*Side+FMath::Sin(Angle)*Up;
            V.Add(Centre+.62*Radial);N.Add(Radial);
            if (I<LineSections)
            {
                const int32 A=I*LineSides+J,B=I*LineSides+(J+1)%LineSides;
                Indices.Append({A,B,A+LineSides,B,B+LineSides,A+LineSides});
            }
        }
    }
    if (TraversalMesh->GetProcMeshSection(0) && TraversalMesh->GetProcMeshSection(0)->ProcVertexBuffer.Num()==V.Num())
        TraversalMesh->UpdateMeshSection(0,V,N,{},{},{});
    else TraversalMesh->CreateMeshSection(0,V,Indices,N,{},{},{},false);
}
