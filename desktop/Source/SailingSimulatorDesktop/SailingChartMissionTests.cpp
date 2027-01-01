#if WITH_DEV_AUTOMATION_TESTS
#include "SailingChart.h"
#include "SailingMegaIsland.h"
#include "SailingTrial.h"

#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingMissionChartTest,"Sailing.Phone.MissionChart",
    EAutomationTestFlags::ClientContext|EAutomationTestFlags::EngineFilter)

bool FSailingMissionChartTest::RunTest(const FString&)
{
    auto* World=GEngine->GetCurrentPlayWorld();
    auto* Player=World ? World->GetFirstPlayerController() : nullptr;
    auto* Yacht=Player ? Player->GetPawn<ASailingYachtPawn>() : nullptr;
    if (!TestTrue(TEXT("Run on Coral Pass"),Yacht && Yacht->Meridian())) return false;

    FSailingChart Chart;
    Chart.Open(*World,*Yacht);
    const auto& Yard=Sailing::Islands::FirstStop(EMeridianService::Yard);
    const FVector2D Pier=Sailing::Meridian::OriginM+Yard.Pier();
    const FVector2D Link=Pier+FVector2D(.8,.3);
    Chart.SetMission(Link,TEXT("Workshop"),*Yacht);
    Chart.ClearMission();
    TestTrue(TEXT("A shop link bypasses snapping and survives mission completion"),
        Chart.HasWaypoint() && Chart.WaypointPosition()->Equals(Link) && Chart.WaypointLabel()==TEXT("Workshop"));

    const FVector Here=Yacht->WorldFocus()*.01;
    Chart.SetMission(FVector2D(Here),TEXT("Dive"),*Yacht,ESailingMission::Order,2,Here.Z-12.);
    TestTrue(TEXT("A submerged target directly below the player still has a distance"),
        Chart.MissionIndex()==2 && Chart.WaypointOffsetM(*Yacht).Equals(FVector(0,0,-12.),.001));
    Chart.SetWaypoint(Link,*Yacht);
    Chart.ClearMission();
    Chart.Track(*Yacht);
    TestTrue(TEXT("A manual click snaps to the pier and releases the previous diving target"),
        Chart.MissionKind()==ESailingMission::None && Chart.HasWaypoint() &&
        Chart.WaypointPosition()->Equals(Pier) && Chart.WaypointOffsetM(*Yacht).Z==0.);
    Chart.SetMission(Link,TEXT("Recovered"),*Yacht,ESailingMission::Cache,INDEX_NONE);
    Chart.Track(*Yacht);
    TestTrue(TEXT("An unavailable sonar site clears the course and landing preview"),
        !Chart.HasWaypoint() && !Chart.Arrival() && Chart.MissionKind()==ESailingMission::None);
    return true;
}
#endif
