#if WITH_DEV_AUTOMATION_TESTS
#include "Camera/PlayerCameraManager.h"
#include "Components/BoxComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "InputKeyEventArgs.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "SailingPlayerController.h"
#include "SailingExplorer.h"
#include "SailingTrial.h"
#include "SailingVoyageSound.h"
#include "SailingViewportClient.h"
#include "SailingWallet.h"
#include "SailingLocalization.h"
#include "Slate/SceneViewport.h"
#include "UnrealClient.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingCrabStacksTest, "Sailing.Voyage.CrabStacks",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FSailingCrabStacksTest::RunTest(const FString&)
{
    auto* Wallet = NewObject<USailingWallet>(NewObject<UGameInstance>(GEngine));
    for (int32 Index = 0; Index < 101; ++Index)
    {
        Wallet->AddCrab(ESailingCrab::Shore);
        Wallet->AddCrab(ESailingCrab::Seabed);
    }
    using namespace Sailing::Cargo;
    TestEqual(TEXT("Four catch stacks share the hold with equipment"), Wallet->Occupied(), GearCount + 4);
    TestTrue(TEXT("Each habitat fills its own stacks up to 100"),
        Wallet->Slot(4).Item == EItem::ShoreCrab && Wallet->Slot(5).Item == EItem::SeabedCrab &&
        Wallet->Slot(4).Count == 100 && Wallet->Slot(5).Count == 100 && Wallet->Slot(6).Count == 1 && Wallet->Slot(7).Count == 1);
    TestEqual(TEXT("Selling 101 crabs from each habitat at 35 and 80"), Wallet->SellCrabs(), 11615);
    TestTrue(TEXT("The sale credits the wallet and clears only the catch"), Wallet->Balance() == 11615 && Wallet->Occupied() == GearCount);
    TestEqual(TEXT("A second sale cannot pay for the same crabs again"), Wallet->SellCrabs(), 0);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingCrabPickupTest, "Sailing.Voyage.CrabPickup",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::NonNullRHI | EAutomationTestFlags::EngineFilter)

