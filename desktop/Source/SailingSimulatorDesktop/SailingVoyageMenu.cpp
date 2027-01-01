#include "SailingVoyageMenu.h"

#include "ImageUtils.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundWave.h"
#include "Engine/GameInstance.h"
#include "Engine/Texture2D.h"
#include "Framework/Application/SlateApplication.h"
#include "SailingLocalization.h"
#include "SailingPlayerController.h"
#include "SailingSaveLibrary.h"
#include "SailingVoyageSession.h"
#include "SailingVoyageSound.h"
#include "SailingWorldPanel.h"

namespace Loc = Sailing::Localization;
using EPage = EVoyageMenu;

void USailingVoyageMenu::PlayMenuSound(USoundWave* Clip)
{
    const auto& Sound = Player->Sound();
    if (!Clip || !Sound.Enabled() || Sound.Volume(ESailingAudioBus::Master) <= 0.f) return;
    const float Gain = Sound.Volume(ESailingAudioBus::Interface);
    const double Now = FPlatformTime::Seconds();
    if (Gain <= 0.f || (Clip == HoverSound && Now < NextHover)) return;
    NextHover = Now + (Clip == HoverSound ? .070 : .11);
    UGameplayStatics::PlaySound2D(this, Clip, Gain, 1.f, 0.f, nullptr, Player, true);
}

void USailingVoyageMenu::UsePointer(bool bVisible)
{
    if ((Input == EInput::Mouse) != bVisible)
        SetCursor(bVisible ? EMouseCursor::Default : EMouseCursor::None);
    if (bVisible) Input = EInput::Mouse;
}

void USailingVoyageMenu::InitializePage(EPage Initial)
{
    Player = GetOwningPlayer<ASailingPlayerController>();
    Session = GetGameInstance()->GetSubsystem<USailingVoyageSession>();
    Library = GetGameInstance()->GetSubsystem<USailingSaveLibrary>();
    if (Session->IsTitle())
        Background = FImageUtils::ImportFileAsTexture2D(FPaths::ProjectContentDir()/TEXT("Menu/CoralPass.jpg"));
    HoverSound = LoadObject<USoundWave>(nullptr, TEXT("/Game/MenuSounds/Hover"));
    SelectSound = LoadObject<USoundWave>(nullptr, TEXT("/Game/MenuSounds/Select"));
    BackSound = LoadObject<USoundWave>(nullptr, TEXT("/Game/MenuSounds/Back"));
    SetIsFocusable(true);
    SetCursor(EMouseCursor::Default);
    SetVisibility(ESlateVisibility::Visible);
    Show(Initial);
}

bool USailingVoyageMenu::IsList() const { return Page == EPage::Load || Page == EPage::Save; }
bool USailingVoyageMenu::HasPin() const { return IsList() && !Rows.IsEmpty() && Rows[0].Index == 0; }
int32 USailingVoyageMenu::VisibleRows() const { return 4 - int32(HasPin()); }
int32 USailingVoyageMenu::SelectedSlot() const { return Rows.IsValidIndex(Focus) ? Rows[Focus].Index : INDEX_NONE; }

void USailingVoyageMenu::LoadPhotos()
{
    // Keep the pinned card and a margin on either side of the scrolling window ready.
    // Upload each texture at most once while browsing, even if a key repeats.
    const int32 First = FMath::FloorToInt(Scroll) - 1;
    const int32 Last = FMath::CeilToInt(Scroll) + 5;
    for (int32 I=0; I<Rows.Num() && I<=Last; ++I)
    {
        const int32 Index = Rows[I].Index;
        if (Index == INDEX_NONE || (Index && I<First) || Photos.Contains(Index)) continue;
        const auto* Item = Library->Slots().FindByPredicate([Index](const FSailingSlot& Slot){ return Slot.Index==Index; });
        if (!Item || Item->Thumbnail.IsEmpty()) continue;
        const TConstArrayView64<uint8> Bytes(reinterpret_cast<const uint8*>(Item->Thumbnail.GetData()),
            Item->Thumbnail.Num() * sizeof(FColor));
        if (auto* Image = UTexture2D::CreateTransient(USailingSaveLibrary::ThumbnailWidth,
            USailingSaveLibrary::ThumbnailHeight, PF_B8G8R8A8, NAME_None, Bytes))
        {
            Image->UpdateResource();
            Photos.Add(Index, Image);
        }
    }
}

