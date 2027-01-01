#include "SailingWorldPanel.h"
#include "SailingPanelStyle.h"
#include "SailingPauseArt.h"
#include "SailingVoyageMenu.h"
#include "SailingVoyageSession.h"
#include "SailingPausePages.h"
#include "SailingPlayerController.h"
#include "SailingTrial.h"
#include "SailingVoyageSound.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/DrawElements.h"
#include "Widgets/Input/SSlider.h"
#include "Widgets/Layout/SDPIScaler.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SUniformGridPanel.h"
#include "Widgets/Layout/SWidgetSwitcher.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"

namespace
{
using namespace Sailing::PanelUI;
using Sailing::PauseArt::EIcon;
using Sailing::PauseArt::Icon;
using EPage = ESailingPausePage;

class SSailingCursor final : public SLeafWidget
{
public:
    SLATE_BEGIN_ARGS(SSailingCursor) {}
    SLATE_END_ARGS()
    void Construct(const FArguments&) {}
    FVector2D ComputeDesiredSize(float) const override { return {76,76}; }
    int32 OnPaint(const FPaintArgs&,const FGeometry& Geometry,const FSlateRect&,FSlateWindowElementList& Out,
        int32 Layer,const FWidgetStyle&,bool) const override
    {
        const TArray<FVector2f> Arrow={{38,38},{38,68},{46,58},{56,70},{60,66},{50,54},{62,54},{38,38}};
        FSlateDrawElement::MakeLines(Out,Layer,Geometry.ToPaintGeometry(),Arrow,ESlateDrawEffect::None,Night,true,8.f);
        FSlateDrawElement::MakeLines(Out,Layer+1,Geometry.ToPaintGeometry(),Arrow,ESlateDrawEffect::None,Seafoam,true,4.f);
        return Layer+1;
    }
};

const TCHAR* Title(EPage Page)
{
    switch (Page)
    {
    case EPage::Graphics: return TEXT("Graphics settings");
    case EPage::Sound: return TEXT("Sound settings");
    case EPage::Music: return TEXT("My music");
    case EPage::Controls: return TEXT("Controls");
    case EPage::Language: return TEXT("Language");
    case EPage::Exit: return TEXT("Exit this voyage?");
    default: return TEXT("Voyage overview");
    }
}

TSharedPtr<SWidget> FirstControl(TSharedRef<SWidget> Widget)
{
    if (!Widget->GetVisibility().IsVisible() || !Widget->IsEnabled()) return {};
    if (Widget->SupportsKeyboardFocus()) return Widget;
    FChildren* Children = Widget->GetChildren();
    for (int32 I = 0; I < Children->Num(); ++I)
        if (auto Focus = FirstControl(Children->GetChildAt(I))) return Focus;
    return {};
}

TSharedRef<SWidget> Keycap(const TCHAR* Key)
{
    static const FSlateRoundedBoxBrush KeyBrush(FLinearColor(.023f,.048f,.059f), 3.f, Rule, 1.f);
    return SNew(SBorder).BorderImage(&KeyBrush).Padding(FMargin(6,2))
        .FlowDirectionPreference(EFlowDirectionPreference::LeftToRight)
        [SNew(STextBlock).Text(FText::FromString(Key)).Font(Loc::Font("Bold", 11)).ColorAndOpacity(Ink)];
}

TSharedRef<SWidget> Shortcut(const TCHAR* Key, TAttribute<FText> Label)
{
    return SNew(SHorizontalBox)
        + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)[Keycap(Key)]
        + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(5,0,0,0)[Type(Label, 12, Quiet)];
}

class SSailingPausePanel final : public SCompoundWidget
{
public:
    SLATE_BEGIN_ARGS(SSailingPausePanel) {}
    SLATE_END_ARGS()

    ~SSailingPausePanel() override
    {
        if (Player.IsValid()) Player->OnPausePageChanged.RemoveAll(this);
    }