bool FSailingCrabPickupTest::RunTest(const FString&)
{
    auto* World = GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
    auto* Player = World ? Cast<ASailingPlayerController>(World->GetFirstPlayerController()) : nullptr;
    auto* Yacht = Player ? Player->GetPawn<ASailingYachtPawn>() : nullptr;
    if (!TestNotNull(TEXT("A live yacht and its crab populations"), Yacht)) return false;
    auto& Explorer = Yacht->Explorer();
    auto& Crabs = Yacht->Crabs();
    const auto Tap = [Player](FKey Key) {
        Player->InputKey(FInputKeyEventArgs::CreateSimulated(Key, IE_Pressed, 1));
        Player->InputKey(FInputKeyEventArgs::CreateSimulated(Key, IE_Released, 0));
    };
    const auto Approach = [&](FVector Feet, bool bShore) {
        Explorer.Arrive(*Yacht, Feet, bShore);
        Player->PlayerCameraManager->UpdateCamera(0.0f);
        Crabs.Advance(*Yacht, .1f);
    };
    if (!Explorer.Away()) Tap(EKeys::T);
    for (bool bShore : {true, false})
    {
        const FVector Bank = bShore ? FVector(32000, 8200, 220) : FVector(1400, 1500, -170);
        const ESailingCrab Kind = bShore ? ESailingCrab::Shore : ESailingCrab::Seabed;
        Approach(Bank, bShore);
        FVector Crab;
        if (!TestTrue(TEXT("The habitat contains a live crab"), Crabs.Nearest(!bShore, Bank, Crab))) continue;
        Approach(Crab + FVector(-52., 0., bShore ? 0. : 60.), bShore);
        const int32 OldValue = Player->Wallet().CrabSaleValue();
        Explorer.SetWorldRotation(FRotator(65., 0., 0.));
        TestFalse(TEXT("Looking at the sky shows no collect prompt"), Explorer.Prompt(*Yacht).Contains(TEXT("Collect")));
        Tap(EKeys::E);
        TestEqual(TEXT("E cannot collect a hidden catch"), Player->Wallet().CrabSaleValue(), OldValue);
        Crabs.Nearest(!bShore, Crab, Crab);
        Explorer.SetWorldRotation((Crab + FVector(0, 0, 4.) - Explorer.GetComponentLocation()).Rotation());
        TestTrue(TEXT("A nearby crab shows the collect prompt"),
            FString(Explorer.Prompt(*Yacht)).Contains(TEXT("Collect")));
        if (!bShore)
        {
            const auto Batches = TInlineComponentArray<UInstancedStaticMeshComponent*>(Yacht);
            const auto* Batch = Batches.FindByPredicate([](const UInstancedStaticMeshComponent* Mesh) {
                return Mesh->GetStaticMesh() && Mesh->GetStaticMesh()->GetFName()==TEXT("SM_CrabBlue");
            });
            if (!TestNotNull(TEXT("Rendered seabed crabs"), Batch)) continue;
            FTransform Pose;
            int32 Instance = INDEX_NONE;
            for (int32 I=0; I<(*Batch)->GetInstanceCount(); ++I)
            {
                (*Batch)->GetInstanceTransform(I,Pose,true);
                if (!Pose.GetScale3D().IsNearlyZero() && FVector::DistSquared(Pose.GetLocation(),Crab)<4.)
                { Instance=I; break; }
            }
            if (!TestTrue(TEXT("Located the swimming diver's crab in the rendered mesh"),Instance!=INDEX_NONE)) continue;
            const FVector Leg(-11.,49.,2.);
            Approach(Pose.TransformPosition(Leg)+FVector(14.,0.,34.),false);
            (*Batch)->GetInstanceTransform(Instance,Pose,true);
            const FVector Tip = Pose.TransformPosition(Leg), Eye = Explorer.GetComponentLocation();
            Explorer.SetWorldRotation((Tip-Eye).Rotation());
            AActor* Obstacle=World->SpawnActor<AActor>();
            auto* Wall=NewObject<UBoxComponent>(Obstacle);
            Obstacle->SetRootComponent(Wall);
            Wall->SetBoxExtent({32.,32.,3.});
            Wall->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
            Wall->SetCollisionResponseToAllChannels(ECR_Ignore);
            Wall->SetCollisionResponseToChannel(ECC_Visibility,ECR_Block);
            Wall->SetWorldLocation((Eye+Tip)*.5);
            Wall->RegisterComponent();
            TestFalse(TEXT("An obstruction between the diver and the leg hides the catch prompt"),
                Explorer.Prompt(*Yacht).Contains(TEXT("Collect")));
            Tap(EKeys::E);
            TestEqual(TEXT("A blocked crab stays on the seabed"),Player->Wallet().CrabSaleValue(),OldValue);
            Obstacle->Destroy();
            TestTrue(TEXT("Aiming at an exposed leg within reach shows the seabed catch"),
                Explorer.Prompt(*Yacht).Contains(TEXT("Collect seabed crab")));
        }
        Tap(EKeys::E);
        TestEqual(TEXT("E adds the crab to the correct inventory stack"),
            Player->Wallet().CrabSaleValue() - OldValue, USailingWallet::CrabPrice(Kind));
        TestTrue(TEXT("The collected crab leaves the scene immediately"), Explorer.Prompt(*Yacht).IsEmpty());
        Approach(Bank + FVector(5100, 5100, 0), bShore);
        Approach(Crab + FVector(-52., 0., bShore ? 0. : 60.), bShore);
        Explorer.SetWorldRotation((Crab + FVector(0, 0, 4.) - Explorer.GetComponentLocation()).Rotation());
        TestTrue(TEXT("Leaving the cell and returning cannot collect it again"), Explorer.Prompt(*Yacht).IsEmpty());
    }
    // In water shallower than a metre the movement controller puts the diver
    // on their feet, even though the blue crabs are still on the submerged sand.
    Approach({32000.,8200.,0.}, true);
    bool bFoundWader = false;
    for (const auto* Batch : TInlineComponentArray<UInstancedStaticMeshComponent*>(Yacht))
    {
        if (!Batch->GetStaticMesh() || Batch->GetStaticMesh()->GetFName()!=TEXT("SM_CrabBlue")) continue;
        for (int32 I=0; I<Batch->GetInstanceCount(); ++I)
        {
            FTransform Pose;
            Batch->GetInstanceTransform(I,Pose,true);
            const FVector Crab=Pose.GetLocation();
            const double WaterDepth=Yacht->RenderedSurfaceHeightM(FVector2D(Crab)*.01)*100.-Crab.Z;
            if (Pose.GetScale3D().IsNearlyZero() || WaterDepth<47. || WaterDepth>92.) continue;
            Approach(Crab+FVector(-35.,0.,25.),false);
            Explorer.SetMovement({},false,false,true);
            Explorer.Advance(*Yacht,1.f/45.f);
            if (Explorer.Mode()!=ESkipperMode::Shore) continue;
            Explorer.ClearInput();
            bFoundWader=true;
            const FVector Shell=Crab+Pose.GetRotation().GetUpVector()*4.;
            Explorer.SetWorldRotation((Shell-Explorer.GetComponentLocation()).Rotation());
            const int32 Before=Player->Wallet().CrabSaleValue();
            TestTrue(TEXT("Wading over a visible blue crab offers the seabed catch"),
                Explorer.Prompt(*Yacht).Contains(TEXT("Collect seabed crab")));
            Tap(EKeys::E);
            TestEqual(TEXT("E catches the submerged crab even when the diver has just stood up"),
                Player->Wallet().CrabSaleValue()-Before,USailingWallet::CrabPrice(ESailingCrab::Seabed));
            break;
        }
        break;
    }
    TestTrue(TEXT("A live seabed crab was reached by wading at Long Cay"),bFoundWader);
    Tap(EKeys::T);
    auto* Wallet = Player->GetGameInstance()->GetSubsystem<USailingWallet>();
    Wallet->Spend(Wallet->SellCrabs());
    return true;
}

