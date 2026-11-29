#include "SailingPausePages.h"
#include "SailingPanelStyle.h"
#include "SailingPauseArt.h"
#include "SailingMusicLibrary.h"
#include "SailingPlayerController.h"
#include "SailingVoyageSound.h"
#include "Widgets/Input/SSlider.h"
#include "Widgets/Notifications/SProgressBar.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Views/SListView.h"
#include "Widgets/Views/STableRow.h"

namespace
{
using namespace Sailing::PanelUI;

TSharedRef<SWidget> VolumeRow(TWeakObjectPtr<ASailingPlayerController> Player, ESailingAudioBus Bus,
    const TCHAR* Title, TAttribute<FText> Description)
{
    static const FSliderStyle Slider = FSliderStyle(FCoreStyle::Get().GetWidgetStyle<FSliderStyle>("Slider"))
        .SetNormalThumbImage(FSlateRoundedBoxBrush(FLinearColor::White, 7.f, FVector2f(14,14)))
        .SetHoveredThumbImage(FSlateRoundedBoxBrush(FLinearColor::White, 8.f, FVector2f(16,16)));
    static const FProgressBarStyle Track = FProgressBarStyle()
        .SetBackgroundImage(FSlateRoundedBoxBrush(Rule, 2.f))
        .SetFillImage(FSlateRoundedBoxBrush(FLinearColor::White, 2.f));
    const auto Value = [Player, Bus] { return Player.IsValid() ? Player->Sound().Volume(Bus) : 0.f; };
    return SNew(SHorizontalBox)
        + SHorizontalBox::Slot().FillWidth(.42f).VAlign(VAlign_Center).Padding(0,0,12,0)
        [SNew(SVerticalBox)
            + SVerticalBox::Slot().AutoHeight()[Type(Localized(Title), 15, Ink, true)]
            + SVerticalBox::Slot().AutoHeight().Padding(0,2,0,0)[Type(Description, 12, Quiet)]]
        + SHorizontalBox::Slot().FillWidth(.58f).VAlign(VAlign_Center)
        [SNew(SOverlay).FlowDirectionPreference(EFlowDirectionPreference::LeftToRight)
            + SOverlay::Slot().VAlign(VAlign_Center).Padding(7,0)
            [SNew(SBox).HeightOverride(4)
                [SNew(SProgressBar).Style(&Track).Percent_Lambda(Value).BorderPadding(FVector2D::ZeroVector)
                    .BarFillStyle(EProgressBarFillStyle::Scale).FillColorAndOpacity(Seafoam)]]
            + SOverlay::Slot().VAlign(VAlign_Center)
            [SNew(SBox).HeightOverride(30)
                [SNew(SSlider).Style(&Slider).AccessibleText(Localized(Title)).Value_Lambda(Value)
                    .RequiresControllerLock(false).StepSize(.05f)
                    .SliderBarColor(FLinearColor::Transparent).SliderHandleColor(Ink)
                    .OnValueChanged_Lambda([Player, Bus](float Level) {
                        if (Player.IsValid()) Player->Sound().SetVolume(Bus, Level);
                    })]]]
        + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(10,0,0,0)
        [SNew(SBox).MinDesiredWidth(54).HAlign(HAlign_Right)
            [Type(TAttribute<FText>::CreateLambda([Value] { return FText::AsPercent(Value()); }), 14, Seafoam, true)]];
}

TAttribute<FText> Examples(const TCHAR* First, const TCHAR* Second)
{
    return TAttribute<FText>::CreateLambda([First, Second] {
        return FText::FromString(Loc::String(First) + TEXT(" · ") + Loc::String(Second));
    });
}

#if PLATFORM_MAC
class SSailingMusicPage final : public SCompoundWidget
{
public:
    SLATE_BEGIN_ARGS(SSailingMusicPage) {}
    SLATE_END_ARGS()