void USailingVoyageMenu::Show(EPage Next, int32 Row)
{
    Page = Next;
    Rows.Reset();
    Targets.Reset();
    Message.Reset();
    Scroll = Destination = 0;
    const auto Add = [this](EAction Action, const TCHAR* Label, int32 Index = INDEX_NONE)
    {
        Rows.Add({Action, Loc::String(Label), Index});
    };
    switch (Page)
    {
    case EPage::Title:
        if (Library->LatestIndex() != INDEX_NONE) Add(EAction::Continue, TEXT("Continue"), Library->LatestIndex());
        Add(EAction::New, TEXT("New game"));
        Add(EAction::Browse, TEXT("Load game"));
        Add(EAction::Options, TEXT("Settings"));
        Add(EAction::Quit, TEXT("Quit game"));
        break;
    case EPage::Save:
    case EPage::Load:
        if (Page == EPage::Save && Library->FreeIndex() != INDEX_NONE)
            Add(EAction::Create, TEXT("New save"));
        for (const auto& Item : Library->Slots())
            if (Page == EPage::Load || Item.Index != 0)
                Add(EAction::Slot, Item.Index ? TEXT("Manual save") : TEXT("Autosave"), Item.Index);
        break;
    case EPage::Settings:
        Add(EAction::Quality,TEXT("Quality preset"));
        Add(EAction::Limit,TEXT("Frame rate limit"));
        Add(EAction::Sound,TEXT("Sound"));
        Add(EAction::Master,TEXT("Master volume"));
        Add(EAction::Music,TEXT("Music"));
        Add(EAction::Environment,TEXT("Environment"));
        Add(EAction::Motor,TEXT("Engine"));
        Add(EAction::Sensitivity,TEXT("Mouse sensitivity"));
        break;
    default:
        Add(EAction::Cancel,TEXT("Cancel"));
        Add(EAction::Confirm, Page == EPage::Exit ? TEXT("Quit game") : Page == EPage::Delete ?
            TEXT("Delete") : Page == EPage::Overwrite ? TEXT("Overwrite") : TEXT("Main menu"));
        break;
    }
    Focus = INDEX_NONE;
    Select(Row);
    Scroll = Destination;
    if (IsList()) LoadPhotos();
}

void USailingVoyageMenu::Select(int32 Row, bool bCue)
{
    if (Rows.IsEmpty()) return;
    Row = FMath::Clamp(Row, 0, Rows.Num()-1);
    if (Row != Focus)
    {
        if (bCue && Focus != INDEX_NONE) PlayMenuSound(HoverSound);
        Focus = Row;
        Animation = 0;
    }
    if (!IsList()) return;
    const int32 First = int32(HasPin());
    if (Row < First) Destination = 0;
    else Destination = FMath::Clamp(Destination, float(FMath::Max(0, Row-First-VisibleRows()+1)), float(Row-First));
}

void USailingVoyageMenu::Move(int32 Direction)
{
    if (Rows.IsEmpty()) return;
    const int32 Next = Focus + Direction;
    Select(IsList() ? Next : (Next+Rows.Num())%Rows.Num());
}

void USailingVoyageMenu::Report(const TCHAR* Text)
{
    Message = Loc::String(Text);
    MessageUntil = FPlatformTime::Seconds() + 3.;
}

void USailingVoyageMenu::SaveFinished(int32 Index, bool bSuccess)
{
    Photos.Remove(Index);
    if (!bSuccess) { Report(TEXT("Save failed")); return; }
    if (Page == EPage::Title) Show(Page);
    else if (Page == EPage::Return) Report(TEXT("Game saved"));
    else if (IsList())
    {
        const int32 Selected = Index == 0 ? SelectedSlot() : Index;
        Show(Page);
        Select(Rows.IndexOfByPredicate([Selected](const FRow& Item){ return Item.Index == Selected; }));
        if (Index > 0) Report(TEXT("Game saved"));
    }
}

void USailingVoyageMenu::Confirm(EPage Dialog)
{
    ParentFocus = Focus;
    ParentPage = Page;
    PendingIndex = SelectedSlot();
    Show(Dialog);
}

void USailingVoyageMenu::Delete()
{
    if (!Session->IsBusy() && IsList() && SelectedSlot() > 0) Confirm(EPage::Delete);
}

void USailingVoyageMenu::Back()
{
    PlayMenuSound(BackSound);
    if (Page == EPage::Title) { Confirm(EPage::Exit); return; }
    if (Page == EPage::Delete || Page == EPage::Overwrite || Page == EPage::Exit)
    {
        Show(ParentPage, ParentFocus);
        return;
    }
    if (Page == EPage::Settings)
    {
        Player->Sound().SavePreferences();
        Player->SaveMouseSensitivity();
    }
    if (Session->IsTitle())
    {
        if (Page == EPage::Load) TitleFocus = Library->LatestIndex() == INDEX_NONE ? 1 : 2;
        Show(EPage::Title, TitleFocus);
    }
    else Player->CloseVoyageMenu();
}