namespace
{
class FInspectDeckPanels final : public IAutomationLatentCommand
{
public:
    FInspectDeckPanels(ASailingPlayerController& InPlayer, FAutomationTestBase& InTest) : Player(&InPlayer), Test(InTest)
    {
        FParse::Value(FCommandLine::Get(), TEXT("SailingDeckShots="), Shots);
    }

    bool Update() override
    {
        if (!Player.IsValid()) return true;
        const double Now = FPlatformTime::Seconds();
        if (Now < Next) return false;
        Next = Now + .43;
        if (Stage == 0 && CastChecked<USailingViewportClient>(Player->GetWorld()->GetGameViewport())->IsStartupLoading())
        {
            if (GetCurrentRunTime() < 120.) return false;
            Test.AddError(TEXT("The startup overlay still covers the game window"));
            return true;
        }
        const auto CheckPaused = [&](const TCHAR* Label, ESailingPausePage Page) {
            Test.TestTrue(Label, Player->GetPanel() == ESailingPanel::Pause && Player->PausePage() == Page &&
                UGameplayStatics::IsGamePaused(Player.Get()));
        };
        switch (Stage++)
        {
        case 0:
            Tap(EKeys::Escape);
            CheckPaused(TEXT("Escape opens the pause menu and pauses time"), ESailingPausePage::Menu);
            break;
        case 1:
            Photo(TEXT("pause.png"));
            break;
        case 2:
            Player->OpenPausePage(ESailingPausePage::Graphics);
            CheckPaused(TEXT("Graphics settings open within the pause modal"), ESailingPausePage::Graphics);
            break;
        case 3:
            Photo(TEXT("graphics.png"));
            Tap(EKeys::Tab);
            Test.TestTrue(TEXT("Tab opens the hold without resuming"),Player->GetPanel()==ESailingPanel::Gear && Player->IsPaused());
            Tap(EKeys::Tab);
            CheckPaused(TEXT("Tab restores the paused settings page"),ESailingPausePage::Graphics);
            break;
        case 4:
            Tap(EKeys::Escape);
            CheckPaused(TEXT("Back returns from graphics to the pause menu"), ESailingPausePage::Menu);
            Player->OpenPausePage(ESailingPausePage::Sound);
            CheckPaused(TEXT("The sound mixer shares the pause modal"), ESailingPausePage::Sound);
            CheckMixer();
            break;
        case 5:
            Photo(TEXT("sound.png"));
            break;
        case 6:
#if PLATFORM_MAC
            Player->OpenPausePage(ESailingPausePage::Music);
            CheckPaused(TEXT("The music library is nested under sound"), ESailingPausePage::Music);
#endif
            break;
        case 7:
#if PLATFORM_MAC
            Photo(TEXT("music.png"));
#endif
            break;
        case 8:
#if PLATFORM_MAC
            Tap(EKeys::Escape);
            CheckPaused(TEXT("Back from the library returns to the mixer"), ESailingPausePage::Sound);
#endif
            Tap(EKeys::Escape);
            CheckPaused(TEXT("Back from sound returns to the pause menu"), ESailingPausePage::Menu);
            Tap(EKeys::Escape);
            Test.TestTrue(TEXT("Escape from the main modal resumes play"), Player->GetPanel() == ESailingPanel::None &&
                !UGameplayStatics::IsGamePaused(Player.Get()));
            Tap(EKeys::Tab);
            Test.TestTrue(TEXT("Tab opens the inventory directly with the air tank selected"),
                Player->GetPanel() == ESailingPanel::Gear && Player->SelectedGear() == ESailingGear::Tank);
            for (int32 Index = 0; Index < Sailing::Cargo::StackLimit; ++Index)
                Player->GetGameInstance()->GetSubsystem<USailingWallet>()->AddCrab(ESailingCrab::Shore);
            Player->GetGameInstance()->GetSubsystem<USailingWallet>()->AddCrab(ESailingCrab::Seabed);
            break;
        case 9:
            if (const auto* HUD = Cast<ASailingTrialHUD>(Player->GetHUD()))
            {
                for (int32 Slot = 1; Slot <= Sailing::Cargo::SlotCount; ++Slot)
                    Test.TestNotNull(TEXT("Each cell is selectable"), HUD->GetHitBoxWithName(FName(TEXT("GearEntry"), Slot)));
                if (const auto* Crab = HUD->GetHitBoxWithName(FName(TEXT("GearEntry"), 5))) Click(*Crab);
                Test.TestEqual(TEXT("Clicking the fifth cell selects the shore catch"), Player->SelectedGear(), ESailingGear::ShoreCrab);
            }
            else Test.AddError(TEXT("The inventory HUD is missing"));
            Photo(TEXT("inventory.png"));
            break;
        case 10:
            {
                auto* Wallet = Player->GetGameInstance()->GetSubsystem<USailingWallet>();
                const int32 Balance = Wallet->Balance(), Value = Wallet->CrabSaleValue();
                const auto* Hud = Cast<ASailingTrialHUD>(Player->GetHUD());
                const auto* Button = Hud ? Hud->GetHitBoxWithName(TEXT("SellCrabs")) : nullptr;
                if (Test.TestNotNull(TEXT("The catch has a sell button"), Button)) Click(*Button);
                Test.TestTrue(TEXT("The sell button credits the displayed price and empties the catch"),
                    Wallet->Balance() == Balance + Value && Wallet->CrabSaleValue() == 0);
                Wallet->SellCrabs();
                Wallet->Spend(Value);
            }
            for (int32 I = 0; I < 3; ++I) Tap(EKeys::Left);
            Test.TestTrue(TEXT("The torch is inspected from the same row"),
                Player->SelectedGear() == ESailingGear::Torch && !Player->CanUseGear());
            Tap(EKeys::Down);
            Test.TestEqual(TEXT("Down moves one row of ten slots"), Player->InventorySelection(), 11);
            Tap(EKeys::Up);
            Tap(EKeys::Right);
            Tap(EKeys::Right);
            Test.TestTrue(TEXT("A signal is usable at the helm"), Player->SelectedGear() == ESailingGear::GreenFlare && Player->CanUseGear());
            Tap(EKeys::Two);
            Test.TestTrue(TEXT("The catalogue has both crabs and twenty new goods"), Player->InCatalogue() && Player->InventoryLength() == 22);
            Tap(EKeys::One);
            Tap(EKeys::Q);
            Test.TestTrue(TEXT("The chart still opens from inventory"), Player->GetPanel() == ESailingPanel::Chart);
            if (Player->GetWorld()->GetMapName().EndsWith(TEXT("SeaTrial")))
                Test.TestEqual(TEXT("The chart includes all three Sea Trial shorelines"), Player->ChartView().IslandCount(), 3);
            Test.AddInfo(FString::Printf(TEXT("%s: %d charted islands"), *Player->GetWorld()->GetMapName(), Player->ChartView().IslandCount()));
            Tap(EKeys::F);
            Test.TestFalse(TEXT("Fit changes the chart to an overview instead of tracking the player"),
                Player->ChartView().bFollowing);
            break;
        case 11:
            {
                const FVector2D Start = Player->ChartView().Center;
                ChartGesture({96., 24.});
                Test.TestTrue(TEXT("Dragging pans the chart without creating a waypoint"),
                    FVector2D::Distance(Start, Player->ChartView().Center) > 10. && !Player->ChartView().HasWaypoint());
                Tap(EKeys::F);
            }
            ChartGesture(FVector2D::ZeroVector);
            Test.TestTrue(TEXT("A click on the chart sets a waypoint"), Player->ChartView().HasWaypoint());
            {
                const auto& Chart = Player->ChartView();
                const auto& Yacht = *Player->GetPawn<ASailingYachtPawn>();
                const FVector2D Overview = Chart.Center;
                const double Zoom = Chart.MetersPerPixel;
                const FString Course = Chart.WaypointReadout(Yacht);
                const FString Label = Chart.WaypointLabel();
                Tap(EKeys::R);
                Tap(EKeys::Equals);
                Tap(EKeys::F);
                Test.TestTrue(TEXT("F restores the overview and keeps the plotted course"), !Chart.bFollowing &&
                    Chart.Center.Equals(Overview, .1) && FMath::IsNearlyEqual(Chart.MetersPerPixel, Zoom) &&
                    Chart.HasWaypoint() && Chart.WaypointLabel() == Label && Chart.WaypointReadout(Yacht) == Course);
                Tap(EKeys::R);
                Tap(EKeys::Equals);
                auto* HUD = CastChecked<ASailingTrialHUD>(Player->GetHUD());
                if (const auto* Fit = HUD->GetHitBoxWithName(TEXT("FitChart"))) Click(*Fit);
                else Test.AddError(TEXT("The island overview button must be clickable"));
                Test.TestTrue(TEXT("Clicking Fit restores the same overview and keeps the plotted course"), !Chart.bFollowing &&
                    Chart.Center.Equals(Overview, .1) && FMath::IsNearlyEqual(Chart.MetersPerPixel, Zoom) &&
                    Chart.HasWaypoint() && Chart.WaypointLabel() == Label && Chart.WaypointReadout(Yacht) == Course);
            }
            break;
        case 12:
            Photo(TEXT("chart.png"));
            break;
        case 13:
        {
            const auto* Hud=Cast<ASailingTrialHUD>(Player->GetHUD());
            const auto* Button=Hud ? Hud->GetHitBoxWithName(TEXT("FastTravel")) : nullptr;
            if (Test.TestNotNull(TEXT("The map has a fast travel button"),Button) &&
                Test.TestTrue(TEXT("The pin has a clear landing"),Player->ChartView().Arrival().IsSet()))
            {
                const FVector Expected=*Player->ChartView().Arrival();
                const int64 Before=Player->Coins();
                Test.TestEqual(TEXT("A test voyage starts with the configured purse"),Before,int64(1000));
                Click(*Button);
                Test.TestEqual(TEXT("Successful travel charges one fare"),Player->Coins(),Before-ASailingPlayerController::TravelFare);
                Test.TestTrue(TEXT("The yacht arrives at the previewed water"),FVector::Dist2D(
                    Player->GetPawn()->GetActorLocation(),Expected)<1.);
                if (Player->GetPanel()!=ESailingPanel::Chart) Tap(EKeys::Q);
            }
            ChartGesture(FVector2D::ZeroVector);
            Tap(EKeys::Escape);
            Test.TestTrue(TEXT("Closing the map leaves the waypoint set"), Player->GetPanel()==ESailingPanel::None &&
                Player->ChartView().HasWaypoint());
            Tap(EKeys::Q);
            Tap(EKeys::Delete);
            Test.TestFalse(TEXT("Delete clears a waypoint directly from the chart"), Player->ChartView().HasWaypoint());
            Tap(EKeys::Escape);
            Tap(EKeys::J);
            Test.TestTrue(TEXT("The horn still works from the helm"), Player->NoticeText().StartsWith(Sailing::Localization::String(TEXT("Horn"))));
            Tap(EKeys::B);
            Test.TestTrue(TEXT("The bell still works from the helm"), Player->NoticeText().StartsWith(Sailing::Localization::String(TEXT("Bell"))));
            Tap(EKeys::Tab);
            Tap(EKeys::Two);
            Tap(EKeys::Down);
            for (int32 Step = 0; Step < 4; ++Step) Tap(EKeys::Right);
            Test.TestEqual(TEXT("Catalogue navigation selects salvaged copper wire"), Player->SelectedGear(), ESailingGear::Wire);
            break;
        }
        case 14:
            Photo(TEXT("catalogue.png"));
            if (!Shots.IsEmpty())
                if (const auto* HUD = Cast<ASailingTrialHUD>(Player->GetHUD()))
                    if (const auto* Slot = HUD->GetHitBoxWithName(FName(TEXT("GearEntry"), 10)))
                    {
                        int32 Width, Height;
                        Player->GetViewportSize(Width, Height);
                        if (const auto At = HitPoint(*Slot, {double(Width), double(Height)}))
                            Player->SetMouseLocation(int32(At->X), int32(At->Y));
                    }
            break;
        case 15:
            Photo(TEXT("cargo-hint.png"));
            break;
        case 16:
            // Restore the hold for the next inventory test in this world.
            Tap(EKeys::One);
            Tap(EKeys::Tab);
            return true;
        default: return true;
        }
        return false;
    }

private:
    void CheckMixer()
    {
        auto& Sound = Player->Sound();
        const auto Music = ESailingAudioBus::Music, World = ESailingAudioBus::World, Engine = ESailingAudioBus::Engine;
        const float InitialMusic = Sound.Volume(Music), InitialWorld = Sound.Volume(World), InitialEngine = Sound.Volume(Engine);
        Sound.SetVolume(Music, .32f);
        Sound.SetVolume(World, .75f);
        Sound.SetVolume(Engine, .52f);
        Test.TestTrue(TEXT("Music, world and engine volume settings are independent"),
            Sound.Volume(Music) == .32f && Sound.Volume(World) == .75f && Sound.Volume(Engine) == .52f);
        Sound.SavePreferences();
        float Volume = 0;
        GConfig->GetFloat(TEXT("Sailing.Sound"), TEXT("Engine"), Volume, GGameUserSettingsIni);
        Test.TestEqual(TEXT("The mixer saves the selected engine level"), Volume, .52f);
        Sound.SetVolume(Music, InitialMusic);
        Sound.SetVolume(World, InitialWorld);
        Sound.SetVolume(Engine, InitialEngine);
    }

