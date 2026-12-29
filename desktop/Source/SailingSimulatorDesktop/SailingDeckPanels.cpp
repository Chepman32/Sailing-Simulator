#include "SailingTrial.h"

#include "SailingCanvasText.h"
#include "Engine/Canvas.h"
#include "Engine/Font.h"
#include "Internationalization/BreakIterator.h"
#include "SailingExplorer.h"
#include "SailingMegaIsland.h"
#include "SailingPlayerController.h"
#include "SailingWallet.h"
#include "SailingLocalization.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/SlateRenderer.h"

namespace SailingDeck
{
using namespace Sailing::Cargo;
namespace Loc = Sailing::Localization;
const FLinearColor Ink(.88, .95, .94), Muted(.55, .72, .73), Disabled(.35, .48, .49);
const FLinearColor Base(.015, .042, .051), Surface(.028, .075, .088), Raised(.042, .110, .124);
const FLinearColor LineInk(.085, .192, .209), Accent(.32, .91, .79), Amber(1., .64, .29);

struct FDeckPainter
{
    ASailingTrialHUD& Hud;
    UCanvas& Canvas;
    UFont& Font;
    UTexture2D* InventoryArt;
    UTexture2D* CargoArt;
    FVector2D Mouse;

    void Rect(double X, double Y, double W, double H, FLinearColor Color) const
    {
        Hud.DrawRect(Color, X, Y, W, H);
    }

    void Line(FVector2D A, FVector2D B, FLinearColor Color, float Width = 1.f) const
    {
        Hud.DrawLine(A.X, A.Y, B.X, B.Y, Color, Width);
    }

    void Text(const FString& Value, double X, double Y, float Size = 16.f, FLinearColor Color = Ink, bool bBold = false, double MaxWidth = 0.) const
    {
        Sailing::DrawCanvasText(Canvas, Loc::String(Value), {X, Y},
            Loc::Font(bBold ? TEXT("Bold") : TEXT("Regular"), Size), Color, MaxWidth);
    }

    void Target(FName Id, double X, double Y, double W, double H) const
    {
        Hud.AddHitBox(FVector2D(X, Y) * Hud.InputScale(), FVector2D(W, H) * Hud.InputScale(), Id, true);
    }

    bool Hover(double X, double Y, double W, double H) const
    {
        return FBox2D({X, Y}, {X + W, Y + H}).IsInside(Mouse);
    }

    void Button(FName Id, const FString& Label, double X, double Y, double W, double H = 42.,
                bool bEnabled = true, bool bPrimary = false) const
    {
        const bool bHover = bEnabled && Hover(X, Y, W, H);
        const FLinearColor Fill = bPrimary && bEnabled ? (bHover ? FLinearColor(.46, .99, .88) : Accent)
            : bHover ? LineInk : Raised;
        Rect(X, Y, W, H, Fill);
        Text(Label, X + 14., Y + (H - 23.) * .5, 16., bEnabled ? (bPrimary ? Base : Ink) : Disabled, bPrimary, W - 28.);
        if (bEnabled) Target(Id, X, Y, W, H);
    }

    void Icon(EItem Item, double X, double Y, double Size) const
    {
        const int32 I = int32(Item);
        if (IsGear(Item) && InventoryArt)
        {
            constexpr float Inset = 10.f / 1536.f;
            Hud.DrawTexture(InventoryArt, X, Y, Size, Size, (I % 3) / 3.f + Inset, (I / 3) / 2.f,
                1.f / 3.f - 2.f * Inset, .5f, FLinearColor::White);
        }
        else if (Item != EItem::None && CargoArt)
        {
            const int32 Tile = I - GearCount;
            Hud.DrawTexture(CargoArt, X, Y, Size, Size, (Tile % 6) / 6.f, (Tile / 6) / 4.f, 1.f / 6, .25f);
        }
    }

