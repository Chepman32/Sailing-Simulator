#include "SailingDiveBuoy.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "SailingTrial.h"
#include "UObject/ConstructorHelpers.h"

ASailingDiveBuoy::ASailingDiveBuoy()
{
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.TickInterval = .10f;
    Float = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Marker"));
    SetRootComponent(Float);
    Float->SetMobility(EComponentMobility::Movable);
    Float->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Model(TEXT("/Game/Coastal/Meshes/SM_OceanBuoy"));
    Float->SetStaticMesh(Model.Object);
    if (Model.Object) Float->SetRelativeScale3D(FVector(115. / FMath::Max(1., Model.Object->GetBoundingBox().GetSize().Z)));
}
const FBoxSphereBounds& ASailingDiveBuoy::MarkerBounds() const { return Float->Bounds; }

void ASailingDiveBuoy::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (const auto* Yacht = Cast<ASailingYachtPawn>(GetOwner()))
    {
        const FVector Pos = GetActorLocation();
        const double Water = Yacht->RenderedSurfaceHeightM(FVector2D(Pos) * .01) * 100.;
        const double Keel = Float->GetStaticMesh() ? Float->GetStaticMesh()->GetBoundingBox().Min.Z * Float->GetComponentScale().Z : 0.;
        SetActorLocation({Pos.X, Pos.Y, Water - Keel - 24.});
    }
}
