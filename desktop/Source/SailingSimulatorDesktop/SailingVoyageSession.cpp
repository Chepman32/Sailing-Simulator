#include "SailingVoyageSession.h"

#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/PackageName.h"
#include "SailingCrowdMotion.h"
#include "SailingLocalization.h"
#include "SailingLoadingScreen.h"
#include "SailingPlayerController.h"
#include "SailingSaveLibrary.h"
#include "SailingSaveThumbnail.h"
#include "SailingTrial.h"
#include "SailingViewportClient.h"
#include "SailingVoyageMenu.h"
#include "SailingVoyageSound.h"
#include "SailingVoyageState.h"

bool Sailing::IsTitleWorld(const UWorld* World)
{
    return World && World->GetMapName().EndsWith(TEXT("Entry"));
}

bool Sailing::UsesVoyageSlots(UWorld* World)
{
    return World && World->IsGameWorld() && (IsTitleWorld(World) ||
        (World->GetMapName().EndsWith(TEXT("CoralPass")) && WantsVoyageMenu()));
}

void ASailingPlayerController::StartVoyageSession()
{
    GetGameInstance()->GetSubsystem<USailingVoyageSession>()->Begin(*this);
}

void ASailingPlayerController::OpenVoyageMenu(EVoyageMenu Page)
{
    if (MenuWidget || !GetWorld()->GetGameViewport()) return;
    MenuWidget = CreateWidget<USailingVoyageMenu>(this);
    if (!MenuWidget) return;
    if (SettingsWidget) GetWorld()->GetGameViewport()->RemoveViewportWidgetContent(SettingsWidget.ToSharedRef());
    Panel = ESailingPanel::Pause;
    MenuWidget->InitializePage(Page);
    MenuWidget->AddToViewport(30);
    SettingsWidget = MenuWidget->TakeWidget();
    FlushPressedKeys();
    UpdatePointerMode();
}

void ASailingPlayerController::CloseVoyageMenu()
{
    if (!MenuWidget) return;
    MenuWidget->RemoveFromParent();
    SettingsWidget.Reset();
    MenuWidget = nullptr;
    OpenPanel(ESailingPanel::Pause);
}

void ASailingPlayerController::AdvanceVoyageClock(float Delta)
{
    if (auto* Session = GetGameInstance()->GetSubsystem<USailingVoyageSession>())
        Session->Advance(Delta);
}

void USailingVoyageSession::Begin(ASailingPlayerController& Owner)
{
    UWorld* World = Owner.GetWorld();
    auto* Viewport = Cast<USailingViewportClient>(World->GetGameViewport());
    const bool bFirst = !Ticker.IsValid();
    Player = &Owner;
    Library = GetGameInstance()->GetSubsystem<USailingSaveLibrary>();
    if (bFirst)
        Ticker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &USailingVoyageSession::Tick));
    ArrivalAssets.Reset();
    bTravel = bAutoDue = bReturn = false;
    NextAuto = PlaySeconds + 300.;
    RetryAt = 0.;
    const bool bFailed = !Pending.IsEmpty() && !Sailing::RestoreVoyage(World, Pending);
    Pending.Reset();
    bTitle = bTitle || bFailed || Sailing::IsTitleWorld(World);
    if (!bTitle)
    {
        Sailing::ConsumeVoyageEvent(World);
        UE_LOG(LogTemp, Display, TEXT("Sailing voyage started at %.2f seconds"), PlaySeconds);
        return;
    }

    PlaySeconds = 0.;
    Owner.SetPause(true);
    FString Launch;
    if (bFirst)
    {
        FParse::Value(FCommandLine::Get(), TEXT("SailingLaunch="), Launch);
#if PLATFORM_MAC && !WITH_EDITOR
        if (Launch.IsEmpty()) Launch = Sailing::FirstMenuAction();
#endif
        TArray<uint8> Ledger;
        if (Library->Slots().IsEmpty() && Sailing::CaptureLegacyVoyage(Ledger))
        {
            FSailingSlot Meta;
            Meta.Location = TEXT("Coral Pass");
            bWriting = Library->WriteAuto(MoveTemp(Meta), MoveTemp(Ledger));
            if (bWriting) WritingSlot = 0;
        }
    }
    const bool bContinue = Launch == TEXT("Continue");
    const bool bNew = Launch == TEXT("New");
    if (bWriting && (bNew || bContinue))
    {
        StartAfterImport = bNew ? INDEX_NONE : 0;
        return;
    }
    if (bNew && Start()) return;
    if (bContinue && Library->LatestIndex() != INDEX_NONE && Start(Library->LatestIndex())) return;
    if (Viewport) Viewport->EnterTitle();
    Owner.OpenVoyageMenu(Launch == TEXT("Load") ? EVoyageMenu::Load : EVoyageMenu::Title);
    if ((bFailed || bContinue) && Owner.VoyageMenu()) Owner.VoyageMenu()->Report(TEXT("Unable to load this save"));
    UE_LOG(LogTemp, Display, TEXT("Sailing menu ready in %s at %.3f s"), *World->GetMapName(), FPlatformTime::Seconds()-GStartTime);
}