    double Paragraph(const FString& Source, double X, double Y, double Width, int32 Size, FLinearColor Color, bool bBold = false) const
    {
        const auto Face = Loc::Font(bBold ? TEXT("Bold") : TEXT("Regular"), Size);
        const FString Display = Loc::String(Source);
        const auto Breaks = FBreakIterator::CreateLineBreakIterator();
        Breaks->SetStringRef(Display);
        int32 Start = 0;
        int32 LastBreak = Breaks->ResetToBeginning();
        for (int32 End = Breaks->MoveToNext(); End != INDEX_NONE; End = Breaks->MoveToNext())
        {
            const FString Candidate = Display.Mid(Start, End - Start).TrimStartAndEnd();
            if (LastBreak > Start && Sailing::ShapeCanvasText(Candidate, Face)->GetMeasuredWidth() > Width)
            {
                Text(Display.Mid(Start, LastBreak - Start).TrimStartAndEnd(), X, Y, Size, Color, bBold, Width);
                Y += Size * 1.6;
                Start = LastBreak;
            }
            LastBreak = End;
        }
        Text(Display.Mid(Start).TrimStartAndEnd(), X, Y, Size, Color, bBold, Width);
        return Y + Size * 1.6;
    }
};

FLinearColor RarityInk(ERarity Value)
{
    const FLinearColor Palette[] = {Muted, Accent, FLinearColor(.54, .73, 1.), Amber};
    return Palette[int32(Value)];
}

FString Prices(const FItem& Entry)
{
    if (Entry.Buy) return Loc::Format(TEXT("Buy {0}   /   Sell {1}"), {Entry.Buy, Entry.Sell});
    return Loc::Format(TEXT("Sell {0}"), {Entry.Sell});
}

FString Ingredients(const FRecipe& Recipe)
{
    const auto Part = [](EItem Item, int32 Units) {
        return Loc::String(Get(Item).Name) + (Units > 1 ? FString::Printf(TEXT(" ×%d"), Units) : FString());
    };
    TArray<FString> Parts;
    for (const auto& Input : Recipe.Ingredients)
    {
        if (Input.Item == EItem::None) continue;
        FString Label = Part(Input.Item, Input.Units);
        if (Input.Alternative != EItem::None)
            Label = Loc::Format(TEXT("{0} or {1}"), {Label, Part(Input.Alternative, Input.AlternativeUnits)});
        Parts.Add(MoveTemp(Label));
    }
    return Loc::Format(TEXT("Ingredients · {0}"), {FString::Join(Parts, TEXT(", "))});
}

FString PrimaryAction(EItem Item, bool bBrowse, const USailingExplorer& Diver)
{
    const auto& Entry = Get(Item);
    if (bBrowse) return Entry.Buy ? Loc::Format(TEXT("Buy one · {0}"), {Entry.Buy}) : FString();
    switch (Item)
    {
    case EItem::Tank: case EItem::Ticket: return {};
    case EItem::Torch: return Diver.TorchOn() ? TEXT("Switch off torch") : TEXT("Switch on torch");
    case EItem::RedFlare: return TEXT("Launch red flare");
    case EItem::GreenFlare: return TEXT("Launch green flare");
    case EItem::EmptyFlask: return Loc::Format(TEXT("Refill · {0}"), {RefillPrice});
    case EItem::FullFlask:
        if (Diver.AirFraction()>1.f-Diver.ReserveFraction() && Diver.AirFraction()<.999f)
            return Loc::Format(TEXT("Use entire cylinder · +{0}%"),{FMath::CeilToInt((1.f-Diver.AirFraction())*100)});
        return TEXT("Breathe reserve air");
    case EItem::Ration: return TEXT("Eat ration");
    case EItem::Buoy: return TEXT("Place buoy");
    default: return Loc::Format(TEXT("Sell one · {0}"), {Entry.Sell});
    }
}

void DrawDetail(const FDeckPainter& P, const ASailingPlayerController& Player, const ASailingYachtPawn& Yacht,
                double X, double Y, double W, double H)
{
    const bool Browse = Player.InCatalogue();
    const auto Item = Player.SelectedGear();
    P.Rect(X, Y, W, H, Surface);
    if (Item == EItem::None)
    {
        P.Text(TEXT("Empty slot"), X + 24, Y + 23, 25, Ink, true);
        P.Paragraph(TEXT("Collect finds on beaches and the seabed with E, or buy supplies at the harbour."), X + 24, Y + 80, W - 48, 17, Muted);
        return;
    }
    const auto& Entry = Get(Item);
    const auto& Diver = Yacht.Explorer();
    const auto Tint = RarityInk(Entry.Rarity);
    P.Rect(X, Y, W, 2, Tint);
    X += 24; Y += 20; W -= 48;
    P.Rect(X, Y, 96, 96, Base);
    P.Icon(Item, X + 5, Y + 5, 86);
    P.Text(RarityName(Entry.Rarity), X + 115, Y + 2, 14, Tint, true);
    const bool Extended=Diver.TankScale()>1.f;
    P.Paragraph(Extended && Item==EItem::Tank ? TEXT("Extended dive tank") : Entry.Name, X + 115, Y + 26, W - 116, 25, Ink, true);
    Y += 116;
    P.Line({X,Y}, {X+W,Y}, LineInk);
    P.Text(SourceName(Entry.Source), X, Y + 13, 15, Tint, true);
    const FString Use=Extended && Item==EItem::FullFlask ?
        Loc::Format(TEXT("Adds {0}% of the extended tank underwater. The empty cylinder stays with you."),
            {FMath::RoundToInt(100.f*Diver.ReserveFraction())}) : FString(Entry.Use);
    Y = P.Paragraph(Use, X, Y + 43, W, 16, Ink) + 13;
    if (const FRecipe* Recipe = RecipeFor(Item))
        Y = P.Paragraph(Ingredients(*Recipe), X, Y, W, 14, Muted) + 9;
    if (IsGear(Item))
    {
        if (Item == EItem::Tank)
        {
            const float Air = Diver.AirFraction();
            P.Text(Loc::Format(TEXT("Air remaining · {0}%"), {FMath::RoundToInt(Air*100)}), X, Y, 20, Ink, true);
            P.Rect(X, Y + 40, W, 7, Base);
            if (Air > 0) P.Rect(X, Y + 40, W * Air, 7, Air < .22f ? Amber : Accent);
            const int32 S = FMath::RoundToInt(Diver.AirSecondsAtDepth());
            P.Text(Loc::Format(TEXT("Depth · {0} m"), {FString::Printf(TEXT("%.1f"), Diver.DepthM())}), X, Y + 63, 16, Muted);
            P.Text(Diver.DepthM() > .5 ? Loc::Format(TEXT("Time at depth · {0}"), {FString::Printf(TEXT("%d:%02d"), S/60, S%60)}) :
                Loc::String(Air < .995 ? TEXT("Refilling") : TEXT("Full")), X, Y + 93, 16, Muted);
            return;
        }
        const TCHAR* Status = Item == EItem::Torch ? (Diver.TorchOn() ? TEXT("On") : TEXT("Off")) :
            Diver.Away() ? TEXT("At the helm") : Player.CanUseGear(Item) ? TEXT("Ready") : TEXT("Cooling down");
        P.Text(Status, X, Y, 17, Muted);
    }
    else P.Text(Prices(Entry), X, Y, 18, Amber, true);
    Y += 42;
    if (Browse && RecipeFor(Item))
    {
        TArray<FIngredient> Missing;
        const auto Craft=Player.Wallet().PreviewCraft(Item,&Missing);
        P.Button(TEXT("CraftGear"),TEXT("Craft one · C"),X,Y,W,43,
            Craft==ESailingCraftResult::Crafted && !Diver.Incapacitated(),true);
        Y+=51;
        if (Craft==ESailingCraftResult::MissingMaterials)
        {
            TArray<FString> Labels;
            const auto DisplayPart=[](EItem Input,int32 Units) {
                return FString::Printf(TEXT("%s ×%d"),*Loc::String(Get(Input).Name),Units);
            };
            for (const auto& Part : Missing)
            {
                FString Label=DisplayPart(Part.Item,Part.Units);
                if (Part.Alternative!=EItem::None)
                    Label=Loc::Format(TEXT("{0} or {1}"),{Label,DisplayPart(Part.Alternative,Part.AlternativeUnits)});
                Labels.Add(MoveTemp(Label));
            }
            Y=P.Paragraph(Loc::Format(TEXT("Missing: {0}"),{FString::Join(Labels,TEXT(", "))}),X,Y,W,14,Muted)+9;
        }
        else if (Craft==ESailingCraftResult::NoSpace)
            Y=P.Paragraph(TEXT("Inventory full"),X,Y,W,14,Muted)+9;
    }
    const FString Action = PrimaryAction(Item, Browse, Diver);
    if (!Action.IsEmpty())
    {
        P.Button(TEXT("UseGear"), Action, X, Y, W, 43, Player.CanActivateInventory(Yacht), true);
        Y += 51;
    }
    if (!Browse && !IsGear(Item))
    {
        const int32 N = Player.Wallet().Slot(Player.InventorySelection()).Count;
        const bool bExtraSell = Item == EItem::FullFlask || Item == EItem::EmptyFlask || Item == EItem::Ration ||
            Item == EItem::Ticket || Item == EItem::Buoy;
        if (bExtraSell)
        {
            P.Button(TEXT("SellOne"), Loc::Format(TEXT("Sell one · {0}"), {Entry.Sell}), X, Y, W, 37);
            Y += 44;
        }
        if (N > 1)
        {
            P.Button(TEXT("SellStack"), Loc::Format(TEXT("Sell stack · {0}"), {Entry.Sell * N}), X, Y, W, 37);
            Y += 44;
        }
        if (IsCrab(Item))
        {
            P.Button(TEXT("SellCrabs"), Loc::Format(TEXT("Sell catch · {0}"), {Player.Wallet().CrabSaleValue()}), X, Y, W, 37);
            Y += 44;
        }
    }
    FString Hint;
    if ((Browse && Entry.Buy) || (!Browse && Item == EItem::EmptyFlask))
    {
        if (!Player.AtHarbour(Yacht)) Hint = TEXT("Available at the Coral Pass quay. Find the harbour shop on the chart.");
        else if (Player.Coins() < (Browse ? Entry.Buy : RefillPrice)) Hint = TEXT("Not enough coins");
        else if (!Player.CanActivateInventory(Yacht)) Hint = TEXT("Inventory full");
    }
    else if (!Browse && Item == EItem::Ration && Diver.RationRemaining() > 0)
        Hint = Loc::Format(TEXT("Swim boost · {0} s"), {FMath::CeilToInt(Diver.RationRemaining())});
    else if (!Browse && Item == EItem::FullFlask)
        Hint = Player.CanActivateInventory(Yacht) && Diver.AirFraction()>1.f-Diver.ReserveFraction() ?
            Loc::Format(TEXT("Unused air will be lost. Wait until {0}% to use the full reserve."),{FMath::FloorToInt(100.f*(1.f-Diver.ReserveFraction()))}) :
            TEXT("Use underwater when your tank needs air.");
    else if (!Browse && Item == EItem::Buoy) Hint = TEXT("Place from the helm, jet ski or water. Return alongside to recover it.");
    if (!Hint.IsEmpty()) P.Paragraph(Hint, X, Y + 4, W, 14, Muted);
}

void DrawGear(const FDeckPainter& P, const ASailingPlayerController& Player, const ASailingYachtPawn& Yacht, FVector2D Size)
{
    const bool Browse = Player.InCatalogue();
    const double Left = FMath::Max(32., (Size.X - 1320.) * .5);
    const double Right = Size.X - Left;
    const double Top = 150., Bottom = Size.Y - 70.;
    const double Grid = FMath::FloorToDouble(FMath::Min(Bottom - Top, (Right - Left) * .52));
    const int32 Cols = Player.InventoryColumns();
    const double Pitch = Grid / Cols, Cell = Pitch - 3.;
    P.Rect(0, 0, Size.X, Size.Y, Base.CopyWithNewOpacity(.97f));
    P.Text(TEXT("Inventory"), Left, 18, 35, Ink, true, 325);
    P.Text(Loc::Format(TEXT("{0} coins"), {Player.Coins()}), Left + 340, 37, 18, Amber, true);
    if (!Player.IsPaused()) P.Button(TEXT("ChartPage"), TEXT("Map  ·  Q"), Right - 318, 23, 146);
    P.Button(TEXT("Close"), TEXT("Close  ·  Esc"), Right - 160, 23, 160);
    P.Line({Left,81}, {Right,81}, LineInk);
    P.Button(TEXT("HoldPage"), TEXT("Hold · 1"), Left, 93, 180, 40, true, !Browse);
    P.Button(TEXT("CataloguePage"), TEXT("Catalogue · 2"), Left + 187, 93, 205, 40, true, Browse);
    P.Text(Browse ? Loc::Format(TEXT("{0} goods"), {Player.InventoryLength()}) :
        Loc::Format(TEXT("{0} / 100 slots"), {Player.Wallet().Occupied()}), Left + 408, 102, 15, Muted);
    int32 Hovered = INDEX_NONE;
    for (int32 I = 0; I < Player.InventoryLength(); ++I)
    {
        const EItem Item = Player.InventoryItem(I);
        const double X = Left + (I % Cols) * Pitch, Y = Top + (I / Cols) * Pitch;
        const bool Selected = I == Player.InventorySelection(), Hover = P.Hover(X, Y, Cell, Cell);
        P.Rect(X, Y, Cell, Cell, Selected ? Accent : Hover ? Muted : LineInk);
        const double Edge = Selected ? 2. : 1.;
        P.Rect(X + Edge, Y + Edge, Cell - 2*Edge, Cell - 2*Edge, Item == EItem::None ? Base : Raised);
        if (Item != EItem::None)
        {
            const double Art = Cell * (Browse ? .64 : .79);
            P.Icon(Item, X + (Cell - Art) * .5, Y + (Browse ? 4. : (Cell - Art) * .45), Art);
            P.Rect(X + 4, Y + Cell - 5, Cell * .24, 2, RarityInk(Get(Item).Rarity));
            if (Browse)
            {
                const int32 Cost = Get(Item).Buy;
                P.Text(Cost ? FString::FromInt(Cost) : Loc::String(TEXT("Find")), X + 8, Y + Cell - 27, 14, Cost ? Amber : Muted);
            }
            else if (const int32 N = Player.Wallet().Slot(I).Count; N > 1)
            {
                const double Width = N >= 100 ? 34. : N >= 10 ? 25. : 18.;
                P.Rect(X + Cell - Width - 2, Y + Cell - 23, Width, 21, Base);
                P.Text(FString::FromInt(N), X + Cell - Width, Y + Cell - 23, 13, Ink, true);
            }
            if (Hover) Hovered = I;
        }
        P.Target(FName(TEXT("GearEntry"), I + 1), X, Y, Cell, Cell);
    }
    const double DetailX = Left + Grid + 24.;
    DrawDetail(P, Player, Yacht, DetailX, Top, Right - DetailX, Bottom - Top);
    if (Player.AimedMarker(Yacht))
        P.Button(TEXT("RecoverMarker"), TEXT("Recover buoy · B"), DetailX + 24, Bottom - 57, Right - DetailX - 48, 40,
            !Player.IsPaused() && Player.Wallet().RoomFor(EItem::Buoy) != INDEX_NONE);
    P.Text(Browse ? TEXT("Arrows   Select     C   Craft     Enter   Buy     1   Back") :
        TEXT("Arrows   Select     Enter   Action     X   Sell one     Shift+X   Sell stack"),
        Left, Size.Y - 42, 14, Muted, false, Right - Left - 256.);
    P.Text(Player.NoticeText(), Right - 230., Size.Y - 42, 14, Accent, false, 230.);
    if (Hovered != INDEX_NONE)
    {
        const EItem Item = Player.InventoryItem(Hovered);
        const auto& Entry = Get(Item);
        const auto* Recipe = RecipeFor(Item);
        const double W = 500., H = Recipe ? 224. : 182.;
        const double X = FMath::Clamp(P.Mouse.X + 19., 8., Size.X - W - 8.);
        const double Y = P.Mouse.Y + H + 19. < Size.Y ? P.Mouse.Y + 17. : P.Mouse.Y - H - 10.;
        P.Rect(X, Y, W, H, RarityInk(Entry.Rarity));
        P.Rect(X+1, Y+1, W-2, H-2, Base);
        P.Text(Entry.Name, X+15, Y+9, 20, Ink, true, W-30);
        P.Text(Loc::String(RarityName(Entry.Rarity)) + TEXT("   ·   ") + Loc::String(SourceName(Entry.Source)), X+15, Y+45, 14, Accent);
        const double AfterUse = P.Paragraph(Entry.Use, X+15, Y+74, W-30, 14, Ink);
        if (Recipe) P.Paragraph(Ingredients(*Recipe), X+15, AfterUse + 6., W-30, 13, Muted);
        if (!IsGear(Item))
        {
            FString Quote = Prices(Entry);
            if (Item == EItem::EmptyFlask) Quote += TEXT("   ·   ") + Loc::Format(TEXT("Refill · {0}"), {RefillPrice});
            P.Text(Quote, X+15, Y+H-30, 14, Amber, true, W-30);
        }
    }
}
void DrawChart(const FDeckPainter& Paint, const ASailingPlayerController& Player, const ASailingYachtPawn& Yacht, FVector2D Size)
{
    const FSailingChart& Chart = Player.ChartView();
    const FBox2D Area = FSailingChart::Plot(Size);
    Chart.Draw(Paint.Hud, Paint.Canvas, Paint.Font, Size, Yacht);
    Paint.Rect(0, 0, Size.X, Area.Min.Y, Base);
    Paint.Rect(0, Area.Min.Y, Area.Min.X, Area.GetSize().Y, Base);
    Paint.Rect(0, Area.Max.Y, Size.X, Size.Y - Area.Max.Y, Base);
    Paint.Rect(Area.Max.X, Area.Min.Y, Size.X - Area.Max.X, Area.GetSize().Y, Base);
    Paint.Text(TEXT("Map"), 32, 22, 40, Ink, true, 142);
    Paint.Text(Yacht.HasCoralCoast() ? TEXT("Coral Pass") : TEXT("Sea trial"), 183, 47, 18, Muted);
    Paint.Button(TEXT("GearPage"), TEXT("Inventory  ·  Tab"), Size.X - 396, 25, 194);
    Paint.Button(TEXT("Close"), TEXT("Close  ·  Esc"), Size.X - 190, 25, 158);
    Paint.Line({32, 88}, {Size.X - 32, 88}, LineInk);

    const double X = Area.Max.X + 19., W = Size.X - X - 32., Y = Area.Min.Y;
    Paint.Rect(X, Y, W, Area.GetSize().Y, Surface);
    Paint.Text(TEXT("Navigation"), X + 16., Y + 15., 24, Ink, true);
    Paint.Text(Loc::Format(TEXT("{0} coins"), {Player.Coins()}), X + W - 120, Y + 20, 16, Amber, true);
    Paint.Button(TEXT("Follow"), TEXT("Center on player  ·  R"), X + 16, Y + 57, W - 32, 39, true, Chart.bFollowing);
    Paint.Button(TEXT("FitChart"), TEXT("Fit all islands  ·  F"), X + 16, Y + 105, W - 32, 39, Chart.IslandCount() > 0);
    Paint.Button(TEXT("ZoomOut"), TEXT("Zoom out"), X + 16, Y + 153, (W - 41) * .5, 39);
    Paint.Button(TEXT("ZoomIn"), TEXT("Zoom in"), X + 25 + (W - 41) * .5, Y + 153, (W - 41) * .5, 39);
    Paint.Line({X + 16., Y + 213.}, {X + W - 16., Y + 213.}, LineInk);
    Paint.Text(TEXT("Waypoint"), X + 16., Y + 229., 20, Ink, true);
    if (Chart.HasWaypoint())
    {
        Paint.Text(Chart.WaypointCaption(), X + 16, Y + 261, 18, Amber, true, W - 32);
        Paint.Text(Chart.WaypointReadout(Yacht), X + 16, Y + 292, 18, Ink);
        const bool bFree=Player.IsFreeArrival(Yacht);
        const FString Fare = bFree ? Loc::String(TEXT("Fast travel · Free")) : Player.Wallet().Find(EItem::Ticket) != INDEX_NONE ? Loc::String(TEXT("Fast travel · 1 ticket")) :
            Loc::Format(TEXT("Fast travel  ·  {0} coins"), {TravelFare});
        Paint.Button(TEXT("FastTravel"), Fare, X + 16, Y + 322, W - 32, 39,
            Chart.Arrival().IsSet() && (bFree || Player.Wallet().CanTravel()), true);
        Paint.Button(TEXT("ClearWaypoint"), TEXT("Clear waypoint  ·  Delete"), X + 16, Y + 369, W - 32, 33);
        Paint.Text(Chart.ArrivalReadout(), X + 16, Y + 410, 14, Muted, false, W - 32);
    }
    else
    {
        Paint.Text(TEXT("Click a point on the map."), X + 16, Y + 267, 16, Muted, false, W - 32);
        Paint.Text(TEXT("Its bearing will appear as you sail."), X + 16, Y + 294, 16, Muted, false, W - 32);
    }
    Paint.Line({X + 16., Y + 445.}, {X + W - 16., Y + 445.}, LineInk);
    const auto* City=Yacht.Meridian();
    if (City && City->ContractLocation())
    {
        Paint.Text(TEXT("Delivery"),X+16,Y+457,20,FLinearColor(1.f,.39f,.12f),true);
        Paint.Paragraph(TEXT("Sail from a harbour office to the orange diamond. Slow down within 30 m and press E. Fast travel resets the trip."),
            X+16,Y+493,W-32,16,Ink);
    }
    else
    {
        Paint.Text(TEXT("Legend"), X + 16, Y + 457, 20, Ink, true);
        struct FKeyedMark { const TCHAR* Label; FLinearColor Color; };
        const FKeyedMark Keys[] = {
            {TEXT("Yacht / player"), Ink}, {TEXT("Jet ski"), Accent}, {TEXT("Landmark / vessel"), FLinearColor(.97, .65, .31)},
            {TEXT("Shallows up to 2 m"), FLinearColor(.16, .47, .44)}, {TEXT("Sailed track"), FLinearColor(.27, .64, .69)}
        };
        for (int32 I = 0; I < UE_ARRAY_COUNT(Keys); ++I)
        {
            const double Row = Y + 490. + I * 26.;
            Paint.Rect(X + 17, Row + 6, 10, 10, Keys[I].Color);
            Paint.Text(Keys[I].Label, X + 39, Row, 16, Muted, false, W - 51);
        }
    }
    Paint.Text(TEXT("Drag   Pan     Scroll   Zoom     Click   Set waypoint     Enter   Set at map center"),
               32, Size.Y - 37, 14, Muted, false, Size.X - 64);
}
}

bool ASailingTrialHUD::DrawDeckPanel(const ASailingPlayerController& Player, const ASailingYachtPawn& Yacht, FVector2D Size)
{
    const ESailingPanel Panel = Player.GetPanel();
    if (Panel != ESailingPanel::Gear && Panel != ESailingPanel::Chart) return false;
    FVector2D Mouse(-1., -1.);
    Player.GetMousePosition(Mouse.X, Mouse.Y);
    const SailingDeck::FDeckPainter Paint{*this, *Canvas, *HelmFont, InventoryArt, CargoArt, Mouse / InputScale()};
    if (Panel == ESailingPanel::Gear) SailingDeck::DrawGear(Paint, Player, Yacht, Size);
    else SailingDeck::DrawChart(Paint, Player, Yacht, Size);
    return true;
}