    void Construct(const FArguments&, ASailingPlayerController* Owner)
    {
        Player = Owner;
        SetFlowDirectionPreference(PanelDirection());
        const auto* Yacht = Owner->GetPawn<ASailingYachtPawn>();
        const TCHAR* Waters = Yacht && Yacht->HasCoralCoast() ? TEXT("Coral Pass") : TEXT("Sea trial");
        static const FSlateRoundedBoxBrush Shell(Night, 9.f, Rule, 1.f);
        const auto Rail = Navigation();
        CursorArt = MakeSailingCursor();
        const auto Sound = MakeSailingSoundPage(*Owner, LibraryButton);
        ChildSlot[SNew(SDPIScaler).DPIScale_Lambda([this] { return MenuScale(); })[SNew(SOverlay)
            + SOverlay::Slot()
            [SNew(SBorder).BorderImage(Solid()).BorderBackgroundColor_Lambda([this] {
                    return Current() == EPage::Preview ? FLinearColor::Transparent : FLinearColor(.004f,.016f,.024f,.58f);
                })
                .OnMouseButtonDown_Lambda([](const FGeometry&, const FPointerEvent&) { return FReply::Handled(); })]
            + SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center).Padding(12)
            [SAssignNew(MenuBox, SBox).WidthOverride(1060).HeightOverride(556)
                [SNew(SBorder).BorderImage(&Shell).Padding(2)
                    [SNew(SVerticalBox)
                        + SVerticalBox::Slot().FillHeight(1)
                        [SNew(SHorizontalBox)
                            + SHorizontalBox::Slot().AutoWidth()
                            [SNew(SBox).WidthOverride_Lambda([this] { return FOptionalSize(Compact() ? 64 : 243); })
                                [SNew(SBorder).BorderImage(Solid()).BorderBackgroundColor(FLinearColor(.015f,.040f,.051f))
                                    .Padding_Lambda([this] { return FMargin(Compact() ? 5 : 14, 18); })[Rail]]]
                            + SHorizontalBox::Slot().FillWidth(1)
                            [SNew(SBorder).BorderImage(Solid()).BorderBackgroundColor(Night)
                                .Padding_Lambda([this] { return Compact() ? FMargin(12,12) : FMargin(28,20); })
                                [SNew(SVerticalBox)
                                    + SVerticalBox::Slot().AutoHeight()
                                    [Type(TAttribute<FText>::CreateLambda([this] {
                                        return Loc::Text(Current() == EPage::Menu ? TEXT("Voyage overview") :
                                            Current() == EPage::Music ? TEXT("Sound settings") : TEXT("Paused"));
                                    }), 13, Seafoam, true)]
                                    + SVerticalBox::Slot().AutoHeight().Padding(0,1,0,14)
                                    [Type(TAttribute<FText>::CreateLambda([this, Waters] {
                                        return Loc::Text(Current() == EPage::Menu ? Waters : Title(Current()));
                                    }), 31, Ink, true)]
                                    + SVerticalBox::Slot().FillHeight(1)
                                    [SAssignNew(Scroll, SScrollBox).ScrollWhenFocusChanges(EScrollWhenFocusChanges::InstantScroll)
                                        .NavigationScrollPadding(4).ScrollBarPadding(FMargin(4,0,0,0))
                                        + SScrollBox::Slot()
                                        [SAssignNew(Pages, SWidgetSwitcher)
                                            + SWidgetSwitcher::Slot()[MakeSailingVoyageOverview(*Owner)]
                                            + SWidgetSwitcher::Slot()[MakeSailingGraphicsPage(*Owner)]
                                            + SWidgetSwitcher::Slot()[Sound]
#if PLATFORM_MAC
                                            + SWidgetSwitcher::Slot()[MakeSailingMusicPage(*Owner)]
#else
                                            + SWidgetSwitcher::Slot()[SNullWidget::NullWidget]
#endif
                                            + SWidgetSwitcher::Slot()[LanguagePage()]
                                            + SWidgetSwitcher::Slot()[ExitPage()]
                                            + SWidgetSwitcher::Slot()[ControlsPage()]]]]]]
                        + SVerticalBox::Slot().AutoHeight()[Divider()]
                        + SVerticalBox::Slot().AutoHeight().Padding(14,6)[Footer()]]]]
            + SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Bottom).Padding(12)
            [SAssignNew(PreviewBox, SBox).WidthOverride(640).Visibility(EVisibility::Collapsed)
                [SNew(SBorder).BorderImage(&Shell).Padding(FMargin(14,9))
                [SNew(SVerticalBox)
                    + SVerticalBox::Slot().AutoHeight().Padding(0,0,0,4)
                    [SNew(SHorizontalBox)
                        + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[Type(Localized(TEXT("Preview scene")), 15, Ink, true)]
                        + SHorizontalBox::Slot().AutoWidth()[SAssignNew(PreviewBack, SButton)
                            .ButtonStyle(&PanelButtonStyle()).ButtonColorAndOpacity(PanelFieldColor).ContentPadding(FMargin(8,3))
                            .OnClicked_Lambda([this] { if (Player.IsValid()) Player->BackFromPause(); return FReply::Handled(); })
                            [Shortcut(TEXT("Esc"), Localized(TEXT("Back")))]]]
                    + SVerticalBox::Slot().AutoHeight()[MakeSailingPresetChoices(*Owner)]]]]]];
        Owner->OnPausePageChanged.AddSP(this, &SSailingPausePanel::ShowPage);
    }

    bool SupportsKeyboardFocus() const override { return true; }

    FCursorReply OnCursorQuery(const FGeometry&, const FPointerEvent&) const override
    {
        return FCursorReply::Cursor(EMouseCursor::Default);
    }

    TOptional<TSharedRef<SWidget>> OnMapCursor(const FCursorReply&) const override
    {
        return CursorArt.ToSharedRef();
    }

    FReply OnFocusReceived(const FGeometry&, const FFocusEvent& Event) override
    {
        return FReply::Handled().SetUserFocus(EntryControl(Current(), Current()), Event.GetCause());
    }

    FReply OnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override
    {
        const FKey Key = Event.GetKey();
        if (Player.IsValid() && Current() == EPage::Menu && Sailing::UsesVoyageSlots(Player->GetWorld()) &&
            (Key == EKeys::F5 || Key == EKeys::F9 || Key == EKeys::F10 ||
             Key == EKeys::Gamepad_FaceButton_Left || Key == EKeys::Gamepad_FaceButton_Top))
        {
            if (!Event.IsRepeat())
                Player->OpenVoyageMenu(Key == EKeys::F10 ? EVoyageMenu::Return :
                    Key == EKeys::F5 || Key == EKeys::Gamepad_FaceButton_Left ? EVoyageMenu::Save : EVoyageMenu::Load);
            return FReply::Handled();
        }
        if (!Event.GetModifierKeys().AnyModifiersDown() && (Event.GetKey()==EKeys::Tab ||
            (Event.GetKey()==EKeys::H && Current()==EPage::Controls)))
        {
            if (Player.IsValid() && !Event.IsRepeat())
            {
                if (Event.GetKey()==EKeys::H) Player->ShowPauseHelp();
                else Player->ToggleInventory();
            }
            return FReply::Handled();
        }
        if (Event.GetKey() == EKeys::P && !Event.GetModifierKeys().AnyModifiersDown() &&
            (Current() == EPage::Graphics || Current() == EPage::Preview))
        {
            if (Player.IsValid() && !Event.IsRepeat())
                Player->OpenPausePage(Current() == EPage::Preview ? EPage::Graphics : EPage::Preview);
            return FReply::Handled();
        }
        if (Key == EKeys::Escape || Key == EKeys::Gamepad_FaceButton_Right || Key == EKeys::Gamepad_Special_Right || Key == EKeys::M)
        {
            if (Player.IsValid() && !Event.IsRepeat())
            {
                if (Key != EKeys::M) Player->BackFromPause();
                else Player->Sound().Toggle();
            }
            return FReply::Handled();
        }
        return SCompoundWidget::OnPreviewKeyDown(Geometry, Event);
    }