void USailingVoyageSession::Deinitialize()
{
    FTSTicker::GetCoreTicker().RemoveTicker(Ticker);
    Ticker.Reset();
    ArrivalAssets.Reset();
    Player.Reset();
    Super::Deinitialize();
}

bool USailingVoyageSession::IsBusy() const
{
    const auto* Viewport = Player.IsValid() ? Cast<USailingViewportClient>(Player->GetWorld()->GetGameViewport()) : nullptr;
    return bTravel || bCapturing || bWriting || (Library && Library->IsBusy()) ||
        (!bTitle && Viewport && Viewport->IsStartupLoading());
}

bool USailingVoyageSession::CanSave() const
{
    return !bTitle && Player.IsValid() && Sailing::CanSaveVoyage(Player->GetWorld());
}

void USailingVoyageSession::Advance(double Seconds)
{
    if (!Player.IsValid() || bTitle || bTravel) return;
    const auto* Viewport = Cast<USailingViewportClient>(Player->GetWorld()->GetGameViewport());
    if (!Viewport || !Viewport->IsStartupLoading()) PlaySeconds += Seconds;
}

bool USailingVoyageSession::Tick(float)
{
    if (!Player.IsValid()) return true;
    if (bTravel)
    {
        // Give Slate a full frame to present the loading screen before synchronous map travel.
        if (GFrameCounter >= TravelFrame)
        {
            TravelFrame = MAX_uint64;
            UGameplayStatics::OpenLevel(Player.Get(), bTitle ? TEXT("/Engine/Maps/Entry") : TEXT("/Game/Maps/CoralPass"));
        }
        return true;
    }
    if (bWriting && !Library->IsBusy()) Finish(Library->LastWriteSucceeded());
    if (bTravel || bTitle) return true;
    bAutoDue |= Sailing::ConsumeVoyageEvent(Player->GetWorld()) || PlaySeconds >= NextAuto;
    if (!IsBusy() && bAutoDue && !Player->IsPaused() && PlaySeconds >= RetryAt && CanSave())
    {
        if (!Record(0, false))
        {
            RetryAt = PlaySeconds + 15.;
            Player->Notice(Sailing::Localization::String(TEXT("Save failed")));
        }
    }
    return true;
}

bool USailingVoyageSession::Save(int32 Index, bool bOverwrite)
{
    return Index > 0 && Index <= 50 && CanSave() && Record(Index, bOverwrite);
}