    void Construct(const FArguments&, ASailingPlayerController* InPlayer)
    {
        Player = InPlayer;
        RefreshTracks();
        const auto HasTracks = TAttribute<bool>::CreateLambda([this] { return !Tracks.IsEmpty(); });
        const auto Files = Action(Localized(TEXT("Add files…")), [this] { Import(false); }, true);
        const auto Folder = Action(Localized(TEXT("Add folder…")), [this] { Import(true); });
        ChildSlot[SNew(SVerticalBox)
            + SVerticalBox::Slot().AutoHeight()
            [SNew(SBorder).BorderImage(Solid()).BorderBackgroundColor(PanelFieldColor).Padding(16)
                [SNew(SVerticalBox)
                    + SVerticalBox::Slot().AutoHeight()
                    [SNew(SHorizontalBox)
                        + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,12,0)
                        [Sailing::PauseArt::Icon(Sailing::PauseArt::EIcon::Music, Seafoam)]
                        + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
                        [Type(TAttribute<FText>::CreateLambda([this] {
                            return Tracks.IsEmpty() ? Loc::Text(TEXT("No tracks added")) :
                                FText::FromString(Loc::Format(TEXT("Tracks · {0}"), {Tracks.Num()}));
                        }), 18, Ink, true)]]
                    + SVerticalBox::Slot().AutoHeight().Padding(0,8,0,12)
                    [Type(Localized(TEXT("MP3, AAC, M4A, WAV, FLAC and AIFF")), 13, Quiet)]
                    + SVerticalBox::Slot().AutoHeight()[SNew(SHorizontalBox)
                        + SHorizontalBox::Slot().AutoWidth().Padding(0,0,8,0)[Files]
                        + SHorizontalBox::Slot().AutoWidth()[Folder]]]]
            + SVerticalBox::Slot().AutoHeight()
            [SNew(SBox).HeightOverride(140).Visibility_Lambda([this] {
                    return Tracks.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible;
                })
                [SAssignNew(List, SListView<FTrack>).ListItemsSource(&Tracks).SelectionMode(ESelectionMode::Single)
                    .OnGenerateRow_Lambda([this](FTrack Track, const TSharedRef<STableViewBase>& Table) {
                        const auto Name = FText::FromString(Player->Sound().MusicLibrary().Title(*Track));
                        return SNew(STableRow<FTrack>, Table).Padding(FMargin(7,4))
                            [SNew(SHorizontalBox)
                                + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
                                [SNew(SBox).WidthOverride(26)[Type(TAttribute<FText>::CreateLambda([this, Track] {
                                    return Player.IsValid() && Player->Sound().IsLocalStation() &&
                                        Player->Sound().MusicLibrary().CurrentTrack() == *Track
                                        ? FText::FromString(TEXT("▶")) : FText::AsNumber(*Track + 1);
                                }), 12, Seafoam)]]
                                + SHorizontalBox::Slot().FillWidth(1)
                                [SNew(STextBlock).Text(Name).ToolTipText(Name).Font(Loc::Font("Regular", 13))
                                    .ColorAndOpacity(Ink).OverflowPolicy(ETextOverflowPolicy::Ellipsis)]];
                    })
                    .OnMouseButtonClick_Lambda([this](FTrack Track) { Play(Track); })
                    .OnKeyDownHandler_Lambda([this](const FGeometry&, const FKeyEvent& Event) {
                        if (Event.GetKey() != EKeys::Enter && Event.GetKey() != EKeys::SpaceBar) return FReply::Unhandled();
                        const auto Selection = List->GetSelectedItems();
                        if (!Selection.IsEmpty()) Play(Selection[0]);
                        return FReply::Handled();
                    })]]
            + SVerticalBox::Slot().AutoHeight().Padding(0,8,0,0)
            [SNew(SHorizontalBox).Visibility_Lambda([this] {
                return Tracks.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible;
            })
                + SHorizontalBox::Slot().AutoWidth().Padding(0,0,8,0)
                [Action(TAttribute<FText>::CreateLambda([this] {
                    return Loc::Text(Player.IsValid() && Player->Sound().IsLocalStation() ? TEXT("Stop") : TEXT("Play"));
                }), [this] {
                    if (!Player.IsValid()) return;
                    auto& Sound = Player->Sound();
                    if (Sound.IsLocalStation()) Sound.StopLocalMusic();
                    else
                    {
                        const auto Selection = List->GetSelectedItems();
                        Sound.PlayLocalTrack(Selection.IsEmpty() ? FMath::Max(0, Sound.MusicLibrary().CurrentTrack()) : *Selection[0]);
                    }
                }, false, HasTracks)]
                + SHorizontalBox::Slot().AutoWidth()
                [Action(Localized(TEXT("Next track")), [this] {
                    if (Player.IsValid() && !Tracks.IsEmpty())
                        Play(Tracks[(Player->Sound().MusicLibrary().CurrentTrack() + 1) % Tracks.Num()]);
                }, false, HasTracks)]]
            + SVerticalBox::Slot().AutoHeight().Padding(0,10,0,0)
            [Type(TAttribute<FText>::CreateLambda([this] {
                if (!Player.IsValid()) return FText::GetEmpty();
                const auto& Sound = Player->Sound();
                const auto& Music = Sound.MusicLibrary();
                if (const FString Status = Music.Status(); !Status.IsEmpty()) return FText::FromString(Status);
                if (Sound.IsLocalStation())
                    return Loc::Text(Sound.Enabled() ? TEXT("Playing from My music") : TEXT("Sound muted  ·  M to enable"));
                return FText::GetEmpty();
            }), 12, Quiet)]];
    }
private:
    using FTrack = TSharedPtr<int32>;
    TWeakObjectPtr<ASailingPlayerController> Player;
    TArray<FTrack> Tracks;
    TSharedPtr<SListView<FTrack>> List;

