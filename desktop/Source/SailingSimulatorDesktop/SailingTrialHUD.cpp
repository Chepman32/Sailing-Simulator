#include "SailingTrial.h"

#include "Engine/Canvas.h"
#include "Engine/Texture2D.h"
#include "SailingCanvasText.h"
#include "Engine/Font.h"
#include "UObject/ConstructorHelpers.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/ScopeExit.h"
#include "SailingPlayerController.h"
#include "SailingWeather.h"
#include "SailingExplorer.h"
#include "SailingLocalization.h"
#include "SailingJetSki.h"
#include "SailingVoyageSound.h"
#include "SailingMegaIsland.h"

namespace
{
namespace Loc = Sailing::Localization;
enum class ETile { World, View, Chart, Help, Sound, Radio, Overboard, Horn, Bell, Flare, Engine, Wind, Sheet,
                   Card=16, Button, Key, Emergency, Running, Stopped, Handle, Track };

struct FHelmPainter
{
    ASailingTrialHUD& Hud;
    UCanvas& Canvas;
    UTexture2D* Atlas;

    void Slice(ETile Id, float X, float Y, float W, float H, float U, float V, float UW, float VH,
               FLinearColor Tint=FLinearColor::White) const
    {
        const int I = int(Id);
        Hud.DrawTexture(Atlas,X,Y,W,H,(I%8+U)/8,(I/8+V)/4,UW/8,VH/4,Tint);
    }
    void Icon(ETile Id, float X, float Y, float Size, FLinearColor Tint=FLinearColor::White) const
    {
        Slice(Id,X,Y,Size,Size,0,0,1,1,Tint);
    }
    void Box(ETile Id, float X, float Y, float W, float H, float Corner=12) const
    {
        const float R=FMath::Min3(Corner,W*.5f,H*.5f);
        const float Left[]={0,R,W-R,W}, Top[]={0,R,H-R,H};
        constexpr float UV[]={0,.25f,.75f,1};
        for (int Row=0; Row<3; ++Row)
            for (int Col=0; Col<3; ++Col)
                Slice(Id,X+Left[Col],Y+Top[Row],Left[Col+1]-Left[Col],Top[Row+1]-Top[Row],
                      UV[Col],UV[Row],UV[Col+1]-UV[Col],UV[Row+1]-UV[Row]);
    }
    void Label(const FString& Text, float X, float Y, float Size, FLinearColor Color=FLinearColor::White,
               bool Bold=false, double MaxWidth=0.) const
    {
        Sailing::DrawCanvasText(Canvas, Loc::String(Text), {X, Y},
            Loc::Font(Bold ? TEXT("Bold") : TEXT("Regular"), Size), Color, MaxWidth);
    }
};
}

ASailingTrialHUD::ASailingTrialHUD()
{
    static ConstructorHelpers::FObjectFinder<UTexture2D> Art(TEXT("/Game/Coastal/Interface/HelmAtlas"));
    static ConstructorHelpers::FObjectFinder<UTexture2D> Gear(TEXT("/Game/Coastal/Interface/InventoryGear"));
    static ConstructorHelpers::FObjectFinder<UFont> Typeface(TEXT("/Engine/EngineFonts/Roboto"));
    HelmAtlas = Art.Object;
    InventoryArt = Gear.Object;
    static ConstructorHelpers::FObjectFinder<UTexture2D> Cargo(TEXT("/Game/Coastal/Interface/InventoryCargo"));
    CargoArt = Cargo.Object;
    HelmFont = Typeface.Object;
}

void ASailingTrialHUD::BeginPlay()
{
    Super::BeginPlay();
    Weather = Cast<ASailingWeather>(UGameplayStatics::GetActorOfClass(this, ASailingWeather::StaticClass()));
    if (FParse::Param(FCommandLine::Get(), TEXT("SailingHideHUD"))) bShowHUD = false;
}

double ASailingTrialHUD::ThrottleAt(double ScreenY) const
{
    return FMath::Clamp(1.0 - 2.0 * (ScreenY / UIScale - ThrottleTop) / ThrottleHeight, -1.0, 1.0);
}

