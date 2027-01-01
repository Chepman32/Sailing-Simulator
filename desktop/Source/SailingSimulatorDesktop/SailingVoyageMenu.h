#pragma once

#include "Blueprint/UserWidget.h"
#include "SailingVoyageMenu.generated.h"

class ASailingPlayerController;
class USailingVoyageSession;
class USailingSaveLibrary;

enum class EVoyageMenu : uint8 { Title, Load, Save, Settings, Exit, Overwrite, Delete, Return };

UCLASS()
class USailingVoyageMenu final : public UUserWidget
{
    GENERATED_BODY()
public:
    void InitializePage(EVoyageMenu Initial);
    bool IsSettings() const { return Page == EVoyageMenu::Settings; }
    EVoyageMenu CurrentPage() const { return Page; }
    int32 SelectedRow() const { return Focus; }
    int32 SelectedSlot() const;
    void SaveFinished(int32 Index, bool bSuccess);
    void Report(const TCHAR* Message);

protected:
    void NativeTick(const FGeometry& Geometry, float DeltaTime) override;
    int32 NativePaint(const FPaintArgs&, const FGeometry&, const FSlateRect&, FSlateWindowElementList&,
        int32, const FWidgetStyle&, bool) const override;
    FReply NativeOnKeyDown(const FGeometry&, const FKeyEvent&) override;
    FReply NativeOnAnalogValueChanged(const FGeometry&, const FAnalogInputEvent&) override;
    FReply NativeOnMouseMove(const FGeometry&, const FPointerEvent&) override;
    FReply NativeOnMouseButtonDown(const FGeometry&, const FPointerEvent&) override;
    FReply NativeOnMouseWheel(const FGeometry&, const FPointerEvent&) override;
private:
    enum class EInput : uint8 { Keys, Pad, Mouse };
    enum class EAction : uint8 { Continue, New, Browse, Options, Quit, Create, Slot, Quality, Limit, Sound, Master,
        Music, Environment, Motor, Sensitivity, Cancel, Confirm };
    struct FRow { EAction Action; FString Text; int32 Index = INDEX_NONE; };
    struct FTarget { FBox2D Rect; int32 Row; int32 Direction; };
    UPROPERTY(Transient) TObjectPtr<ASailingPlayerController> Player;
    UPROPERTY(Transient) TObjectPtr<USailingVoyageSession> Session;
    UPROPERTY(Transient) TObjectPtr<USailingSaveLibrary> Library;
    UPROPERTY(Transient) TMap<int32,TObjectPtr<UTexture2D>> Photos;
    UPROPERTY(Transient) TObjectPtr<UTexture2D> Background;
    UPROPERTY(Transient) TObjectPtr<class USoundWave> HoverSound;
    UPROPERTY(Transient) TObjectPtr<class USoundWave> SelectSound;
    UPROPERTY(Transient) TObjectPtr<class USoundWave> BackSound;
    double NextHover = 0.;
    void PlayMenuSound(USoundWave* Clip);
    void UsePointer(bool bVisible);
    mutable TArray<FTarget> Targets;
    TArray<FRow> Rows;
    EVoyageMenu Page = EVoyageMenu::Title, ParentPage = EVoyageMenu::Title;
    EInput Input = EInput::Mouse;
    int32 Focus = 0, ParentFocus = 0, TitleFocus = 0, PendingIndex = INDEX_NONE;
    float Scroll = 0, Destination = 0, Animation = 1;
    double NextStick = 0., MessageUntil = 0.;
    FString Message;
    void Show(EVoyageMenu Next, int32 Row = 0);
    void Select(int32 Row, bool bCue = true);
    void Move(int32 Direction);
    void Back();
    void Activate(int32 Direction = 1);
    void Confirm(EVoyageMenu Dialog);
    void Delete();
    void ChangeSetting(EAction Action, int32 Direction);
    FString Value(EAction Action) const;
    bool HasPin() const;
    bool IsList() const;
    int32 VisibleRows() const;
    void LoadPhotos();
    const FTarget* Hit(const FGeometry&,const FPointerEvent&) const;
};