    void RefreshTracks()
    {
        if (!Player.IsValid()) return;
        // Imports append to the library. Preserve the selection and row identity.
        for (int32 I = Tracks.Num(); I < Player->Sound().MusicLibrary().Count(); ++I)
            Tracks.Add(MakeShared<int32>(I));
        if (List) List->RequestListRefresh();
    }

    void Import(bool bFolder)
    {
        if (!Player.IsValid()) return;
        Player->Sound().MusicLibrary().Choose(bFolder);
        RefreshTracks();
        Player->UpdatePointerMode();
    }

    void Play(FTrack Track)
    {
        if (!Player.IsValid() || !Track) return;
        Player->Sound().PlayLocalTrack(*Track);
        List->SetSelection(Track, ESelectInfo::Direct);
        List->RequestScrollIntoView(Track);
    }
};
#endif
}

TSharedRef<SWidget> MakeSailingSoundPage(ASailingPlayerController& Owner, TSharedPtr<SWidget>& LibraryButton)
{
    using namespace Sailing::PanelUI;
    const TWeakObjectPtr<ASailingPlayerController> Player(&Owner);
    const auto Rows = SNew(SVerticalBox);
    Rows->AddSlot().AutoHeight()
        [SNew(SHorizontalBox)
            + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[Type(Localized(TEXT("Master")), 16, Ink, true)]
            + SHorizontalBox::Slot().AutoWidth()[Action(TAttribute<FText>::CreateLambda([Player] {
                return FText::FromString(Loc::String(Player.IsValid() && Player->Sound().Enabled() ? TEXT("Sound on") : TEXT("Sound off")) + TEXT("   M"));
            }), [Player] { if (Player.IsValid()) Player->Sound().Toggle(); })]];
    const auto AddBus = [&](ESailingAudioBus Bus, const TCHAR* Title, TAttribute<FText> Detail) {
        Rows->AddSlot().AutoHeight().Padding(0,9,0,9)[Divider()];
        Rows->AddSlot().AutoHeight()[VolumeRow(Player, Bus, Title, Detail)];
    };
    AddBus(ESailingAudioBus::Master,TEXT("Master"),Examples(TEXT("World"),TEXT("Music")));
    AddBus(ESailingAudioBus::Ambience,TEXT("Ambience"),Examples(TEXT("City"),TEXT("Weather")));
    AddBus(ESailingAudioBus::Effects,TEXT("Effects"),Examples(TEXT("Footsteps"),TEXT("Tools")));
    AddBus(ESailingAudioBus::People,TEXT("People"),Examples(TEXT("Passengers"),TEXT("Crowds")));
    AddBus(ESailingAudioBus::Interface,TEXT("Interface"),Examples(TEXT("Controls"),TEXT("Purchases")));
    AddBus(ESailingAudioBus::Music, TEXT("Music"), Examples(TEXT("Radio"), TEXT("Onboard shanty band")));
    AddBus(ESailingAudioBus::World, TEXT("World"), Examples(TEXT("Horn"), TEXT("Bell")));
    AddBus(ESailingAudioBus::Engine, TEXT("Engine"), Examples(TEXT("Yacht"), TEXT("Jet ski")));
#if PLATFORM_MAC
    Rows->AddSlot().AutoHeight().Padding(0,12,0,10)[Divider()];
    const auto Library = Action(Localized(TEXT("My music")), [Player] {
        if (Player.IsValid()) Player->OpenPausePage(ESailingPausePage::Music);
    });
    LibraryButton = Library;
    Rows->AddSlot().AutoHeight()[SNew(SHorizontalBox)
        + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
        [Type(TAttribute<FText>::CreateLambda([Player] {
            return Player.IsValid() ? FText::FromString(Player->Sound().StationLabel()) : FText::GetEmpty();
        }), 13, Quiet)]
        + SHorizontalBox::Slot().AutoWidth()[Library]];
#endif
    return Rows;
}

#if PLATFORM_MAC
TSharedRef<SWidget> MakeSailingMusicPage(ASailingPlayerController& Player)
{
    return SNew(SSailingMusicPage, &Player);
}
#endif
