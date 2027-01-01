#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "SailingChart.h"
#include "SailingHandset.h"
#include "SailingCargo.h"
#include "SailingDisplay.h"
#include "SailingToolBelt.h"
#include "SailingPlayerController.generated.h"

class ASailingTrialHUD;
class USailingVoyageMenu;
enum class EVoyageMenu : uint8;
class ASailingWeather;
class ASailingYachtPawn;
class ASailingSignal;
class USailingVoyageSound;
class USailingWallet;
class SWidget;
class FSailingGameKeyboard;
class ASailingMegaIsland;
enum class EMeridianService : uint8;

enum class ESailingPanel : uint8 { None, Controls, Pause, Chart, Gear, World, Meridian, Phone };
using ESailingGear = Sailing::Cargo::EItem;
enum class ESailingPausePage : uint8 { Menu, Graphics, Sound, Music, Language, Exit, Controls, Preview };
DECLARE_MULTICAST_DELEGATE_OneParam(FSailingPausePageChanged, ESailingPausePage);
enum class EWorldSetting : uint8 { Lighting, Weather, Audio, Graphics, Camera, Shading, FrameLimit };

UCLASS()
class ASailingPlayerController : public APlayerController
{
    GENERATED_BODY()

public:
    ASailingPlayerController();
    void BeginPlay() override;
    void EndPlay(const EEndPlayReason::Type Reason) override;
    bool InputKey(const FInputKeyEventArgs& Params) override;
    void PostProcessInput(float DeltaTime, bool bGamePaused) override;
    void FlushPressedKeys() override;
    ESailingPanel GetPanel() const { return Panel; }
    const FSailingToolBelt& Tools() const { return Belt; }
    bool CanEquip(const ASailingYachtPawn& Yacht) const;
    FString CollectionHint() const;
    int32 GetPhonePage() const { return int32(Handset.App); }
    const Sailing::Phone::FTouch& PhoneTouch() const { return Touch; }
    const struct FPhonePhotos* Photos() const { return PhonePhotos.Get(); }
    const Sailing::Phone::FState& Phone() const { return Handset; }
    ESailingGear SelectedGear() const;
    bool InCatalogue() const { return bCatalogue; }
    int32 InventorySelection() const { return bCatalogue ? CatalogueSelection : HoldSelection; }
    int32 InventoryLength() const;
    int32 InventoryColumns() const { return bCatalogue ? 5 : Sailing::Cargo::Columns; }
    ESailingGear InventoryItem(int32 Index) const;
    bool AtHarbour(const ASailingYachtPawn& Yacht) const;
    bool CanActivateInventory(const ASailingYachtPawn& Yacht) const;
    ESailingPausePage PausePage() const { return Pause; }
    FSailingPausePageChanged OnPausePageChanged;
    void OpenPausePage(ESailingPausePage Page);
    void BackFromPause();
    void OpenVoyageMenu(EVoyageMenu Page);
    void CloseVoyageMenu();
    USailingVoyageMenu* VoyageMenu() const { return MenuWidget.Get(); }
    static constexpr float MinMouseSensitivity=.25f, MaxMouseSensitivity=2.5f;
    float MouseSensitivity() const { return MouseScale; }
    void SetMouseSensitivity(float Value);
    void SaveMouseSensitivity();
    void ResumeFromPause();
    int32 QualityIndex() const { return GraphicsChoice; }
    int32 AppliedQualityIndex() const { return AppliedQuality; }
    bool IsDriving() const;
    void ToggleInventory();
    void ShowPauseHelp();
    void QuitToDesktop();
    const USailingWallet& Wallet() const;
    int64 Coins() const;
    void OpenMeridian(EMeridianService Service);
    void InterfaceCue(FName Family);
    EMeridianService MeridianService() const { return PortService; }
    bool IsFreeArrival(const ASailingYachtPawn& Yacht) const;
    static constexpr int32 TravelFare = Sailing::Cargo::TravelFare;
    ASailingDiveBuoy* AimedMarker(const ASailingYachtPawn& Yacht) const;
    bool CanUseGear(ESailingGear Gear) const;
    bool CanUseGear() const { return CanUseGear(SelectedGear()); }
    const FSailingChart& ChartView() const { return Chart; }
    USailingVoyageSound& Sound() { return *VoyageSound; }
    const USailingVoyageSound& Sound() const { return *VoyageSound; }
    const ASailingWeather* WorldWeather() const;
    const ASailingSignal* CurrentSignal() const { return SignalShot.Get(); }
    FString NoticeText() const;
    void ToggleWorld();
    void UpdatePointerMode();
    void SetWorldChoice(EWorldSetting Row, int32 Index);
    bool WorldChoiceSelected(EWorldSetting Row, int32 Index) const;
    bool CanChangeResolution() const;
    bool CanChooseShading() const;
    Sailing::FDisplayModes WorldDisplayModes() const;
    FIntPoint WorldResolution() const;
    void SetWorldResolution(FIntPoint Size);
    FString WorldReadout() const;

private:
    friend class ASailingMegaIsland;
    friend class USailingVoyageState;
    friend class USailingVoyageSession;
    UPROPERTY(Transient) TObjectPtr<USailingVoyageMenu> MenuWidget;
    EMeridianService PortService{};
    void MeridianAction(ASailingYachtPawn& Yacht, int32 Index);
    enum class EDrag : uint8 { None, View, Throttle, Chart };
    void StartVoyageSession();
    void AdvanceVoyageClock(float Delta);
    void OpenPanel(ESailingPanel Next);
    void ClosePanel();
    void TravelToPin(ASailingYachtPawn& Yacht);
    void UseGear(ASailingYachtPawn& Yacht);
    void ActivateInventory(ASailingYachtPawn& Yacht);
    void CraftInventory(ASailingYachtPawn& Yacht);
    void SelectInventorySlot(int32 I);
    void SellSelection(bool bStack);
    void RecoverMarker(ASailingYachtPawn& Yacht);
    void NameMarker(ASailingYachtPawn& Yacht);
    void CloseMarkerName();
    bool PanelButton(FName Name, ASailingYachtPawn& Yacht, const ASailingTrialHUD& HUD);
    FBox2D ChartPlot(const ASailingTrialHUD* HUD) const;
    void ApplyGraphics(int32 Choice);
    void ApplyFrameLimit(int32 Limit);
    TSharedPtr<SWidget> SettingsWidget;
    TSharedPtr<FSailingGameKeyboard> GameKeyboard;
    bool bHelpFromPause = false;
    ESailingPanel GearReturn = ESailingPanel::None;
    bool bCatalogue = false;
    int32 HoldSelection = 0, CatalogueSelection = 0;
    TSharedPtr<SWidget> MarkerNameWidget;
    TSharedPtr<SWidget> GearPreviousSettings;
    TWeakPtr<SWidget> GearPreviousFocus;
    bool bGearCinematic = false;
    ESailingPanel WorldReturn = ESailingPanel::None;
    int32 GraphicsChoice = 0, AppliedQuality = 3, FrameLimit = 0;
    bool bRearLook = false;
    float MouseScale = 1.f;
    bool bMouseScaleDirty = false;
    void ToggleSkipper(ASailingYachtPawn& Yacht, bool bCastOff = false);
    FSailingToolBelt Belt;
    // Sand that has been cut must finish settling even if the player stows the shovel.
    TWeakObjectPtr<class USailingSandSpray> MovingSand;
    bool ToolInput(ASailingYachtPawn& Yacht, const FInputKeyEventArgs& Params);
    void AdvanceTools(ASailingYachtPawn& Yacht, float Dt);
    void Signal(ASailingYachtPawn& Yacht, FKey Key, bool bHandheld = false);
    void EndSignalView(ASailingYachtPawn& Yacht);
    void Notice(FString Message);
    void PressPointer(FVector2D Position, ASailingYachtPawn& Yacht, ASailingTrialHUD* HUD);
    void MovePointer(FVector2D Position, ASailingYachtPawn& Yacht, const ASailingTrialHUD* HUD);
    void ReleasePointer(FVector2D Position, ASailingYachtPawn& Yacht, const ASailingTrialHUD* HUD);
    bool HasShortcutModifier(bool bIgnoreControl = false) const;