    void Tap(FKey Key)
    {
        Player->InputKey(FInputKeyEventArgs::CreateSimulated(Key, IE_Pressed, 1));
        Player->InputKey(FInputKeyEventArgs::CreateSimulated(Key, IE_Released, 0));
    }

    TOptional<FVector2D> HitPoint(const FHUDHitBox& Button, FVector2D Pixels) const
    {
        for (int32 Y = 0; Y < Pixels.Y; Y += 8)
        for (int32 X = 0; X < Pixels.X; X += 8)
            if (Button.Contains({double(X), double(Y)})) return FVector2D(X, Y);
        return {};
    }

    void Click(const FHUDHitBox& Button)
    {
        auto* View = Player->GetWorld()->GetGameViewport()->GetGameViewport();
        const FVector2D Pixels(View->GetSizeXY());
        const auto Position = HitPoint(Button, Pixels);
        if (!Position) return;
        const FGeometry Geometry = FGeometry::MakeRoot(Pixels, FSlateLayoutTransform());
        const TSet<FKey> Buttons{EKeys::LeftMouseButton};
        const FPointerEvent Event(0, *Position, *Position, Buttons, EKeys::LeftMouseButton, 0, {});
        View->OnMouseButtonDown(Geometry, Event);
        View->OnMouseButtonUp(Geometry, Event);
    }