bool USailingVoyageSession::Record(int32 Index, bool bOverwrite)
{
    if (IsBusy() || !Player.IsValid()) return false;
    TArray<uint8> Payload;
    FSailingSlot Meta;
    Meta.PlaySeconds = PlaySeconds;
    UWorld* World = Player->GetWorld();
    if (!Sailing::CaptureVoyage(World, Payload, Meta.Location)) return false;
    if (Index == 0)
    {
        // Consume this deadline before queuing the readback. A later event can
        // still request another checkpoint while the current write is in flight.
        bAutoDue = false;
        NextAuto = PlaySeconds + 300.;
    }
    bCapturing = true;
    WritingSlot = Index;
    Sailing::CaptureSaveThumbnail(World, [Weak = TWeakObjectPtr<USailingVoyageSession>(this), Index, bOverwrite,
        Meta = MoveTemp(Meta), Payload = MoveTemp(Payload)](TArray<FColor> Image) mutable
    {
        auto* Session = Weak.Get();
        if (!Session || !Session->Player.IsValid()) return;
        Session->bCapturing = false;
        Meta.Thumbnail = MoveTemp(Image);
        Session->bWriting = Index == 0 ?
            Session->Library->WriteAuto(MoveTemp(Meta), MoveTemp(Payload)) :
            Session->Library->WriteManual(Index, bOverwrite, MoveTemp(Meta), MoveTemp(Payload));
        if (!Session->bWriting) Session->Finish(false);
    });
    return true;
}

void USailingVoyageSession::Finish(bool bSuccess)
{
    bWriting = false;
    const int32 Index = WritingSlot;
    WritingSlot = INDEX_NONE;
    if (StartAfterImport)
    {
        const int32 Slot = StartAfterImport.GetValue();
        StartAfterImport.Reset();
        if ((bSuccess || Slot == INDEX_NONE) && Start(Slot)) return;
        if (auto* Viewport = Cast<USailingViewportClient>(Player->GetWorld()->GetGameViewport())) Viewport->EnterTitle();
        Player->OpenVoyageMenu(EVoyageMenu::Title);
    }
    if (Index == 0 && !bSuccess)
    {
        RetryAt = PlaySeconds + 15.;
        bAutoDue = true;
    }
    if (bSuccess && bReturn) { Travel(true); return; }
    bReturn = false;
    if (auto* Menu = Player->VoyageMenu()) Menu->SaveFinished(Index, bSuccess);
    else if (!bSuccess) Player->Notice(Sailing::Localization::String(TEXT("Save failed")));
}

void USailingVoyageSession::Travel(bool bToTitle)
{
    bTitle = bToTitle;
    bTravel = true;
    Player->SaveMouseSensitivity();
    Player->Sound().SavePreferences();
    TravelFrame = GFrameCounter + 2;
    if (auto* Viewport = Cast<USailingViewportClient>(Player->GetWorld()->GetGameViewport()))
        Viewport->BeginTravel();
    if (!bToTitle)
    {
        // Queue the resident rigs together. Keep the handle across travel GC so
        // BuildLife reuses the loaded assets instead of issuing 18 serial reads.
        using namespace Sailing::Meridian;
        TArray<FSoftObjectPath> Rigs;
        for (int32 Role=0; Role<StreetPersonCount; ++Role)
        {
            const FString Path = ResidentMeshPath(Role);
            Rigs.Emplace(Path + TEXT(".") + FPackageName::GetShortName(Path));
        }
        ArrivalAssets = UAssetManager::GetStreamableManager().RequestAsyncLoad(Rigs);
    }
}

bool USailingVoyageSession::Start(int32 Index)
{
    if (IsBusy() || !Player.IsValid()) return false;
    Pending.Reset();
    double RestoredSeconds = 0.;
    if (Index != INDEX_NONE)
    {
        const auto* Entry = Library->Slots().FindByPredicate([Index](const FSailingSlot& Item) { return Item.Index == Index; });
        if (!Entry || Entry->bDamaged || !Library->Read(Index, Pending) || !Sailing::ValidateVoyage(Pending))
        {
            Pending.Reset();
            return false;
        }
        RestoredSeconds = Entry->PlaySeconds;
    }
    PlaySeconds = RestoredSeconds;
    Travel(false);
    return true;
}

void USailingVoyageSession::ReturnToTitle()
{
    if (IsBusy() || bTitle) return;
    if (!CanSave()) { Travel(true); return; }
    bReturn = true;
    if (!Record(0, false))
    {
        bReturn = false;
        if (auto* Menu = Player->VoyageMenu()) Menu->Report(TEXT("Save failed"));
    }
}
