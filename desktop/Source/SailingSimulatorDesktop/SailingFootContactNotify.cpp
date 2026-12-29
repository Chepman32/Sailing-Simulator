#include "SailingFootContactNotify.h"
#include "SailingMegaIsland.h"
#include "SailingMeridianAudio.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "SailingExplorer.h"
#include "SailingTrial.h"

void USailingFootContactNotify::Notify(USkeletalMeshComponent* Mesh,UAnimSequenceBase*,const FAnimNotifyEventReference&)
{
    auto* City=Mesh ? Cast<ASailingMegaIsland>(Mesh->GetOwner()) : nullptr;
    if (!City || !City->IslandAudio()->Ready() || !Mesh->IsVisible()) return;
    UWorld* World=City->GetWorld();
    const APlayerController* PC=World->GetFirstPlayerController();
    FVector Eye,Front,Right;
    const auto* Yacht=PC ? PC->GetPawn<ASailingYachtPawn>() : nullptr;
    if (!Yacht || Yacht->Explorer().DepthM()>.12f) return;
    PC->GetAudioListenerPosition(Eye,Front,Right);
    const FName Foot=bRight ? TEXT("foot_R") : TEXT("foot_L");
    const FVector Feet=Mesh->DoesSocketExist(Foot) ? Mesh->GetSocketLocation(Foot) : Mesh->GetComponentLocation();
    if (FVector::DistSquared(Eye,Feet)>FMath::Square(1350.)) return;
    FHitResult Hit;
    FCollisionQueryParams Query(SCENE_QUERY_STAT(MeridianFootNotify),true);
    Query.bReturnPhysicalMaterial=true;Query.bReturnFaceIndex=true;Query.AddIgnoredComponent(Mesh);
    if (World->LineTraceSingleByChannel(Hit,Feet+FVector(0,0,90),Feet-FVector(0,0,120),ECC_Visibility,Query))
    {
        const double Depth=100.*Yacht->RenderedSurfaceHeightM(FVector2D(Hit.ImpactPoint)*.01)-Hit.ImpactPoint.Z;
        City->IslandAudio()->Step(Hit.ImpactPoint,int32(USailingExplorer::GroundFootSurface(Hit,Depth)),.54f);
    }
}