    void ChartGesture(FVector2D Drag)
    {
        auto* HUD = Cast<ASailingTrialHUD>(Player->GetHUD());
        FSceneViewport* View = Player->GetWorld()->GetGameViewport()->GetGameViewport();
        if (!HUD || !View) return;
        const FVector2D Pixels(View->GetSizeXY());
        const auto Area = FSailingChart::Plot(Pixels / HUD->InputScale());
        const FVector2D Position = (Area.GetCenter() + FVector2D(65., 30.)) * HUD->InputScale();
        const FGeometry Geometry = FGeometry::MakeRoot(Pixels, FSlateLayoutTransform());
        const TSet<FKey> Buttons{EKeys::LeftMouseButton};
        View->OnMouseButtonDown(Geometry, FPointerEvent(0, Position, Position, Buttons, EKeys::LeftMouseButton, 0, {}));
        const FVector2D End = Position + Drag * HUD->InputScale();
        View->OnMouseButtonUp(Geometry, FPointerEvent(0, End, Position, Buttons, EKeys::LeftMouseButton, 0, {}));
    }

    void Photo(const TCHAR* File) const
    {
        if (!Shots.IsEmpty()) FScreenshotRequest::RequestScreenshot(FPaths::Combine(Shots, File), true, false);
    }

    TWeakObjectPtr<ASailingPlayerController> Player;
    FAutomationTestBase& Test;
    FString Shots;
    double Next = 0.;
    int32 Stage = 0;
};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingDeckPanelsTest, "Sailing.Controls.DeckPanels",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::NonNullRHI | EAutomationTestFlags::EngineFilter)

bool FSailingDeckPanelsTest::RunTest(const FString&)
{
    auto* World = GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
    auto* Player = World ? Cast<ASailingPlayerController>(World->GetFirstPlayerController()) : nullptr;
    if (!TestNotNull(TEXT("A playable voyage"), Player)) return false;
    ADD_LATENT_AUTOMATION_COMMAND(FInspectDeckPanels(*Player, *this));
    return true;
}
#endif