void USailingVoyageMenu::Activate(int32 Direction)
{
    if (!Rows.IsValidIndex(Focus)) return;
    const FRow Item = Rows[Focus];
    if (Item.Action == EAction::Cancel) { Back(); return; }
    if (Page == EPage::Settings)
    {
        ChangeSetting(Item.Action, Direction);
        PlayMenuSound(SelectSound);
        return;
    }
    if (Session->IsBusy()) return;
    PlayMenuSound(SelectSound);
    if (Page == EPage::Title) TitleFocus = Focus;
    switch (Item.Action)
    {
    case EAction::New: Session->Start(); break;
    case EAction::Browse: Show(EPage::Load); break;
    case EAction::Options: Show(EPage::Settings); break;
    case EAction::Quit: Confirm(EPage::Exit); break;
    case EAction::Continue:
    case EAction::Slot:
        if (Page == EPage::Save) Confirm(EPage::Overwrite);
        else if (!Session->Start(Item.Index)) Report(TEXT("Unable to load this save"));
        break;
    case EAction::Create:
        if (!Session->Save(Library->FreeIndex(),false)) Report(TEXT("Cannot save right now"));
        break;
    case EAction::Confirm:
        if (Page == EPage::Exit) Player->QuitToDesktop();
        else if (Page == EPage::Return) Session->ReturnToTitle();
        else if (Page == EPage::Delete)
        {
            const bool bDeleted = Library->DeleteManual(PendingIndex);
            Photos.Remove(PendingIndex);
            Show(ParentPage,ParentFocus);
            if (!bDeleted) Report(TEXT("Unable to delete save"));
        }
        else if (Page == EPage::Overwrite)
        {
            Show(ParentPage,ParentFocus);
            if (!Session->Save(PendingIndex,true)) Report(TEXT("Cannot save right now"));
        }
        break;
    default: break;
    }
}

namespace
{
constexpr ESailingAudioBus Buses[] = {ESailingAudioBus::Master, ESailingAudioBus::Music, ESailingAudioBus::World, ESailingAudioBus::Engine};
int32 Limit(const ASailingPlayerController& Player)
{
    return Player.WorldChoiceSelected(EWorldSetting::FrameLimit,0) ? 0 :
        Player.WorldChoiceSelected(EWorldSetting::FrameLimit,1) ? 1 : 2;
}
}

void USailingVoyageMenu::ChangeSetting(EAction Action, int32 Direction)
{
    auto& Sound = Player->Sound();
    switch (Action)
    {
    case EAction::Quality:
        Player->SetWorldChoice(EWorldSetting::Graphics, (Player->QualityIndex()+Direction+5)%5); break;
    case EAction::Limit:
        Player->SetWorldChoice(EWorldSetting::FrameLimit, (Limit(*Player)+Direction+3)%3); break;
    case EAction::Sound: Sound.Toggle(); break;
    case EAction::Sensitivity: Player->SetMouseSensitivity(Player->MouseSensitivity()+.05f*Direction); break;
    default:
        const auto Bus = Buses[int32(Action)-int32(EAction::Master)];
        Sound.SetVolume(Bus, Sound.Volume(Bus)+.05f*Direction);
    }
}

FString USailingVoyageMenu::Value(EAction Action) const
{
    const auto& Sound = Player->Sound();
    switch (Action)
    {
    case EAction::Quality: return SailingQualityLabel(Player->QualityIndex()).ToString();
    case EAction::Limit: return Limit(*Player) == 2 ? Loc::String(TEXT("Unlimited")) : Limit(*Player) ? TEXT("60") : TEXT("30");
    case EAction::Sound: return Loc::String(Sound.Enabled() ? TEXT("On") : TEXT("Off"));
    case EAction::Sensitivity: return FText::AsPercent(Player->MouseSensitivity()).ToString();
    default: return FText::AsPercent(Sound.Volume(Buses[int32(Action)-int32(EAction::Master)])).ToString();
    }
}

void USailingVoyageMenu::NativeTick(const FGeometry& Geometry, float DeltaTime)
{
    Super::NativeTick(Geometry, DeltaTime);
    Animation = FMath::Min(1.f, Animation + DeltaTime/.105f);
    if (Scroll != Destination)
    {
        Scroll = FMath::Lerp(Destination, Scroll, FMath::Exp(-22.f * DeltaTime));
        if (FMath::Abs(Scroll-Destination) < .001f) Scroll = Destination;
        if (IsList()) LoadPhotos();
    }
    if (FPlatformTime::Seconds() >= MessageUntil) Message.Reset();
    if (!HasKeyboardFocus() && Player && Player->VoyageMenu() == this && FSlateApplication::Get().IsActive())
        SetKeyboardFocus();
}

