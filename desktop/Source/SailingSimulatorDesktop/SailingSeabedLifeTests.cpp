#if WITH_DEV_AUTOMATION_TESTS

#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "SailingCrabs.h"
#include "SailingExplorer.h"
#include "SailingIslandCoast.h"
#include "SailingMooringComponent.h"
#include "SailingSeabed.h"
#include "SailingTrial.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSeabedLifeTest,"Sailing.Seabed.Habitats",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::NonNullRHI | EAutomationTestFlags::EngineFilter)

bool FSeabedLifeTest::RunTest(const FString&)
{
    using namespace Sailing::Meridian;
    auto* World=GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
    auto* Player=World ? World->GetFirstPlayerController() : nullptr;
    auto* Yacht=Player ? Player->GetPawn<ASailingYachtPawn>() : nullptr;
    if (!TestNotNull(TEXT("Coral Pass yacht"),Yacht)) return false;
    auto* Bottom=Yacht->FindComponentByClass<USailingSeabed>();
    if (!TestNotNull(TEXT("Seabed population"),Bottom)) return false;
    TArray<UInstancedStaticMeshComponent*> Growth;
    for (TActorIterator<AActor> It(World); It; ++It)
    {
        TInlineComponentArray<UInstancedStaticMeshComponent*> Components(*It);
        for (auto* Component : Components)
            if (Component->ComponentHasTag(TEXT("SailingSeabedGrowth"))) Growth.Add(Component);
    }
    if (!TestEqual(TEXT("Each habitat mesh has a live instance batch"),Growth.Num(),5)) return false;
    const FVector Sites[]={At({BerthU[4]-12.5,QuayV-FloatSetbackM},-3.7),
        At({-257.,-565.},-12.6), At({22.,-464.},-12.1), FVector(-15470.,53050.,-2160.)};
    auto& Explorer=Yacht->Explorer();
    Yacht->ToggleExplorer();
    ON_SCOPE_EXIT { if (Explorer.Away()) Yacht->ToggleExplorer(); };
    for (int32 I=0; I<UE_ARRAY_COUNT(Sites); ++I)
    {
        const FVector Place=Sites[I];
        FVector Sand, Normal;
        if (!TestTrue(TEXT("The habitat samples actual ground, including beneath the pontoon"),
            Sailing::Seabed::HabitatGround(*Yacht,FVector2D(Place),Sand,Normal) && Sand.Z< -180.)) continue;
        Bottom->Advance(Sand+FVector(0,0,120.));
        int32 Plants=0, Urchins=0, Reefs=0;
        for (const auto* Mesh : Growth)
        {
            TestFalse(TEXT("Sea life adds no collision to swim passages or hull clearance"),Mesh->IsQueryCollisionEnabled());
            const FName Name=Mesh->GetStaticMesh()->GetFName();
            const bool bReef=Name==TEXT("SM_ReefCoral") || Name==TEXT("SM_ReefHead");
            for (int32 Instance=0; Instance<Mesh->GetInstanceCount(); ++Instance)
            {
                FTransform Pose;
                if (!Mesh->GetInstanceTransform(Instance,Pose,true)) continue;
                const FVector Root=Pose.GetLocation();
                if (bReef && Sailing::InPortWater(FVector2D(Root)*.01))
                {
                    AddError(TEXT("A coral colony crosses the dredged port limits"));
                    return false;
                }
                if (FVector::DistSquared2D(Root,Place)>FMath::Square(1390.)) continue;
                if (bReef) ++Reefs;
                else if (Name==TEXT("SM_RockUrchin")) ++Urchins;
                else ++Plants;
            }
        }
        AddInfo(FString::Printf(TEXT("Site %d has %d algal patches, %d urchins and %d reef instances nearby"),I,Plants,Urchins,Reefs));
        TestTrue(TEXT("Multiple plant patches surround the diver"),Plants>=6);
        TestTrue(TEXT("The offshore site has a reef community"),I!=3 || Reefs>=3);
        Explorer.Arrive(*Yacht,Sand+FVector(0,0,120.),false);
        Yacht->Crabs().Advance(*Yacht,.145f);
        FVector Crab;
        TestTrue(TEXT("Live crabs use the same bed as the diver at all four sites"),
            Yacht->Crabs().Nearest(true,Sand,Crab) && FVector::Dist(Sand,Crab)<1200.);
    }
    return true;
}

#endif
