#include "SailingPlume.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"

USailingPlume::USailingPlume()
{
    static const ConstructorHelpers::FObjectFinder<UMaterialInterface> Volume(TEXT("/Game/Coastal/Materials/M_DiffusingPlume"));
    static const ConstructorHelpers::FObjectFinder<UStaticMesh> Shape(TEXT("/Engine/BasicShapes/Sphere"));
    Material=Volume.Object;
    Sphere=Shape.Object;
}

void USailingPlume::Emit(FVector Origin,FVector Velocity,float RadiusCm,float Lifetime,float Density,FLinearColor Color,USceneComponent* Source)
{
    if (!Material || !Sphere) return;
    int32 Slot=Puffs.IndexOfByPredicate([](const FPuff& P){ return P.Age>=P.Lifetime; });
    if (Slot==INDEX_NONE)
    {
        if (Puffs.Num()>=30) return;
        Slot=Puffs.AddDefaulted();
        auto* Mesh=NewObject<UStaticMeshComponent>(GetOwner());
        Mesh->SetMobility(EComponentMobility::Movable);
        Mesh->SetStaticMesh(Sphere);
        Mesh->SetMaterial(0,Material);
        Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Mesh->SetCastShadow(false);
        Mesh->SetVisibleInRayTracing(false);
        Mesh->SetAffectDistanceFieldLighting(false);
        Mesh->SetAffectDynamicIndirectLighting(false);
        Mesh->SetCanEverAffectNavigation(false);
        Mesh->RegisterComponent();
        Meshes.Add(Mesh);
    }
    const FTransform Frame=Source ? Source->GetComponentTransform() : FTransform::Identity;
    Puffs[Slot]={Frame.InverseTransformPositionNoScale(Origin),Frame.InverseTransformVectorNoScale(Velocity),
        RadiusCm,Lifetime,Density,0.f,Random.FRandRange(0.f,127.f),Source};
    auto& Mesh=*Meshes[Slot];
    Mesh.SetWorldLocation(Origin);
    Mesh.SetWorldScale3D(FVector(RadiusCm/50.));
    Mesh.SetCustomPrimitiveDataFloat(1,Density);
    Mesh.SetCustomPrimitiveDataFloat(2,RadiusCm);
    Mesh.SetCustomPrimitiveDataFloat(3,Puffs[Slot].Seed);
    Mesh.SetCustomPrimitiveDataFloat(4,0.f);
    Mesh.SetCustomPrimitiveDataVector4(5,FVector4(Color.R,Color.G,Color.B,Color.A));
    Mesh.SetVisibility(true);
}

void USailingPlume::Advance(float Dt)
{
    for (int32 I=0; I<Puffs.Num(); ++I)
    {
        auto& Puff=Puffs[I];
        if (Puff.Age>=Puff.Lifetime) continue;
        auto& Mesh=*Meshes[I];
        Puff.Age+=Dt;
        const auto* Source=Puff.Source.Get();
        if (Puff.Age>=Puff.Lifetime || Puff.Source.IsStale() || (Source && !Source->IsVisible()))
        {
            Puff.Age=Puff.Lifetime;
            Mesh.SetVisibility(false);
            continue;
        }
        const float Progress=Puff.Age/Puff.Lifetime;
        const float Scale=1.f+2.1f*Progress;
        Puff.Origin+=Puff.Velocity*Dt;
        Puff.Velocity*=FMath::Exp(-.87f*Dt);
        const float Radius=Puff.Radius*Scale;
        Mesh.SetWorldLocation(Source ? Source->GetComponentTransform().TransformPositionNoScale(Puff.Origin) : Puff.Origin);
        Mesh.SetWorldScale3D(FVector(Radius/50.));
        Mesh.SetCustomPrimitiveDataFloat(1,Puff.Density*FMath::Square(1.f-Progress));
        Mesh.SetCustomPrimitiveDataFloat(2,Radius);
        Mesh.SetCustomPrimitiveDataFloat(4,Progress);
    }
}