private:
    TWeakObjectPtr<ASailingPlayerController> Player;
    TSharedPtr<SWidget> CursorArt;
    TMap<EPage,TSharedPtr<SWidget>> Links;
    TMap<FString,TSharedPtr<SWidget>> LanguageButtons;
    TSharedPtr<SWidget> Resume, Cancel, LibraryButton;
    TSharedPtr<SButton> PreviewBack;
    TSharedPtr<SBox> MenuBox, PreviewBox;
    TSharedPtr<SScrollBox> Scroll;
    TSharedPtr<SWidgetSwitcher> Pages;
    EPage Displayed = EPage::Menu;

    TSharedRef<SWidget> EntryControl(EPage Page, EPage From) const
    {
        if (Page == EPage::Preview) return PreviewBack.ToSharedRef();
        if (Page == EPage::Menu)
        {
            if (auto Link = Links.FindRef(From); From != Page && Link) return Link.ToSharedRef();
            return Resume.ToSharedRef();
        }
        if (Page == EPage::Exit) return Cancel.ToSharedRef();
        if (Page == EPage::Language) return LanguageButtons.FindChecked(Loc::Preference()).ToSharedRef();
        if (Page == EPage::Sound && From == EPage::Music && LibraryButton) return LibraryButton.ToSharedRef();
        if (auto First = FirstControl(Pages->GetWidget(int32(Page)).ToSharedRef())) return First.ToSharedRef();
        return Resume.ToSharedRef();
    }

    void ShowPage(EPage Page)
    {
        // Switch the actual Slate child before assigning focus. A bound index updates at prepass,
        // after the key event, when the destination button would still be outside the focus path.
        const bool bPreview = Page == EPage::Preview;
        MenuBox->SetVisibility(bPreview ? EVisibility::Collapsed : EVisibility::Visible);
        PreviewBox->SetVisibility(bPreview ? EVisibility::Visible : EVisibility::Collapsed);
        Pages->SetActiveWidgetIndex(int32(bPreview ? EPage::Graphics : Page));
        Scroll->ScrollToStart();
        const auto Target = EntryControl(Page, Displayed);
        Displayed = Page;
        FSlateApplication::Get().SetKeyboardFocus(Target, EFocusCause::Navigation);
        if (Page == EPage::Language) Scroll->ScrollDescendantIntoView(Target, false);
    }

    EPage Current() const { return Player.IsValid() ? Player->PausePage() : EPage::Menu; }
    float MenuScale() const
    {
        // Unreal scales the whole viewport by its shorter side. Give text and controls a
        // readable floor, and let the navigation collapse and the contents scroll instead.
        const float Scale = GetTickSpaceGeometry().GetAccumulatedLayoutTransform().GetScale();
        return Scale > 0.f ? FMath::Max(1.f, .90f / Scale) : 1.f;
    }
    bool Compact() const
    {
        const float Width = GetTickSpaceGeometry().GetLocalSize().X / MenuScale();
        return Width > 0.f && Width < 780.f;
    }
    EVisibility FullLabels() const { return Compact() ? EVisibility::Collapsed : EVisibility::Visible; }

    TSharedRef<SButton> RailButton(EIcon Symbol, const TCHAR* Label, TFunction<void()> Run,
        TAttribute<FText> Detail = {}, TOptional<EPage> Destination = {})
    {
        const bool bResume = Symbol == EIcon::Play;
        const auto Active = [this, Destination] {
            return Destination.IsSet() && (*Destination == Current() || (*Destination == EPage::Sound && Current() == EPage::Music));
        };
        auto Button = SNew(SButton).OnHovered_Lambda([this] { if (Player.IsValid()) Player->InterfaceCue(TEXT("UI_Hover")); }).ButtonStyle(&PanelButtonStyle()).ContentPadding(FMargin(0))
            .ToolTipText(Localized(Label)).AccessibleText(Localized(Label))
            .OnClicked_Lambda([Run = MoveTemp(Run)] { Run(); return FReply::Handled(); })
            [SNew(SHorizontalBox)
                + SHorizontalBox::Slot().AutoWidth()
                [SNew(SBox).WidthOverride(3)[SNew(SBorder).BorderImage(Solid()).Padding(0)
                    .BorderBackgroundColor_Lambda([Active] { return Active() ? Seafoam : FLinearColor::Transparent; })]]
                + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(11,10)
                [Icon(Symbol, bResume ? Night : Ink)]
                + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center).Padding(0,5,8,5)
                [SNew(SVerticalBox).Visibility_Lambda([this] { return FullLabels(); })
                    + SVerticalBox::Slot().AutoHeight()[Type(Localized(Label), 15, bResume ? Night : Ink, true)]
                    + SVerticalBox::Slot().AutoHeight()
                    [SNew(SBox).Visibility(Detail.IsSet() ? EVisibility::Visible : EVisibility::Collapsed)
                        [Type(Detail, 12, Quiet)]]]];
        const TWeakPtr<SButton> WeakButton=Button;
        Button->SetBorderBackgroundColor(TAttribute<FSlateColor>::CreateLambda([WeakButton,Active,bResume]() -> FSlateColor {
            const auto Control=WeakButton.Pin();
            if (Control && Control->HasKeyboardFocus())
                return bResume ? FLinearColor(.98f,.72f,.27f) : FLinearColor(.30f,.16f,.038f);
            return bResume ? Seafoam : Active() ? FLinearColor(.039f,.124f,.131f) : FLinearColor(.023f,.055f,.066f);
        }));
        if (Destination) Links.Add(*Destination, Button);
        return Button;
    }

    TSharedRef<SWidget> Navigation()
    {
        const auto Rows = SNew(SVerticalBox);
        Rows->AddSlot().AutoHeight().Padding(0,0,0,16)
            [SNew(SHorizontalBox)
                + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(10,0,8,0)[Icon(EIcon::Pause, Seafoam)]
                + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
                [SNew(SBox).Visibility_Lambda([this] { return FullLabels(); })[Type(Localized(TEXT("Paused")), 29, Ink, true)]]];
        Resume = RailButton(EIcon::Play, TEXT("Resume"), [this] { if (Player.IsValid()) Player->ResumeFromPause(); });
        Rows->AddSlot().AutoHeight().Padding(0,0,0,14)[Resume.ToSharedRef()];
        const auto Add = [&](EPage Page, EIcon Symbol, const TCHAR* Label, TAttribute<FText> Detail = {}) {
            Rows->AddSlot().AutoHeight().Padding(0,0,0,4)[RailButton(Symbol, Label,
                [this, Page] { if (Player.IsValid()) Player->OpenPausePage(Page); }, Detail, Page)];
        };
        Add(EPage::Menu, EIcon::Overview, TEXT("Voyage overview"));
        Add(EPage::Graphics, EIcon::Display, TEXT("Graphics"), TAttribute<FText>::CreateLambda([this] {
            return Player.IsValid() ? SailingQualityLabel(Player->QualityIndex()) : FText::GetEmpty();
        }));
        Add(EPage::Sound, EIcon::Sound, TEXT("Sound"), TAttribute<FText>::CreateLambda([this] {
            return Loc::Text(Player.IsValid() && Player->Sound().Enabled() ? TEXT("On") : TEXT("Off"));
        }));
        Add(EPage::Controls, EIcon::Controls, TEXT("Controls"));
        Add(EPage::Language, EIcon::Language, TEXT("Language"), TAttribute<FText>::CreateLambda([] {
            return FText::FromString(Loc::ActiveLanguage().Name);
        }));
        Rows->AddSlot().FillHeight(1)[SNullWidget::NullWidget];
        Add(EPage::Exit, EIcon::Exit, TEXT("Exit"));
        return SNew(SScrollBox).ScrollWhenFocusChanges(EScrollWhenFocusChanges::InstantScroll)
            + SScrollBox::Slot().VAlign(VAlign_Fill).FillSize(1)[Rows];
    }

    TSharedRef<SWidget> ControlsPage()
    {
        static const FSliderStyle Slider=FSliderStyle(FCoreStyle::Get().GetWidgetStyle<FSliderStyle>("Slider"))
            .SetNormalThumbImage(FSlateRoundedBoxBrush(Ink,7.f,FVector2f(14,14)))
            .SetHoveredThumbImage(FSlateRoundedBoxBrush(Ink,8.f,FVector2f(16,16)));
        const auto Value=[this] { return Player.IsValid() ? Player->MouseSensitivity() : 1.f; };
        return SNew(SVerticalBox)
            + SVerticalBox::Slot().AutoHeight()[Type(Localized(TEXT("Mouse sensitivity")),15,Ink,true)]
            + SVerticalBox::Slot().AutoHeight().Padding(0,10)
            [SNew(SHorizontalBox)
                + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
                [SNew(SBox).HeightOverride(30)
                    [SNew(SSlider).Style(&Slider).AccessibleText(Localized(TEXT("Mouse sensitivity")))
                    .FlowDirectionPreference(EFlowDirectionPreference::LeftToRight).Value_Lambda(Value)
                    .MinValue(ASailingPlayerController::MinMouseSensitivity).MaxValue(ASailingPlayerController::MaxMouseSensitivity)
                    .StepSize(.05f).RequiresControllerLock(false).SliderBarColor(Seafoam).SliderHandleColor(Ink)
                    .OnValueChanged_Lambda([this](float Scale) { if (Player.IsValid()) Player->SetMouseSensitivity(Scale); })]]
                + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(16,0,0,0)
                [Type(TAttribute<FText>::CreateLambda([Value] { return FText::AsPercent(Value()); }),14,Seafoam,true)]]
            + SVerticalBox::Slot().AutoHeight().Padding(0,16,0,0)
            [Action(Localized(TEXT("Keyboard and mouse · H")), [this] { if (Player.IsValid()) Player->ShowPauseHelp(); })];
    }

    TSharedRef<SWidget> LanguagePage()
    {
        const auto Option = [this](FString Code, TAttribute<FText> Name) {
            const auto Selected = [Code] { return Loc::Preference() == Code; };
            auto Button = SNew(SButton).OnHovered_Lambda([this] { if (Player.IsValid()) Player->InterfaceCue(TEXT("UI_Hover")); }).ButtonStyle(&PanelButtonStyle()).ContentPadding(FMargin(10,7))
                .ButtonColorAndOpacity_Lambda([Selected] { return Selected() ? FLinearColor(.03f,.18f,.16f) : PanelFieldColor; })
                .OnClicked_Lambda([this, Code] {
                    Loc::SetPreference(Code);
                    SetFlowDirectionPreference(PanelDirection());
                    return FReply::Handled();
                })
                [SNew(SHorizontalBox)
                    + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)[Type(Name, 14, Ink)]
                    + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
                    [Type(TAttribute<FText>::CreateLambda([Selected] {
                        return Selected() ? FText::FromString(TEXT("✓")) : FText::GetEmpty();
                    }), 14, Seafoam, true)]];
            LanguageButtons.Add(Code, Button);
            return Button;
        };
        const auto Grid = SNew(SUniformGridPanel).SlotPadding(FMargin(0,0,5,5));
        int32 I = 0;
        for (const auto& Language : Loc::Options())
        {
            Grid->AddSlot(I % 2, I / 2)[Option(Language.Code, FText::FromString(Language.Name))];
            ++I;
        }
        return SNew(SVerticalBox)
            + SVerticalBox::Slot().AutoHeight().Padding(0,0,5,10)[Option(TEXT(""), Localized(TEXT("System language")))]
            + SVerticalBox::Slot().AutoHeight()[Grid];
    }

    TSharedRef<SWidget> ExitPage()
    {
        Cancel = Action(Localized(TEXT("Back")), [this] { if (Player.IsValid()) Player->BackFromPause(); }, true);
        return SNew(SVerticalBox)
            + SVerticalBox::Slot().AutoHeight().Padding(0,0,0,20)
            [Type(Localized(TEXT("The game will close and this sailing session will end.")), 15, Quiet)]
            + SVerticalBox::Slot().AutoHeight()
            [SNew(SHorizontalBox)
                + SHorizontalBox::Slot().AutoWidth().Padding(0,0,8,0)[Cancel.ToSharedRef()]
                + SHorizontalBox::Slot().AutoWidth()[Action(Localized(TEXT("Exit")), [this] {
                    if (Player.IsValid()) Player->QuitToDesktop();
                })]];
    }

    TSharedRef<SWidget> Footer()
    {
        return SNew(SHorizontalBox)
            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,16,0)
                [Shortcut(TEXT("↑ ↓ ← →"), Localized(TEXT("Navigation")))]
            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0,0,16,0)
                [SNew(SBox).Visibility_Lambda([this] { return FullLabels(); })[Shortcut(TEXT("Enter"), Localized(TEXT("Select")))]]
            + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
                [SNew(SBox).HAlign(HAlign_Left).Visibility_Lambda([this] { return FullLabels(); })
                    [Shortcut(TEXT("Tab"), Localized(TEXT("Inventory")))]]
            + SHorizontalBox::Slot().AutoWidth()
                [SNew(SButton).ButtonStyle(&PanelButtonStyle()).ContentPadding(FMargin(8,3)).ButtonColorAndOpacity(PanelFieldColor)
                    .OnClicked_Lambda([this] { if (Player.IsValid()) Player->BackFromPause(); return FReply::Handled(); })
                    [Shortcut(TEXT("Esc"), TAttribute<FText>::CreateLambda([this] {
                        return Loc::Text(Current() == EPage::Menu ? TEXT("Resume") : TEXT("Back"));
                    }))]];
    }
};
}

TSharedRef<SWidget> MakeSailingCursor()
{
    return SNew(SSailingCursor);
}

TSharedRef<SWidget> MakeSailingPausePanel(ASailingPlayerController& Player)
{
    return SNew(SSailingPausePanel, &Player);
}
