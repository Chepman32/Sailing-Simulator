#include "SailingOrderTarget.h"

#include "SailingCrabs.h"
#include "SailingFinds.h"
#include "SailingMegaIsland.h"
#include "SailingTrial.h"

namespace Sailing
{
TOptional<FOrderTarget> OrderTarget(const ASailingYachtPawn& Yacht, Cargo::EItem Item)
{
    const auto* City = Yacht.Meridian();
    if (!City || !Yacht.HasCoralCoast()) return {};
    const FVector From = Yacht.WorldFocus();
    if (Item == Cargo::EItem::ShoreCrab)
    {
        FVector Crab;
        if (Yacht.Crabs().Nearest(false, From, Crab)) return FOrderTarget{Crab};

        // The player can be offshore, beyond both streaming rings. Aim just
        // inland on the nearest surveyed shore, not at an island's centre.
        FVector Beach = FVector::ZeroVector;
        double Best = DBL_MAX;
        for (const auto& Cay : Islands::Cays())
        {
            for (int32 I = 0; I < 24; ++I)
            {
                const FVector2D Sand = Cay.Rim(I * UE_TWO_PI / 24., -3.);
                const FVector Point = Meridian::At(Sand, Cay.Height(Sand, Cay.Distance(Sand)));
                const double D = FVector::DistSquared(From, Point);
                if (D < Best) { Beach = Point; Best = D; }
            }
        }
        if (const auto Home = Yacht.Crabs().OrderCrab(From, Beach))
            return FOrderTarget{*Home};
        return FOrderTarget{Beach, false, true};
    }

    if (Item != Cargo::EItem::SeaGlass && Item != Cargo::EItem::Nacre) return {};
    if (const auto Find = Yacht.Finds().OrderFind(Item, From)) return FOrderTarget{*Find};

    // Both orders accept bought stock. Use the same access test as Tab → 2.
    if (Cargo::AtQuay(From) || City->AtService(From)) return FOrderTarget{From, true};
    TOptional<FOrderTarget> Shop;
    double Best = DBL_MAX;
    for (const auto& Cay : Islands::Cays())
    {
        if (Cay.Service != EMeridianService::Market && Cay.Service != EMeridianService::Port &&
            Cay.Service != EMeridianService::Yard) continue;
        const FVector Point = Meridian::At(Cay.Counter() + FVector(0., -1.5, 1.44));
        const double D = FVector::DistSquared(From, Point);
        if (D >= Best || !City->AtService(Point)) continue;
        Best = D;
        Shop = FOrderTarget{Point, true};
    }
    return Shop;
}
}

#if WITH_DEV_AUTOMATION_TESTS
#include "Engine/Engine.h"
#include "GameFramework/PlayerController.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingPhoneOrderTargets, "Sailing.Phone.OrderTargets",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FSailingPhoneOrderTargets::RunTest(const FString&)
{
    auto* World = GEngine->GetCurrentPlayWorld();
    auto* Player = World ? World->GetFirstPlayerController() : nullptr;
    auto* Yacht = Player ? Player->GetPawn<ASailingYachtPawn>() : nullptr;
    if (!TestTrue(TEXT("Run on Coral Pass"), Yacht && Yacht->HasCoralCoast() && Yacht->Meridian())) return false;
    using namespace Sailing;
    using Cargo::EItem;
    TestFalse(TEXT("Unknown orders have no target"), OrderTarget(*Yacht, EItem::None).IsSet());
    for (const auto Item : {EItem::ShoreCrab, EItem::SeaGlass, EItem::Nacre})
    {
        const auto Point = OrderTarget(*Yacht, Item);
        if (!TestTrue(TEXT("Every order has a world destination"), Point.IsSet())) return false;
        const auto Same = OrderTarget(*Yacht, Item);
        TestTrue(TEXT("Looking again without moving or collecting keeps the pin"),
            Same && Same->PositionCm.Equals(Point->PositionCm) && Same->bShop == Point->bShop && Same->bArea == Point->bArea);
        if (Point->bShop)
            TestTrue(TEXT("The catalogue is available at the fallback"),
                Item != EItem::ShoreCrab && Cargo::Get(Item).Buy > 0 &&
                (Yacht->Meridian()->AtService(Point->PositionCm) || Cargo::AtQuay(Point->PositionCm)));
        if (Point->bArea) TestTrue(TEXT("Only a crab beach is an area"), Item == EItem::ShoreCrab);
        AddInfo(FString::Printf(TEXT("%s at %s (shop %d, area %d)"), Cargo::Get(Item).Name,
            *Point->PositionCm.ToString(), int32(Point->bShop), int32(Point->bArea)));
    }
    // Probe distant, unstreamed shore patches without moving the player.
    for (const auto Item : {EItem::SeaGlass, EItem::Nacre})
    {
        TOptional<FVector> Site;
        for (const auto& Cay : Islands::Cays())
        {
            const FVector Pier = Meridian::At(Cay.Pier());
            if (FVector::DistSquared(Pier, Yacht->CoastalViewLocation()) < FMath::Square(25000.)) continue;
            Site = Yacht->Finds().OrderFind(Item, Pier);
            if (Site) break;
        }
        TestTrue(TEXT("A remote physical order site matches the requested habitat"),
            Site && (Item == EItem::SeaGlass ? Site->Z >= -16. : Site->Z <= -105.));
    }
    return true;
}
#endif