    UPROPERTY() TObjectPtr<ASailingWeather> Weather;
    UPROPERTY() TObjectPtr<USailingVoyageSound> VoyageSound;
    TWeakObjectPtr<ASailingSignal> SignalShot;
    TArray<TWeakObjectPtr<ASailingSignal>> Flares;
    FSailingChart Chart;
    FString RecentNotice;
    double NoticeUntil = 0;
    float LastFlareTime = -10;
    ESailingPanel Panel = ESailingPanel::None;
    Sailing::Phone::FState Handset;
    Sailing::Phone::FTouch Touch;
    TSharedPtr<struct FPhonePhotos> PhonePhotos;
    void AdvancePhone(float Dt,ASailingYachtPawn& Yacht);
    void TouchPhone(FName Name,FVector2D UV);
    void ActivatePhone(FName Name,ASailingYachtPawn& Yacht);
    void PhoneBack();
    void SelectApp(Sailing::Phone::EApp App);
    bool PhoneKey(FKey Key);
    int32 SelectedHabitat = INDEX_NONE;
    void UsePhone(int32 Index);
    void UseMission(int32 Index,ASailingYachtPawn& Yacht,USailingWallet& Wallet);
    ESailingPausePage Pause = ESailingPausePage::Menu;
    EDrag Drag = EDrag::None;
    FVector2D PressPosition = FVector2D::ZeroVector;
    FVector2D LastPosition = FVector2D::ZeroVector;
    FVector2D LastTapPosition = FVector2D::ZeroVector;
    double PickupPressTime = -1.;
    float PickupMotion = 0.f;
    double PressTime = 0;
    double LastTapTime = -1;
    bool bTapCandidate = false;
    uint32 LastWaterEntry = 0, LastSplashingStep = 0;
    bool bLeftShift = false, bRightShift = false;
};