void ASailingTrialHUD::DrawHUD()
{
    Super::DrawHUD();
    const ASailingYachtPawn* Yacht = Cast<ASailingYachtPawn>(GetOwningPawn());
    const ASailingPlayerController* Player = Cast<ASailingPlayerController>(GetOwningPlayerController());
    if (!Yacht || !Player || !Canvas || !Canvas->Canvas || Yacht->IsCinematic()) return;

    UIScale = FMath::Min(Canvas->ClipX / 1305.f, Canvas->ClipY / 816.f);
    if (UIScale <= 0.f) return;
    const float ScreenWidth = Canvas->ClipX / UIScale;
    const float ScreenHeight = Canvas->ClipY / UIScale;
    Canvas->Canvas->PushRelativeTransform(FScaleMatrix(FVector(UIScale, UIScale, 1)));
    ON_SCOPE_EXIT
    {
        Canvas->Canvas->PopTransform();
    };
    const auto Hit = [&](FName Name, FVector2D Position, FVector2D Size) {
        AddHitBox(Position * UIScale, Size * UIScale, Name, true);
    };

    const FLinearColor Muted(.70f, .83f, .85f);
    const FLinearColor Accent(.26f, .89f, .77f);
    const FHelmPainter Paint{*this,*Canvas,HelmAtlas};
    const auto DrawButton = [&](FName Name, const FString& Label, float X, float Y, float Width) {
        Paint.Box(ETile::Button, X, Y, Width, 32);
        Paint.Label(Label, X+10, Y+6, 12, FLinearColor::White, false, Width - 20);
        Hit(Name, {X, Y}, {Width, 32});
    };

    const ESailingPanel Open = Player->GetPanel();
    const USailingExplorer& Explorer = Yacht->Explorer();
    const auto* City=Yacht->Meridian();
    if (Open==ESailingPanel::Meridian && City)
    {
        const auto Service=Player->MeridianService();
        const auto Actions=City->ServiceActions(Service,Player->Wallet());
        const float W=FMath::Min(ScreenWidth-24.,580.), H=166.+Actions.Num()*44.;
        const float X=(ScreenWidth-W)*.5f, Y=(ScreenHeight-H)*.5f;
        Paint.Box(ETile::Card,X,Y,W,H);
        Paint.Label(City->ServiceName(Service),X+20,Y+16,25,FLinearColor::White,true,W-186);
        Paint.Label(Loc::Format(TEXT("{0} coins"),{Player->Coins()}),X+W-143,Y+24,14,Accent,true,126);
        Paint.Label(City->PortStatus(),X+20,Y+58,14,Muted,false,W-40);
        for (int32 I=0; I<Actions.Num(); ++I)
            DrawButton(FName(TEXT("MeridianAction"),I+1),FString::Printf(TEXT("%d   %s"),I+1,*Loc::String(Actions[I])),X+20,Y+88+I*44.,W-40);
        Paint.Label(Player->NoticeText(),X+20,Y+91+Actions.Num()*44.,13,Accent,false,W-40);
        DrawButton(TEXT("Close"),TEXT("Close   ·   Esc"),X+20,Y+H-44,126);
        return;
    }
    if (Open == ESailingPanel::World || Open == ESailingPanel::Pause ||
        DrawDeckPanel(*Player, *Yacht, {ScreenWidth, ScreenHeight})) return;
    if (Open != ESailingPanel::None)
    {
        const bool bHelp = Open == ESailingPanel::Controls;
        const float Width = FMath::Min(bHelp ? 560.f : 350.f, ScreenWidth - 16.f);
        const float Height = bHelp ? 486.f : 108.f;
        const float X = (ScreenWidth - Width) * .5f;
        const float Y = FMath::Max(4.f, (ScreenHeight - Height) * .5f);
        Paint.Box(ETile::Card, X, Y, Width, Height);
        Paint.Label(bHelp ? TEXT("Sailing controls") : TEXT("Paused"), X+16, Y+10, 18, FLinearColor::White, true);
        if (bHelp)
        {
            static const TCHAR* Rows[][2] = {
                {TEXT("W / S   or   ↑ / ↓"), TEXT("Ahead / astern throttle")},
                {TEXT("A / D   or   ← / →"), TEXT("Turn the helm")},
                {TEXT("Space   ·   C"), TEXT("Engine   ·   Center rudder")},
                {TEXT("Drag throttle lever"), TEXT("Set engine power")},
                {TEXT("Z / X   ·   Y"), TEXT("Ease / trim   ·   Auto trim")},
                {TEXT("V   ·   P"), TEXT("Cycle view   ·   Cinematic view")},
                {TEXT("Drag   ·   Wheel"), TEXT("Look around   ·   Zoom")},
                {TEXT("R   or   Double-click"), TEXT("Recenter view")},
                {TEXT("T   ·   E"), TEXT("Overboard / return   ·   Board / take helm")},
                {TEXT("WASD   ·   Shift"), TEXT("Walk / swim   ·   Run / swim faster")},
                {TEXT("Jet ski   ·   E   ·   WASD"), TEXT("Board / dismount   ·   Gas / brake / steer")},
                {TEXT("Space   ·   C / Ctrl   ·   F"), TEXT("Jump / rise   ·   Crouch / dive   ·   Torch")},
                {TEXT("Q / N   ·   Tab"), TEXT("Map   ·   Inventory")},
                {TEXT("J / B   ·   F / G"), TEXT("Horn / bell   ·   Red / green signal flare")},
                {TEXT("M   ·   O or 0 / Shift+O"), TEXT("Sound   ·   Next / previous radio station")},
                {TEXT("1–4   ·   L"), TEXT("Weather presets   ·   Squall lightning")},
                {TEXT(",   ·   H   ·   Esc"), TEXT("World controls   ·   Help   ·   Close or pause")}};
            float RowY = Y + 54;
            for (const auto& Row : Rows)
            {
                Paint.Label(Row[0], X+16, RowY, 11, Accent, false, 152);
                Paint.Label(Row[1], X+178, RowY, 11, FLinearColor::White, false, Width - 194);
                RowY += 22;
            }
        }
        DrawButton(TEXT("Close"), bHelp ? TEXT("Close") : TEXT("Resume"), X + 16, Y + Height - 46, 100);
        if (!bHelp) DrawButton(TEXT("Help"), TEXT("Controls"), X + 126, Y + Height - 46, 100);
        if (!bHelp) DrawButton(TEXT("World"), TEXT("World"), X + 234, Y + Height - 46, 96);
        return;
    }

    const FString Notice = Player->NoticeText();
    if (const float Fade=Explorer.RecoveryFade(); Fade>0.f)
        DrawRect(FLinearColor(0.f,0.f,0.f,Fade),0.,0.,ScreenWidth,ScreenHeight);
    const float Health=Explorer.HealthFraction(), HealthX=ScreenWidth-174.f, HealthY=Explorer.Away() ? 16.f : 52.f;
    Paint.Box(ETile::Card,HealthX,HealthY,158,36,8);
    const FLinearColor HealthTint=FLinearColor(.90f,.31f,.24f);
    DrawRect(HealthTint,HealthX+12,HealthY+15,10,2);
    DrawRect(HealthTint,HealthX+16,HealthY+11,2,10);
    DrawRect(FLinearColor(.15f,.19f,.20f),HealthX+30,HealthY+13,78,6);
    DrawRect(HealthTint,HealthX+30,HealthY+13,78*Health,6);
    Paint.Label(FString::Printf(TEXT("%d%%"),FMath::RoundToInt(Health*100)),HealthX+116,HealthY+8,12,Muted,true,34);
    if (Explorer.Incapacitated()) return;
    if (!Notice.IsEmpty())
    {
        const FString Display = Loc::String(Notice);
        const auto Font = Loc::Font(TEXT("Regular"), 13);
        const auto Glyphs = Sailing::ShapeCanvasText(Display, Font);
        const double Width = Glyphs->GetMeasuredWidth();
        const double X = (ScreenWidth - Width) * .5;
        Paint.Box(ETile::Card, X - 12, 145, Width + 24, 29);
        FCanvasShapedTextItem Item({X, 151}, Glyphs, FLinearColor::White);
        Canvas->DrawItem(Item);
    }
    if (Player->ChartView().HasWaypoint())
    {
        const float X = (ScreenWidth - 270) * .5f;
        Paint.Box(ETile::Card, X, 69, 270, 34, 8);
        Paint.Label(Loc::String(TEXT("Waypoint")) + TEXT("   ") + Player->ChartView().WaypointReadout(*Yacht),
                    X + 15, 76, 13, FLinearColor(1.f, .72f, .39f), true);
    }
    if (const auto* Ski = Explorer.MountedJetSki())
    {
        Paint.Box(ETile::Card, 16, 16, 208, 88);
        Paint.Label(Ski->VesselName(), 29, 23, 14, Muted);
        const auto& Drive = Ski->Drive();
        Paint.Label(FString::Printf(TEXT("%.1f kn"), Drive.SpeedMps() * Sailing::KnotsPerMps),
            29, 47, 26, Accent, true);
        Paint.Box(ETile::Card, 16, ScreenHeight - 76, 438, 60);
        Paint.Label(TEXT("W   Gas     S   Brake / reverse     A / D   Steer"), 29, ScreenHeight - 67, 12, FLinearColor::White, false, 412);
        Paint.Label(TEXT("E   Dismount     T   Back to helm     Q   Map     R   Recenter"), 29, ScreenHeight - 43, 11, Muted, false, 412);
        if (!Ski->CanDismount())
        {
            Paint.Box(ETile::Card, ScreenWidth * .5f - 94, ScreenHeight - 64, 188, 32);
            Paint.Label(TEXT("Slow down to dismount"), ScreenWidth * .5f - 81, ScreenHeight - 57, 11, Muted, false, 162);
        }
        return;
    }
    if (Explorer.Away())
    {
        if (City && (Explorer.Mode()==ESkipperMode::Shore || Explorer.Mode()==ESkipperMode::RoadCar ||
                     Explorer.Mode()==ESkipperMode::SurveyCraft) &&
            Sailing::Meridian::LocalXY(Yacht->WorldFocus()).SizeSquared()<FMath::Square(880.))
            FSailingChart::DrawMeridianInset(*this,*Canvas,{ScreenWidth-170.,ScreenHeight-170.},*Yacht);
        const TCHAR* Mode = TEXT("On deck");
        switch (Explorer.Mode())
        {
        case ESkipperMode::Leap:
            Mode = TEXT("Over the side");
            break;
        case ESkipperMode::Swim:
            Mode = Explorer.DepthM() > .5f ? TEXT("Diving") : TEXT("Swimming");
            break;
        case ESkipperMode::Shore:
            Mode = TEXT("Ashore");
            break;
        case ESkipperMode::Gangway:
            Mode = TEXT("On the gangway");
            break;
        case ESkipperMode::PierLadder:
            Mode = TEXT("On the pier ladder");
            break;
        case ESkipperMode::PierMantle:
            Mode = TEXT("Climbing onto the pier");
            break;
        case ESkipperMode::RoadCar:
            Mode = TEXT("Driving");
            break;
        case ESkipperMode::SurveyCraft:
            Mode = City && City->SubmergedCraft() ? TEXT("Research submersible") : TEXT("Survey drone");
            break;
        default:
            break;
        }
        Paint.Box(ETile::Card, 16, 16, 228, 78);
        Paint.Label(Mode, 28, 22, 18, FLinearColor::White, true);
        if (City && Explorer.Mode()==ESkipperMode::RoadCar)
            Paint.Label(Loc::Format(TEXT("{0} km/h"),{FMath::RoundToInt(City->RoadSpeedKph())}),28,53,24,Accent,true);
        else if (Explorer.Mode()==ESkipperMode::SurveyCraft)
            Paint.Label(Loc::Format(TEXT("{0} m"),{FMath::RoundToInt(Explorer.GetComponentLocation().Z*.01)}),28,53,22,Accent,true);
        else Paint.Label(Loc::Format(TEXT("{0} {1} m   ·   {2} {3}%"),
            {Loc::String(TEXT("Depth")), FString::Printf(TEXT("%.1f"), Explorer.DepthM()),
                Loc::String(TEXT("Air")), FMath::RoundToInt(Explorer.AirFraction() * 100)}),28,60,13,Muted,false,204);
        Paint.Box(ETile::Card, 16, ScreenHeight - 55, 388, 39);
        const TCHAR* Actions = Explorer.Mode()==ESkipperMode::SurveyCraft ? TEXT("WASD   Pilot     Space / C   Elevation     Q   Chart") : Explorer.Mode()==ESkipperMode::RoadCar ? TEXT("WASD   Drive     E   Leave car     T   Back to helm") : Explorer.Mode() == ESkipperMode::Swim
            ? TEXT("C / Ctrl   Dive     Space   Rise     T   Back to helm     H   Controls")
            : TEXT("T   Back to helm     Q   Map     ,   World     H   Controls");
        Paint.Label(Actions, 29, ScreenHeight-46, 11, Muted, false, 362);
        const FString Prompt = Explorer.Prompt(*Yacht);
        if (Explorer.Mode() == ESkipperMode::Shore || Explorer.Mode() == ESkipperMode::Swim)
        {
            const float CentreX = ScreenWidth * .5f, CentreY = ScreenHeight * .5f;
            DrawRect(FLinearColor::Black.CopyWithNewOpacity(.50f), CentreX - 2, CentreY - 2, 4, 4);
            DrawRect(Prompt.IsEmpty() ? Muted.CopyWithNewOpacity(.70f) : Accent, CentreX - 1, CentreY - 1, 2, 2);
        }
        if (!Prompt.IsEmpty())
        {
            Paint.Box(ETile::Card, ScreenWidth * .5f - 243, ScreenHeight * .68f, 486, 42);
            Paint.Label(Prompt, ScreenWidth*.5f-226, ScreenHeight*.68f+8, 15, Accent, true, 452);
        }
        return;
    }
    if (City)
        if (const FString Prompt=City->HelmPrompt(*Yacht); !Prompt.IsEmpty())
        {
            Paint.Box(ETile::Card,ScreenWidth*.5f-244,ScreenHeight*.69f,488,39);
            Paint.Label(Prompt,ScreenWidth*.5f-229,ScreenHeight*.69f+8,14,Accent,true,452);
        }
    const Sailing::FHelm& Helm = Yacht->ReadHelm();
    const Sailing::FSail Sail = Yacht->ReadSail();
    const double Heading = FMath::Fmod(Yacht->GetActorRotation().Yaw + 360.0, 360.0);
    const double Speed = Yacht->GetVelocity().Size2D() * .01 * Sailing::KnotsPerMps;
    const FLinearColor Silver(.74f,.81f,.85f), Amber(1.f,.58f,.18f);
    Paint.Box(ETile::Card,18,15,330,119,19);
    Paint.Label(Weather ? Weather->ConditionName() : TEXT("Sea trial"),35,24,15,Silver);
    Paint.Label(FString::Printf(TEXT("%.1f kn"),Speed),35,48,28,Amber,true);
    Paint.Label(FString::Printf(TEXT("%03d°"),FMath::RoundToInt(Heading)%360),205,48,28,FLinearColor::White,true);
    DrawRect(Silver.CopyWithNewOpacity(.45f),174,58,1,30);
    Paint.Icon(ETile::Wind,35,101,20,Silver);
    Paint.Label(FString::Printf(TEXT("%s %.1f kn %+.0f°"), *Loc::String(TEXT("AW")), Sail.ApparentSpeedMps*Sailing::KnotsPerMps,
        FMath::RadiansToDegrees(Sail.ApparentAngleRad)),60,98,13,Silver,false,146);
    DrawRect(Silver.CopyWithNewOpacity(.45f),211,102,1,20);
    Paint.Icon(ETile::Sheet,226,101,17,Silver);
    Paint.Label(FString::Printf(TEXT("%s %.0f°"),*Loc::String(Helm.bAutoTrim ? TEXT("Auto") : TEXT("Sheet")),
        FMath::RadiansToDegrees(Sail.SheetAngleRad)),249,98,13,Silver,false,95);

    float MouseX=-1, MouseY=-1;
    Player->GetMousePosition(MouseX,MouseY);
    FVector2D Mouse(MouseX,MouseY);
    Mouse /= UIScale;
    const auto Action = [&](const TCHAR* Name, ETile Glyph, const FString& Text, const TCHAR* Key,
                            float X,float Y,float W,float H,ETile Style=ETile::Button,
                            FLinearColor Ink=FLinearColor::White, bool bCompact=false)
    {
        const bool Hover = FBox2D(FVector2D(X,Y),FVector2D(X+W,Y+H)).IsInside(Mouse);
        const float Corner = bCompact ? 10 : 14;
        Paint.Box(Style,X,Y,W,H,Corner);
        if (Hover) Paint.Box(ETile::Key,X+2,Y+2,W-4,H-4,Corner-2);
        const bool Motor=Glyph==ETile::Engine;
        const float IconSize=bCompact ? 19 : Motor ? 31 : 24;
        Paint.Icon(Glyph,X+(bCompact ? 9 : 14),Y+(H-IconSize)*.5f,IconSize,Ink);
        const float LabelOffset = IconSize + (bCompact ? 15 : 24);
        const float KeyRoom = Key && *Key ? (bCompact ? 34 : 41) : 9;
        Paint.Label(Text, X + LabelOffset, Y + (H - (bCompact ? 21 : 24)) * .5f - 1,
            bCompact ? 12 : Motor ? 16 : 14, FLinearColor::White, false, W - LabelOffset - KeyRoom);
        if (Key && *Key)
        {
            const float KeySize=bCompact ? 21 : 25;
            const float KeyX=X+W-KeySize-(bCompact ? 8 : 11);
            Paint.Box(ETile::Key,KeyX,Y+(H-KeySize-1)*.5f,KeySize,KeySize+1,bCompact ? 5 : 7);
            Paint.Label(Key,KeyX+(bCompact ? 4 : 6),Y+(H-(bCompact ? 19 : 23))*.5f,bCompact ? 11 : 13);
        }
        Hit(Name,{X,Y},{W,H});
    };
    const float Right = ScreenWidth-8;
    float ActionRight = Right;
    const auto TopAction = [&](const TCHAR* Name, ETile Glyph, const TCHAR* Label, const TCHAR* Key,
                               float Width, ETile Style=ETile::Button) {
        Action(Name,Glyph,Label,Key,ActionRight-Width,15,Width,38,Style,FLinearColor::White,true);
        ActionRight -= Width+7;
    };
    TopAction(TEXT("Overboard"),ETile::Overboard,TEXT("Overboard"),TEXT("T"),153,ETile::Emergency);
    TopAction(TEXT("Radio"),ETile::Radio,TEXT("Radio"),TEXT("0"),113);
    TopAction(TEXT("Sound"),ETile::Sound,Player->Sound().Enabled() ? TEXT("Sound on") : TEXT("Sound off"),TEXT("M"),136);
    TopAction(TEXT("Help"),ETile::Help,TEXT("Controls"),TEXT("H"),135);
    TopAction(TEXT("Chart"),ETile::Chart,TEXT("Map"),TEXT("Q"),112);
    TopAction(TEXT("View"),ETile::View,Yacht->ViewName(),TEXT("V"),116);
    TopAction(TEXT("World"),ETile::World,TEXT("World"),nullptr,92);
    if (Player->Sound().Station() >= 0) Paint.Label(Player->Sound().StationLabel(),22,139,13);

    const float Bottom=ScreenHeight-26, SignalRight=Right-224;
    const float SignalY=Bottom-52;
    Action(TEXT("Horn"),ETile::Horn,TEXT("Horn"),TEXT("J"),SignalRight-746,SignalY,154,52);
    Action(TEXT("Bell"),ETile::Bell,TEXT("Bell"),TEXT("B"),SignalRight-583,SignalY,145,52);
    DrawRect(Silver.CopyWithNewOpacity(.65f),SignalRight-424,SignalY+10,1,32);
    Action(TEXT("Red"),ETile::Flare,TEXT("Red flare"),TEXT("F"),SignalRight-409,SignalY,184,52,
           ETile::Button,FLinearColor(1.f,.16f,.13f));
    Action(TEXT("Green"),ETile::Flare,TEXT("Green flare"),TEXT("G"),SignalRight-216,SignalY,197,52,
           ETile::Button,FLinearColor(.19f,1.f,.34f));

    constexpr float EngineWidth=132, EngineHeight=48;
    const float EngineX=Right-15-EngineWidth, EngineY=Bottom-EngineHeight-2;
    if (Helm.bEngineOn)
    {
        constexpr float LeverWidth=104;
        const float Axis=EngineX+EngineWidth*.5f;
        const float LeverX=Axis-LeverWidth*.5f;
        const float LeverY=FMath::Max(164.f,ScreenHeight*.333f);
        const float LeverBottom=EngineY-10;
        Paint.Box(ETile::Card,LeverX,LeverY,LeverWidth,LeverBottom-LeverY,15);
        Paint.Label(TEXT("Throttle"),LeverX+14,LeverY+12,14,FLinearColor::White,false,76);
        ThrottleTop=LeverY+53;
        ThrottleHeight=LeverBottom-23-ThrottleTop;
        Paint.Box(ETile::Track,Axis-13,ThrottleTop,26,ThrottleHeight,8);
        DrawRect(FLinearColor(.86f,.93f,.95f,.94f),Axis-2,ThrottleTop+2,4,ThrottleHeight-4);
        const float Lever=ThrottleTop+(1.f-Helm.Throttle)*.5f*ThrottleHeight;
        Paint.Box(ETile::Handle,Axis-24,Lever-10,48,21,9);
        Hit(TEXT("Throttle"),{Axis-38,ThrottleTop-10},{76,ThrottleHeight+20});
    }
    Action(TEXT("Engine"),ETile::Engine,Helm.bEngineOn ? TEXT("Engine on") : TEXT("Engine off"),nullptr,
           EngineX,EngineY,EngineWidth,EngineHeight,Helm.bEngineOn ? ETile::Running : ETile::Stopped,
           FLinearColor::White,true);
}