FReply USailingVoyageMenu::NativeOnKeyDown(const FGeometry&, const FKeyEvent& Event)
{
    if (Session->IsTravelling()) return FReply::Handled();
    const FKey Key = Event.GetKey();
    UsePointer(false);
    Input = Key.IsGamepadKey() ? EInput::Pad : EInput::Keys;
    if (Key == EKeys::Up || Key == EKeys::W || Key == EKeys::Gamepad_DPad_Up) Move(-1);
    else if (Key == EKeys::Down || Key == EKeys::S || Key == EKeys::Gamepad_DPad_Down) Move(1);
    else if (Key == EKeys::Home) Select(0);
    else if (Key == EKeys::End) Select(Rows.Num()-1);
    else if (Key == EKeys::PageUp || Key == EKeys::Gamepad_LeftShoulder) Select(Focus-VisibleRows());
    else if (Key == EKeys::PageDown || Key == EKeys::Gamepad_RightShoulder) Select(Focus+VisibleRows());
    else if (IsSettings() && (Key == EKeys::Left || Key == EKeys::Gamepad_DPad_Left)) Activate(-1);
    else if (IsSettings() && (Key == EKeys::Right || Key == EKeys::Gamepad_DPad_Right)) Activate();
    else if (!Event.IsRepeat())
    {
        if (Key == EKeys::Escape || Key == EKeys::Gamepad_FaceButton_Right) Back();
        else if (Key == EKeys::Enter || Key == EKeys::SpaceBar || Key == EKeys::Gamepad_FaceButton_Bottom) Activate();
        else if (Key == EKeys::Delete || Key == EKeys::BackSpace || Key == EKeys::Gamepad_FaceButton_Left) Delete();
    }
    return FReply::Handled();
}

FReply USailingVoyageMenu::NativeOnAnalogValueChanged(const FGeometry&, const FAnalogInputEvent& Event)
{
    if (Session->IsTravelling()) return FReply::Handled();
    const bool bVertical = Event.GetKey() == EKeys::Gamepad_LeftY;
    if (!bVertical && (!IsSettings() || Event.GetKey() != EKeys::Gamepad_LeftX)) return FReply::Handled();
    const float Axis = Event.GetAnalogValue();
    const double Now = FPlatformTime::Seconds();
    if (FMath::Abs(Axis) > .55f && Now >= NextStick)
    {
        UsePointer(false);
        Input = EInput::Pad;
        NextStick = Now + .185;
        if (bVertical) Move(Axis > 0.f ? -1 : 1);
        else Activate(Axis > 0.f ? 1 : -1);
    }
    return FReply::Handled();
}

const USailingVoyageMenu::FTarget* USailingVoyageMenu::Hit(const FGeometry& Geometry, const FPointerEvent& Event) const
{
    const FVector2D Local = Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition());
    return Targets.FindByPredicate([&](const FTarget& Target){ return Target.Rect.IsInside(Local); });
}

FReply USailingVoyageMenu::NativeOnMouseMove(const FGeometry& Geometry, const FPointerEvent& Event)
{
    if (Session->IsTravelling()) return FReply::Handled();
    if (!Event.GetCursorDelta().IsNearlyZero())
    {
        UsePointer(true);
        if (const auto* Target = Hit(Geometry, Event); Target && Target->Row >= 0) Select(Target->Row);
    }
    return FReply::Handled();
}

FReply USailingVoyageMenu::NativeOnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event)
{
    if (Session->IsTravelling()) return FReply::Handled();
    UsePointer(true);
    if (Event.GetEffectingButton() == EKeys::RightMouseButton) Back();
    else if (Event.GetEffectingButton() == EKeys::LeftMouseButton)
        if (const auto* Target = Hit(Geometry, Event))
        {
            if (Target->Row == -1) Back();
            else if (Target->Row == -2) Delete();
            else { Select(Target->Row, false); Activate(Target->Direction); }
        }
    return FReply::Handled();
}

FReply USailingVoyageMenu::NativeOnMouseWheel(const FGeometry&, const FPointerEvent& Event)
{
    if (Session->IsTravelling()) return FReply::Handled();
    UsePointer(true);
    if (IsList() && !FMath::IsNearlyZero(Event.GetWheelDelta()))
    {
        const float Max = float(FMath::Max(0, Rows.Num()-4));
        Destination = FMath::Clamp(Destination - Event.GetWheelDelta(), 0.f, Max);
        const int32 Top = FMath::RoundToInt(Destination) + int32(HasPin());
        if (Focus < Top || Focus >= Top + VisibleRows()) Select(FMath::Clamp(Focus,Top,Top+VisibleRows()-1));
    }
    return FReply::Handled();
}
