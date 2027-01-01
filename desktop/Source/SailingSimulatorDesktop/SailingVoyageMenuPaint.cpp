#include "SailingVoyageMenu.h"

#include "Engine/Texture2D.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/DrawElements.h"
#include "SailingPanelStyle.h"
#include "SailingSaveLibrary.h"
#include "SailingVoyageSession.h"

namespace
{
using namespace Sailing::PanelUI;
constexpr float Pitch = 180, Top = 184, Left = 136, CardWidth = 852;
const FLinearColor White(.98f,1.f,.99f), Pale(.74f,.85f,.86f), Mint(.43f,.98f,.80f);

struct FMenuPainter
{
    const FGeometry& G;
    FSlateWindowElementList& Out;
    int32 Layer;

    FPaintGeometry Rect(float X, float Y, float W, float H) const
    {
        return G.ToPaintGeometry(FVector2f(W,H), FSlateLayoutTransform(FVector2f(X,Y)));
    }
    void Box(float X, float Y, float W, float H, FLinearColor Color) const
    {
        FSlateDrawElement::MakeBox(Out, Layer, Rect(X,Y,W,H), Solid(), ESlateDrawEffect::None, Color);
    }
    void Path(TArray<FVector2f> Points, float Weight, FLinearColor Color) const
    {
        FSlateDrawElement::MakeLines(Out, Layer, G.ToPaintGeometry(), MoveTemp(Points), ESlateDrawEffect::None, Color, true, Weight);
    }
    void Fade(float X, float Y, float W, float H, FLinearColor Color, float Plateau) const
    {
        FLinearColor Clear = Color;
        Clear.A = 0;
        TArray<FSlateGradientStop> Stops;
        Stops.Emplace(FVector2f(0,0),Color);
        Stops.Emplace(FVector2f(Plateau,0),Color);
        Stops.Emplace(FVector2f(W,0),Clear);
        FSlateDrawElement::MakeGradient(Out,Layer,Rect(X,Y,W,H),MoveTemp(Stops),Orient_Vertical);
    }
    // Text baseline, hit testing and the viewport all use the same 1080-unit reference height.
    float Label(FString Text, float X, float Center, float Size, FLinearColor Color, float MaxWidth = 1000,
        int32 Tracking = 0, bool bRight = false) const
    {
        auto Font = Loc::Font("Regular",Size);
        Font.LetterSpacing = Tracking;
        const auto Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
        auto Extent = Measure->Measure(Text,Font);
        if (Extent.X > MaxWidth)
        {
            Font.Size = FMath::Max(18.f,float(Size*MaxWidth/Extent.X));
            Extent = Measure->Measure(Text,Font);
            if (Extent.X > MaxWidth)
            {
                const int32 Count = Measure->FindLastWholeCharacterIndexBeforeOffset(Text,Font,MaxWidth-30);
                Text = Text.Left(FMath::Max(0,Count))+TEXT("…");
                Extent = Measure->Measure(Text,Font);
            }
        }
        FSlateDrawElement::MakeText(Out,Layer,Rect(bRight ? X-Extent.X : X,Center-Extent.Y*.5f,Extent.X,Extent.Y),
            Text,Font,ESlateDrawEffect::None,Color);
        return Extent.X;
    }
    void Marker(float X, float Y, float Amount) const
    {
        const float W = 15 + Amount*17;
        Path({{X-W,Y},{X-6,Y}},2.3f,Mint);
        Path({{X-7,Y},{X,Y-7},{X+7,Y},{X,Y+7},{X-7,Y}},2.8f,Mint);
    }
};

FString Stamp(const FSailingSlot& Item)
{
    const FDateTime Local = Item.SavedUtc + FTimespan::FromMinutes(
        FMath::RoundToInt((FDateTime::Now()-FDateTime::UtcNow()).GetTotalMinutes()));
    const int32 Total = int32(Item.PlaySeconds);
    return FString::Printf(TEXT("%s     ·     %02d:%02d:%02d"), *Local.ToString(TEXT("%d.%m.%Y   %H:%M")),
        Total/3600, (Total/60)%60, Total%60);
}
}

