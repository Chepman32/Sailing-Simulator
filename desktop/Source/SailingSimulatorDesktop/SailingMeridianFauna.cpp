#include "SailingMegaIsland.h"

#include "Animation/AnimSequence.h"
#include "Animation/AnimSingleNodeInstance.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "SailingBodyCollision.h"
#include "SailingExplorer.h"
#include "SailingTrial.h"

using namespace Sailing::Meridian;

void ASailingMegaIsland::BuildFauna()
{
    auto* Mesh=LoadObject<USkeletalMesh>(nullptr,TEXT("/Game/MegaIsland/People/Fauna/SK_Beagle"));
    BeagleWalk=LoadObject<UAnimSequence>(nullptr,TEXT("/Game/MegaIsland/People/Fauna/A_Beagle_Walk"));
    BeagleIdle=LoadObject<UAnimSequence>(nullptr,TEXT("/Game/MegaIsland/People/Fauna/A_Beagle_Idle"));
    if (!Mesh || !BeagleWalk || !BeagleIdle) return;
    for (FVector2D Centre : {FVector2D(-178.,-109.),FVector2D(212.,69.),FVector2D(-272.,-93.)})
    {
        auto& Dog=Beagles.AddDefaulted_GetRef();
        Dog.Centre=Centre;
        Dog.FootOffset=-Mesh->GetBounds().GetBox().Min.Z;
        Dog.Phase=Beagles.Num()*1.61;
        Dog.Mesh=NewObject<USkeletalMeshComponent>(this);
        Dog.Mesh->SetupAttachment(GetRootComponent());
        Dog.Mesh->SetSkeletalMeshAsset(Mesh);
        Dog.Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Dog.Mesh->SetCastShadow(true);
        Dog.Mesh->SetCanEverAffectNavigation(false);
        Dog.Mesh->SetVisibility(false);
        Dog.Mesh->RegisterComponent();
        Dog.Body=NewObject<UCapsuleComponent>(this);
        Dog.Body->SetupAttachment(Dog.Mesh);
        Dog.Body->InitCapsuleSize(29.,33.);
        Dog.Body->SetRelativeLocation(FVector(0.,0.,33.-Dog.FootOffset));
        Sailing::SetExplorerObstacle(*Dog.Body,false);
        Dog.Body->RegisterComponent();
    }
}

void ASailingMegaIsland::AdvanceFauna(const ASailingYachtPawn& Yacht,float Dt)
{
    const FVector Eye=Yacht.WorldFocus();
    for (FBeagle& Dog : Beagles)
    {
        const FVector2D Place=Dog.Centre+FVector2D(5.2*FMath::Cos(Dog.Phase),3.4*FMath::Sin(Dog.Phase));
        const double Z=SampleCoast(OriginM+Place).GroundM;
        const bool bVisible=FVector::DistSquared(At(Place,Z),Eye)<FMath::Square(7500.);
        if (!bVisible)
        {
            if (Dog.Mesh->IsVisible())
            {
                Dog.Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
                Dog.Mesh->SetVisibility(false);
                Dog.Mesh->SetComponentTickEnabled(false);
            }
            continue;
        }
        const FVector2D Heading(-5.2*FMath::Sin(Dog.Phase),3.4*FMath::Cos(Dog.Phase));
        const FVector Feet=At(Place,Z+.035);
        bool bWalk=FMath::Fmod(CityTime+Dog.Centre.X*.04+30.,13.)>2.6;
        const FVector Ahead=Feet+FVector(Heading.GetSafeNormal()*64.,28.);
        if (Yacht.Explorer().Mode()==ESkipperMode::Shore &&
            FVector::DistSquared(Ahead,Yacht.Explorer().ShoreFooting())<FMath::Square(80.)) bWalk=false;
        if (bWalk)
            bWalk=!Residents.ContainsByPredicate([&](const FResident& R)
            {
                return R.Agent!=INDEX_NONE && FVector::DistSquared(Ahead,At(Walkers[R.Agent].Position))<FMath::Square(82.);
            });
        if (bWalk)
        {
            const FCollisionQueryParams Query(SCENE_QUERY_STAT(MeridianFauna),true,this);
            bWalk=!GetWorld()->SweepTestByObjectType(Feet+FVector(0.,0.,31.),Ahead,FQuat::Identity,
                FCollisionObjectQueryParams(ECC_WorldStatic),FCollisionShape::MakeSphere(25.),Query);
        }
        if (bWalk) Dog.Phase=FMath::Fmod(Dog.Phase+Dt*.91/Heading.Size(),UE_DOUBLE_TWO_PI);
        Dog.Mesh->SetWorldLocationAndRotation(Feet+FVector(0.,0.,Dog.FootOffset),
            FRotator(0.,FVector(Heading,0.).Rotation().Yaw-90.,0.));
        auto* Animation=(bWalk ? BeagleWalk : BeagleIdle).Get();
        auto* Player=Dog.Mesh->GetSingleNodeInstance();
        if (!Player || Player->GetCurrentAsset()!=Animation) Dog.Mesh->PlayAnimation(Animation,true);
        if (!Dog.Mesh->IsVisible())
        {
            Dog.Mesh->SetVisibility(true);
            Dog.Mesh->SetComponentTickEnabled(true);
            Dog.Body->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
        }
    }
}