int32 USailingVoyageMenu::NativePaint(const FPaintArgs& Args, const FGeometry& Geometry,
    const FSlateRect& Cull, FSlateWindowElementList& Out, int32 Layer, const FWidgetStyle& Style, bool Enabled) const
{
    using namespace Sailing::PanelUI;
    Layer = Super::NativePaint(Args, Geometry, Cull, Out, Layer, Style, Enabled);
    if (!Library || !Session) return Layer;
    const auto Size = Geometry.GetLocalSize();
    const float Scale = FMath::Min(float(Size.Y/1080.), float(Size.X/1350.));
    if (Scale <= 0.f) return Layer;
    const float W = Size.X/Scale, H = Size.Y/Scale;
    const FVector2f Origin(0,(Size.Y-1080.f*Scale)*.5f);
    const auto G = Geometry.MakeChild(FVector2f(W,1080),FSlateLayoutTransform(Scale,Origin));
    FMenuPainter P{G,Out,Layer+1};
    Targets.Reset();
    const auto Target = [&](float X,float Y,float WidthPx,float Height,int32 Row,int32 Direction=1)
    {
        const FVector2D Start = FVector2D(Origin) + FVector2D(X,Y)*Scale;
        Targets.Add({FBox2D(Start,Start+FVector2D(WidthPx,Height)*Scale),Row,Direction});
    };
    const bool bTitle = Page == EVoyageMenu::Title;
    const bool bList = IsList();
    const bool bSettings = IsSettings();
    const float Anim = FMath::InterpEaseOut(0.f,1.f,Animation,3.f);
    const float Edge = bTitle ? 630 : 1020;
    if (Background)
    {
        // Keep the mast at the same relative position when cropping to fit.
        const float BW = FMath::Max(W, H*2.f), BH = BW*.5f;
        FSlateBrush Brush;
        Brush.SetResourceObject(Background);
        Brush.DrawAs = ESlateBrushDrawType::Image;
        FSlateDrawElement::MakeBox(Out, P.Layer++, P.Rect((W-BW)*.69f,(1080-BH)*.5f,BW,BH), &Brush);
    }
    P.Fade(0,(1080-H)*.5f,FMath::Min(W,Edge+625),H,FLinearColor(.003f,.014f,.023f,.91f),Edge);
    ++P.Layer;
    if (bTitle)
    {
        // Original paired sails above a two-stroke waterline.
        P.Path({{Left,209},{Left+46,134},{Left+46,207},{Left,209}},3.2f,Mint);
        P.Path({{Left+58,151},{Left+89,206},{Left+58,206},{Left+58,151}},3.2f,White);
        P.Path({{Left-1,222},{Left+27,227},{Left+61,218},{Left+91,222}},3.2f,Mint);
        P.Label(TEXT("SAILING"),Left+123,160,52,White,490,100);
        P.Label(TEXT("SIMULATOR PRO"),Left+126,215,19,Mint,486,220);
        for (int32 I=0; I<Rows.Num(); ++I)
        {
            const bool bSelected = I == Focus;
            const float Y = 414 + I*82 + (Rows[I].Action == EAction::Quit ? 50 : 0);
            if (bSelected)
            {
                P.Fade(Left-34,Y-37,584,74,FLinearColor(.09f,.38f,.34f,.32f),135);
                P.Marker(Left+14,Y,Anim);
            }
            if (Rows[I].Action == EAction::Quit)
                P.Box(Left+46,Y-71,122,1.6f,FLinearColor(.42f,.69f,.70f,.57f));
            P.Label(Rows[I].Text,Left+46+(bSelected ? Anim*12 : 0),Y,bSelected ? 33 : 29,
                bSelected ? White : Pale,520);
            Target(Left-34,Y-38,560,76,I);
        }
    }
    else if (bList)
    {
        P.Label(Loc::String(Page == EVoyageMenu::Load ? TEXT("Load game") : TEXT("Save game")),Left,101,39,White,665);
        const int32 Count = Library->Slots().Num() - int32(Library->Slots().ContainsByPredicate(
            [](const FSailingSlot& Slot){ return Slot.Index == 0; }));
        P.Label(FString::Printf(TEXT("%02d  /  50"),Count),Left+CardWidth,103,20,Mint,158,20,true);
        P.Box(Left,149,CardWidth,1.5f,Rule);
        if (Rows.IsEmpty()) P.Label(Loc::String(TEXT("No saves yet")),Left,262,26,Pale);
        const int32 Pin = int32(HasPin());
        const float ClipTop = Top+Pitch*Pin, Bottom = Top+Pitch*4;
        for (int32 I=0; I<Rows.Num(); ++I)
        {
            const bool bPinned = I < Pin;
            const float Y = Top+Pitch*(I-(bPinned ? 0 : Scroll));
            const float Start = FMath::Max(Y,bPinned ? Top : ClipTop);
            const float End = FMath::Min(Y+164,Bottom);
            if (Start >= End) continue;
            const bool bActive = I == Focus;
            const auto& Row = Rows[I];
            Target(Left,Start,CardWidth,End-Start,I);
            const auto Bounds = G.MakeChild(FVector2f(CardWidth+80,End-Start),FSlateLayoutTransform(FVector2f(Left-64,Start)));
            Out.PushClip(FSlateClippingZone(Bounds));
            P.Box(Left,Y,CardWidth,164,bActive ? FLinearColor(.021f,.103f,.116f,.98f) : FLinearColor(.009f,.033f,.047f,.92f));
            if (bActive)
            {
                P.Box(Left,Y,5,164,Mint);
                P.Marker(Left-22,Y+82,Anim);
            }
            const auto* Item = Library->Slots().FindByPredicate([&](const FSailingSlot& Card){return Card.Index == Row.Index;});
            if (Item)
            {
                if (auto* Photo = Photos.FindRef(Item->Index).Get())
                {
                    FSlateBrush Brush;
                    Brush.SetResourceObject(Photo);
                    Brush.DrawAs = ESlateBrushDrawType::Image;
                    FSlateDrawElement::MakeBox(Out,P.Layer, P.Rect(Left+16,Y+10,256,144), &Brush);
                }
                else
                {
                    P.Box(Left+16,Y+10,256,144,Night);
                    P.Label(TEXT("SSP"),Left+101,Y+81,22,Pale,140,130);
                }
                const float X = Left+302;
                const FString Badge = Item->Index ? FString::Printf(TEXT("%s  %02d"),*Row.Text,Item->Index) : Row.Text;
                P.Label(Badge,X,Y+33,18,Mint,Item->bRecovered ? 288 : 506);
                P.Label(Item->bDamaged ? Loc::String(TEXT("Damaged save")) : Loc::String(Item->Location),
                    X,Y+80,26,White,514);
                if (!Item->bDamaged) P.Label(Stamp(*Item),X,Y+129,18,Pale,515);
                if (Item->bRecovered) P.Label(Loc::String(TEXT("Backup")),Left+CardWidth-18,Y+33,18,Amber,210,0,true);
            }
            else
            {
                P.Label(TEXT("+"),Left+115,Y+82,45,Mint);
                P.Label(Row.Text,Left+302,Y+82,26,White,514);
            }
            Out.PopClip();
        }
        if (Rows.Num() > 4)
        {
            const float Track = Bottom-ClipTop-16;
            P.Box(Left+CardWidth+16,ClipTop,3,Track,Rule);
            P.Box(Left+CardWidth+16,ClipTop+Track*Scroll/(Rows.Num()-Pin),3,Track*VisibleRows()/(Rows.Num()-Pin),Mint);
        }
    }
    else if (bSettings)
    {
        P.Label(Loc::String(TEXT("Settings")),Left,114,39,White);
        P.Box(Left,167,CardWidth,1.5f,Rule);
        for (int32 I=0; I<Rows.Num(); ++I)
        {
            const float Y = 243 + I*76 + (I>=2 ? 31 : 0) + (I>=7 ? 31 : 0);
            if (I==2 || I==7) P.Box(Left,Y-54,CardWidth,1.5f,Rule);
            if (I==Focus)
            {
                P.Marker(Left-15,Y,Anim);
                P.Fade(Left,Y-35,CardWidth,70,FLinearColor(.055f,.23f,.23f,.52f),CardWidth-15);
            }
            P.Label(Rows[I].Text,Left+21,Y,25,I==Focus?White:Pale,438);
            P.Label(TEXT("‹"),Left+495,Y,32,Mint);
            P.Label(Value(Rows[I].Action),Left+762,Y,24,White,226,0,true);
            P.Label(TEXT("›"),Left+803,Y,32,Mint);
            Target(Left,Y-35,546,70,I,-1);
            Target(Left+546,Y-35,CardWidth-546,70,I,1);
        }
    }
    else
    {
        const TCHAR* Question = Page == EVoyageMenu::Exit ? TEXT("Quit the game?") : Page == EVoyageMenu::Delete ?
            TEXT("Delete this save?") : Page == EVoyageMenu::Overwrite ? TEXT("Overwrite this save?") : TEXT("Return to the main menu?");
        P.Label(Loc::String(Question),Left,329,37,White,915);
        if (Page == EVoyageMenu::Return)
            P.Label(Loc::String(Session->CanSave() ? TEXT("Your voyage will be saved automatically.") :
                TEXT("Unsafe to save. Unsaved progress will be lost.")),Left,408,21,Pale,920);
        else if (PendingIndex>0)
            P.Label(FString::Printf(TEXT("%s  %02d"),*Loc::String(TEXT("Manual save")),PendingIndex),Left,408,21,Mint);
        for (int32 I=0; I<Rows.Num(); ++I)
        {
            const float Y = 535+I*88;
            if (I==Focus) P.Marker(Left+8,Y,Anim);
            P.Label(Rows[I].Text,Left+49,Y,29,I==Focus?White:Pale,790);
            Target(Left-15,Y-42,CardWidth,84,I);
        }
    }
    ++P.Layer;
    FString Status = Message;
    if (Session->IsBusy()) Status = Loc::String(TEXT("Please wait…"));
    else if (Status.IsEmpty() && Page == EVoyageMenu::Save && Library->FreeIndex()==INDEX_NONE)
        Status = Loc::String(TEXT("All 50 slots are full. Overwrite or delete a save."));
    if (!Status.IsEmpty()) P.Label(Status,Left,932,18,White,916);

    // Every footer action is also a mouse target, including Back in an empty catalogue.
    const bool bPad = Input==EInput::Pad, bMouse = Input==EInput::Mouse;
    float X = Left;
    const auto Hint = [&](FString Key, const TCHAR* Text, int32 Row)
    {
        const float X0 = X;
        X += P.Label(Key,X,1001,18,Mint,115) + 13;
        X += P.Label(Loc::String(Text),X,1001,18,White,bTitle ? 152 : 203) + 41;
        Target(X0-8,974,X-X0-20,54,Row);
    };
    if (!Rows.IsEmpty())
        Hint(bMouse?Loc::String(TEXT("LMB")):bPad?TEXT("A"):TEXT("Enter"), bSettings?TEXT("Change"):TEXT("Select"), Focus);
    if (!bTitle) Hint(bMouse?Loc::String(TEXT("RMB")):bPad?TEXT("B"):TEXT("Esc"),TEXT("Back"),-1);
    else Hint(bMouse?Loc::String(TEXT("RMB")):bPad?TEXT("B"):TEXT("Esc"),TEXT("Quit game"),-1);
    if (bList && SelectedSlot()>0) Hint(bMouse?TEXT("×"):bPad?TEXT("X"):TEXT("Del"),TEXT("Delete"),-2);
    return P.Layer;
}
