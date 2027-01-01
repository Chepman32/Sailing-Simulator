#include "SailingTrial.h"
#include "Materials/MaterialInterface.h"
#include "SailingPhonePhotos.h"

#include "Engine/Canvas.h"
#include "Engine/StaticMesh.h"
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
#include "SailingPortState.h"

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

void DrawMissionBearing(const FHelmPainter& Paint,const ASailingPlayerController& Player,
                        const ASailingYachtPawn& Yacht,float ScreenWidth)
{
    const auto& Chart=Player.ChartView();
    if (Chart.MissionKind()==ESailingMission::None || !Chart.HasWaypoint() || !Player.PlayerCameraManager) return;
    const auto& Explorer=Yacht.Explorer();
    const FVector Offset=Chart.WaypointOffsetM(Yacht);
    // Keep the compass horizontal even when the swimmer looks straight down.
    // Use the actual camera yaw so looking astern reverses the arrow.
    const double Yaw=FMath::DegreesToRadians(Player.PlayerCameraManager->GetCameraRotation().Yaw);
    const double Relative=FMath::Atan2(Offset.Y,Offset.X)-Yaw;
    const FVector2D Ahead(FMath::Sin(Relative),-FMath::Cos(Relative));
    const FVector2D Side(-Ahead.Y,Ahead.X);
    const FLinearColor Tint(.37f,.94f,.79f);
    const float X=ScreenWidth*.5f-153.f, Y=Explorer.Away() ? 16.f : 88.f;
    const FVector2D Centre(X+25,Y+25);
    Paint.Box(ETile::Card,X,Y,306,50,12);
    if (Offset.Size2D()>.6)
    {
        const auto Tip=Centre+12.*Ahead;
        const auto Tail=Centre-10.*Ahead;
        for (double Sign : {-1.,1.}) Paint.Canvas.K2_DrawLine(Tip,Centre+Sign*8.*Side,2.4f,Tint);
        Paint.Canvas.K2_DrawLine(Tip,Tail,2.4f,Tint);
    }
    else Paint.Canvas.K2_DrawPolygon(nullptr,Centre,FVector2D(5.),16,Tint);
    Paint.Label(Chart.WaypointCaption(),X+48,Y+3,13,FLinearColor::White,true,246);
    FString Distance=Chart.WaypointDistance(Yacht);
    if (Explorer.Mode()!=ESkipperMode::SurveyCraft && FMath::Abs(Offset.Z)>.5)
    {
        Distance+=Offset.Z<0. ? TEXT("    ↓ ") : TEXT("    ↑ ");
        Distance+=Loc::Format(TEXT("{0} m"),{FMath::RoundToInt(FMath::Abs(Offset.Z))});
    }
    Paint.Label(Distance,X+48,Y+24,13,Tint,true,246);
}

void DrawDamageVignette(UCanvas& Canvas, FVector2D Size, float Opacity)
{
    if (Opacity<=0.f) return;
    constexpr int32 Segments=24;
    const FVector2D Center=Size*.5;
    const auto Point=[Center](int32 Segment,double Radius)
    {
        const double Angle=UE_DOUBLE_TWO_PI*Segment/Segments;
        const FVector2D Direction(FMath::Cos(Angle),FMath::Sin(Angle));
        return Center*(FVector2D(1.,1.)+Direction*FMath::Lerp(.64,1./Direction.GetAbsMax(),Radius));
    };
    const FLinearColor Edge(.72f,.011f,.024f,Opacity), Clear=Edge.CopyWithNewOpacity(0.f);
    const FLinearColor Mid=Edge.CopyWithNewOpacity(Opacity*.32f);
    const auto Triangle=[](FVector2D A,FVector2D B,FVector2D C,FLinearColor Start,FLinearColor End,bool bTwoOuter)
    {
        FCanvasUVTri Tri{};
        Tri.V0_Pos=A; Tri.V1_Pos=B; Tri.V2_Pos=C;
        Tri.V0_Color=Start; Tri.V1_Color=bTwoOuter ? End : Start; Tri.V2_Color=End;
        return Tri;
    };
    TArray<FCanvasUVTri> Gradient;
    Gradient.Reserve(Segments*4);
    for (int32 I=0; I<Segments; ++I)
    {
        const FVector2D A=Point(I,0.), B=Point(I+1,0.);
        const FVector2D C=Point(I,.62), D=Point(I+1,.62);
        const FVector2D E=Point(I,1.), F=Point(I+1,1.);
        Gradient.Add(Triangle(A,B,D,Clear,Mid,false));
        Gradient.Add(Triangle(A,D,C,Clear,Mid,true));
        Gradient.Add(Triangle(C,D,F,Mid,Edge,false));
        Gradient.Add(Triangle(C,F,E,Mid,Edge,true));
    }
    Canvas.K2_DrawTriangle(nullptr,MoveTemp(Gradient));
}
}

ASailingTrialHUD::ASailingTrialHUD()
{
    static ConstructorHelpers::FObjectFinder<UTexture2D> Art(TEXT("/Game/Coastal/Interface/HelmAtlas"));
    static ConstructorHelpers::FObjectFinder<UTexture2D> Gear(TEXT("/Game/Coastal/Interface/InventoryGear"));
    static ConstructorHelpers::FObjectFinder<UFont> Typeface(TEXT("/Engine/EngineFonts/Roboto"));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Handset(TEXT("/Game/Coastal/Meshes/SM_Durianphone"));
    static ConstructorHelpers::FObjectFinder<UTexture2D> Icons(TEXT("/Game/Coastal/Interface/PhoneAtlas"));
    static ConstructorHelpers::FObjectFinder<UTexture2D> Horizon(TEXT("/Game/Coastal/Interface/PhoneHorizon"));
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> Finish(TEXT("/Game/Coastal/Materials/M_PhoneFinish"));
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> Layer(TEXT("/Game/Coastal/Materials/M_PhoneLayer"));
    PhoneFinish=Finish.Object;
    PhoneLayer=Layer.Object;
    PhoneModel=Handset.Object;
    PhoneAtlas=Icons.Object;
    PhoneWallpaper=Horizon.Object;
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

void ASailingTrialHUD::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (const auto* Yacht=Cast<ASailingYachtPawn>(GetOwningPawn()))
    {
        const float Health=Yacht->Explorer().HealthFraction();
        DisplayedHealth=Health<=DisplayedHealth ? Health : FMath::FInterpTo(DisplayedHealth,Health,DeltaSeconds,4.f);
    }
}

void ASailingTrialHUD::DrawHUD()
{
    Super::DrawHUD();
    const ASailingYachtPawn* Yacht = Cast<ASailingYachtPawn>(GetOwningPawn());
    const ASailingPlayerController* Player = Cast<ASailingPlayerController>(GetOwningPlayerController());
    if (!Yacht || !Player || Player->VoyageMenu() || !Canvas || !Canvas->Canvas || Yacht->IsCinematic()) return;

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
    if (Player->Photos() && Player->Photos()->Capturing()) return;
    DrawDamageVignette(*Canvas,{ScreenWidth,ScreenHeight},Explorer.DamageVignette());
    const auto* City=Yacht->Meridian();
    if (City && (Open==ESailingPanel::Phone || (Open==ESailingPanel::None && Yacht->PhoneLift()>0.f)))
    {
        DrawPhone(*Player,*Yacht,{ScreenWidth,ScreenHeight});
        return;
    }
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
        const float Width = FMath::Min(bHelp ? 1150.f : 350.f, ScreenWidth - 16.f);
        const float Height = bHelp ? 688.f : 108.f;
        const float X = (ScreenWidth - Width) * .5f;
        const float Y = FMath::Max(4.f, (ScreenHeight - Height) * .5f);
        Paint.Box(ETile::Card, X, Y, Width, Height);
        Paint.Label(bHelp ? TEXT("Keyboard and mouse") : TEXT("Paused"), X+20, Y+14, bHelp ? 26 : 18, FLinearColor::White, true);
        if (bHelp)
        {
            struct FBinding { const TCHAR* Key; const TCHAR* Action; };
            const auto Group=[&](int32 Column,float Top,const TCHAR* Heading,TConstArrayView<FBinding> Bindings)
            {
                const float W=(Width-60)*.5f, Left=X+20+Column*(W+20);
                float LineY=Y+Top;
                Paint.Label(Heading,Left,LineY,20,Accent,true,W);
                LineY+=40;
                for (const auto& Binding : Bindings)
                {
                    Paint.Box(ETile::Key,Left,LineY,148,32,6);
                    Paint.Label(Binding.Key,Left+9,LineY+4,15,FLinearColor::White,true,130);
                    Paint.Label(Binding.Action,Left+162,LineY+4,16,FLinearColor::White,false,W-162);
                    LineY+=39;
                }
            };
            static const FBinding Helm[]={
                {TEXT("W / S   ↑ / ↓"), TEXT("Ahead / astern throttle")},
                {TEXT("A / D   ← / →"), TEXT("Turn the helm")},
                {TEXT("Space   ·   C"), TEXT("Engine   ·   Center rudder")},
                {TEXT("Drag throttle lever"), TEXT("Set engine power")},
                {TEXT("Z / X   ·   Shift+Y"), TEXT("Ease / trim   ·   Auto trim")},
                {TEXT("V   ·   P"), TEXT("Cycle view   ·   Cinematic view")},
                {TEXT("Mouse   ·   Wheel"), TEXT("Look around   ·   Zoom")},
                {TEXT("R / 2× LMB"), TEXT("Recenter view")},
                {TEXT("MMB"), TEXT("Hold to look astern")},
                {TEXT("T   ·   E"), TEXT("Overboard / return   ·   Board / take helm")},
                {TEXT("J / B   ·   F / G"), TEXT("Horn / bell   ·   Red / green signal flare")},
                {TEXT("U   ·   1 / 2 / 3"), TEXT("Hold U to choose a tool")},
                {TEXT("1–4   ·   L"), TEXT("Weather presets   ·   Squall lightning")}
            };
            static const FBinding Afoot[]={
                {TEXT("WASD   ·   Shift"), TEXT("Walk / swim   ·   Run / swim faster")},
                {TEXT("Mouse"), TEXT("Look around freely")},
                {TEXT("E   ·   LMB"), TEXT("Interact / collect · Click to collect")},
                {TEXT("Space"), TEXT("Jump / climb a ledge / surface")},
                {TEXT("C / Ctrl   ·   F"), TEXT("Crouch / dive · Torch")},
                {TEXT("T"), TEXT("Back to helm")},
                {TEXT("E   ·   WASD"), TEXT("Jet ski · Board / dismount and steer")}
            };
            static const FBinding General[]={
                {TEXT("Q / N   ·   Tab"), TEXT("Map   ·   Inventory")},
                {TEXT("I   ·   C"), TEXT("Phone · Craft in catalogue")},
                {TEXT("M"), TEXT("Sound")},
                {TEXT("O / 0  ·  Shift+O"), TEXT("Next / previous radio station")},
                {TEXT("Y / ,   ·   H   ·   Esc"), TEXT("World controls   ·   Help   ·   Close or pause")}
            };
            Group(0,68,TEXT("At the helm"),Helm);
            Group(1,68,TEXT("On foot and in water"),Afoot);
            Group(1,396,TEXT("Menus and sound"),General);
        }
        DrawButton(TEXT("Close"), bHelp ? TEXT("Close") : TEXT("Resume"), X + 16, Y + Height - 46, 100);
        if (!bHelp) DrawButton(TEXT("Help"), TEXT("Controls"), X + 126, Y + Height - 46, 100);
        if (!bHelp) DrawButton(TEXT("World"), TEXT("World"), X + 234, Y + Height - 46, 96);
        return;
    }

    const FString Notice = Player->NoticeText();
    if (const float Fade=Explorer.RecoveryFade(); Fade>0.f)
        DrawRect(FLinearColor(0.f,0.f,0.f,Fade),0.,0.,ScreenWidth,ScreenHeight);
    if (Player->CanEquip(*Yacht) && DrawTools(*Player,{ScreenWidth,ScreenHeight})) return;
    constexpr float BarWidth=78.f*1.75f, VitalsWidth=BarWidth+80.f, BarHeight=6.f*1.3f;
    const float HealthX=ScreenWidth-VitalsWidth-16.f, HealthY=Explorer.Away() ? 16.f : 52.f;
    const bool bShowAir=Explorer.ShowAirGauge();
    Paint.Box(ETile::Card,HealthX,HealthY,VitalsWidth,bShowAir ? 53.f : 32.f,8);
    const FLinearColor HealthTint=FLinearColor(.90f,.31f,.24f);
    DrawRect(HealthTint,HealthX+12,HealthY+15,10,2);
    DrawRect(HealthTint,HealthX+16,HealthY+11,2,10);
    const auto Vital=[&](float Y,float Amount,FLinearColor Tint)
    {
        DrawRect(FLinearColor(.15f,.19f,.20f),HealthX+34,Y+4.1f,BarWidth,BarHeight);
        DrawRect(Tint,HealthX+34,Y+4.1f,BarWidth*Amount,BarHeight);
        Paint.Label(FString::Printf(TEXT("%d%%"),FMath::RoundToInt(Amount*100)),
            HealthX+42+BarWidth,Y,12,Muted,true,34);
    };
    Vital(HealthY+8,FMath::Min(DisplayedHealth,Explorer.HealthFraction()),HealthTint);
    if (bShowAir)
    {
        const FLinearColor AirTint(.35f,.78f,.96f);
        const float X=HealthX+17, Y=HealthY+36;
        DrawLine(X,Y-7,X,Y-1,AirTint,1.5f);
        for (float Side : {-1.f,1.f})
        {
            DrawLine(X,Y-1,X+Side*3,Y+1,AirTint,1.5f);
            const FVector2D Lung[]={{2,4},{2,-2},{3,-4},{5,-3},{7,1},{7,5},{6,6},{2,4}};
            for (int32 I=1; I<UE_ARRAY_COUNT(Lung); ++I)
                DrawLine(X+Side*Lung[I-1].X,Y+Lung[I-1].Y,X+Side*Lung[I].X,Y+Lung[I].Y,AirTint,1.4f);
        }
        Vital(HealthY+28,Explorer.AirFraction(),AirTint);
    }
    if (Explorer.Incapacitated()) return;
    DrawMissionBearing(Paint,*Player,*Yacht,ScreenWidth);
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
    const bool bToolHint=Player->CanEquip(*Yacht) && Player->Tools().Equipped==ESailingTool::None;
    if (bToolHint)
    {
        const float HintY=Explorer.Away() ? ScreenHeight-91.f : 161.f;
        const float HintX=Explorer.Away() && City ? 180.f : 18.f;
        Paint.Box(ETile::Card,HintX,HintY,224,29,8);
        Paint.Label(TEXT("Hold U to choose a tool"),HintX+10,HintY+5,12,Muted,false,204);
    }
    if (City && !Explorer.Climbing() && !Explorer.Away())
    {
        const bool Intro=City->PhoneAccount().LocalAwards==0;
        Paint.Label(Intro ? FString(TEXT("I → 7  "))+Loc::String(TEXT("Tasks")) : FString(TEXT("I  "))+Loc::String(TEXT("Phone")),
                    16,ScreenHeight-92,12,Muted,false,144);
    }
    if (const auto* Ski = Explorer.MountedJetSki())
    {
        Paint.Box(ETile::Card, 16, 16, 208, 88);
        Paint.Label(Ski->VesselName(), 29, 23, 14, Muted);
        const auto& Drive = Ski->Drive();
        if (Ski->IsMotoryacht() || Ski->IsHarbourLaunch())
            FSailingChart::DrawMeridianInset(*Canvas,{16.,ScreenHeight-233.},146.,FVector2D(Ski->GetActorLocation())*.01,
                Drive.Bow());
        Paint.Label(FString::Printf(TEXT("%.1f kn"), Drive.SpeedMps() * Sailing::KnotsPerMps),
            29, 47, 26, Accent, true);
        Paint.Box(ETile::Card, 16, ScreenHeight - 76, 438, 60);
        Paint.Label(TEXT("W   Gas     S   Brake / reverse     A / D   Steer"), 29, ScreenHeight - 67, 12, FLinearColor::White, false, 412);
        Paint.Label(TEXT("E   Dismount     T   Back to helm     Q   Map     R   Recenter"), 29, ScreenHeight - 43, 11, Muted, false, 412);
        if (!Ski->CanDismount() && Explorer.RiddenPier()==INDEX_NONE)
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
            Sailing::Meridian::SampleCoast(FVector2D(Yacht->WorldFocus())*.01).Coverage>.5)
            FSailingChart::DrawMeridianInset(*Canvas,{16.,ScreenHeight-221.},154.,FVector2D(Yacht->WorldFocus())*.01,
                FVector2D(Explorer.GetForwardVector()));
        if (City && Explorer.Mode()==ESkipperMode::RoadCar)
        {
            Paint.Box(ETile::Card,16,16,134,42);
            Paint.Label(Loc::Format(TEXT("{0} km/h"),{FMath::RoundToInt(City->RoadSpeedKph())}),28,22,22,Accent,true);
        }
        else if (Explorer.Mode()==ESkipperMode::SurveyCraft)
        {
            Paint.Box(ETile::Card,16,16,134,42);
            Paint.Label(Loc::Format(TEXT("{0} m"),{FMath::RoundToInt(Explorer.GetComponentLocation().Z*.01)}),28,22,22,Accent,true);
        }
        Paint.Box(ETile::Card, 16, ScreenHeight - 55, 399, 39);
        const TCHAR* Actions = Explorer.Mode()==ESkipperMode::SurveyCraft ? TEXT("WASD   Pilot     Space / C   Elevation     Q   Chart") : Explorer.Mode()==ESkipperMode::RoadCar ? TEXT("WASD   Drive     E   Leave car     T   Back to helm") : Explorer.Mode() == ESkipperMode::Swim
            ? TEXT("C / Ctrl   Dive     Space   Rise     T   Back to helm     H   Controls")
            : TEXT("T   Back to helm     Q   Map     ,   World     H   Controls");
        const bool bPhoneHint=City && !Explorer.Climbing();
        Paint.Label(Actions, 29, ScreenHeight-46, 11, Muted, false, bPhoneHint ? 280 : 370);
        if (bPhoneHint)
            Paint.Label(FString(TEXT("I  "))+Loc::String(TEXT("Phone")),321,ScreenHeight-46,11,Muted,false,85);
        const FString Prompt = Player->Tools().Equipped==ESailingTool::None ? Explorer.Prompt(*Yacht) : FString();
        if (Explorer.Mode() == ESkipperMode::Shore || Explorer.Mode() == ESkipperMode::Swim)
        {
            const float CentreX = ScreenWidth * .5f, CentreY = ScreenHeight * .5f;
            DrawRect(FLinearColor::Black.CopyWithNewOpacity(.50f), CentreX - 2, CentreY - 2, 4, 4);
            DrawRect(Prompt.IsEmpty() ? Muted.CopyWithNewOpacity(.70f) : Accent, CentreX - 1, CentreY - 1, 2, 2);
        }
        if (!Prompt.IsEmpty())
        {
            Paint.Box(ETile::Card, ScreenWidth * .5f - 243, ScreenHeight * .68f, 486, 42);
            const bool bVessel=Explorer.AimedVessel(*Yacht)!=nullptr;
            if (bVessel)
            {
                const FVector2D Hub(ScreenWidth*.5f-218,ScreenHeight*.68f+20.5f);
                constexpr int32 Segments=16;
                for (int32 I=0;I<Segments;++I)
                {
                    const double A=UE_TWO_PI*I/Segments, B=UE_TWO_PI*(I+1)/Segments;
                    DrawLine(Hub.X+9.*FMath::Cos(A),Hub.Y+9.*FMath::Sin(A),
                        Hub.X+9.*FMath::Cos(B),Hub.Y+9.*FMath::Sin(B),Accent,1.6f);
                    if (I%4==0) DrawLine(Hub.X,Hub.Y,Hub.X+11.*FMath::Cos(A),Hub.Y+11.*FMath::Sin(A),Accent,1.6f);
                }
            }
            Paint.Label(Prompt,ScreenWidth*.5f-(bVessel ? 196 : 226),ScreenHeight*.68f+8,15,Accent,true,422);
        }
        return;
    }
    if (Player->Tools().Equipped!=ESailingTool::None) return;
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
    if (Player->ShouldShowMouseCursor()) Player->GetMousePosition(MouseX,MouseY);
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
        if (Key && *Key)
        {
            const float KeySize=bCompact ? 21 : 25;
            const float KeyWidth=FCString::Strlen(Key)>1 ? 47 : KeySize;
            const float KeyX=X+W-KeyWidth-(bCompact ? 8 : 11);
            Paint.Box(ETile::Key,KeyX,Y+(H-KeySize-1)*.5f,KeyWidth,KeySize+1,bCompact ? 5 : 7);
            Paint.Label(Key,KeyX+(bCompact ? 4 : 6),Y+(H-(bCompact ? 19 : 23))*.5f,bCompact ? 11 : 13);
        }
        if (Hover)
        {
            const float TooltipY=Y>ScreenHeight*.5f ? Y-33.f : Y+H+4.f;
            const float TooltipX=FMath::Clamp(X+W*.5f-75.f,0.f,ScreenWidth-154.f);
            Paint.Box(ETile::Card,TooltipX,TooltipY,150,28);
            Paint.Label(Text,TooltipX+8,TooltipY+5,12,FLinearColor::White,false,134);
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
    TopAction(TEXT("Overboard"),ETile::Overboard,TEXT("Overboard"),Helm.Mooring.Active() ? TEXT("") : TEXT("T"),65,ETile::Emergency);
    TopAction(TEXT("Radio"),ETile::Radio,TEXT("Radio"),TEXT("0"),65);
    TopAction(TEXT("Sound"),ETile::Sound,Player->Sound().Enabled() ? TEXT("Sound on") : TEXT("Sound off"),TEXT("M"),65);
    TopAction(TEXT("Help"),ETile::Help,TEXT("Controls"),TEXT("H"),65);
    TopAction(TEXT("Chart"),ETile::Chart,TEXT("Map"),TEXT("Q"),65);
    TopAction(TEXT("View"),ETile::View,Yacht->ViewName(),TEXT("V"),65);
    TopAction(TEXT("World"),ETile::World,TEXT("World"),TEXT("Y"),65);
    if (Player->Sound().Station() >= 0) Paint.Label(Player->Sound().StationLabel(),22,139,13);

    const float Bottom=ScreenHeight-26, SignalRight=Right-224;
    const float SignalY=Bottom-52;
    Action(TEXT("Horn"),ETile::Horn,TEXT("Horn"),TEXT("J"),SignalRight-326,SignalY,74,52);
    Action(TEXT("Bell"),ETile::Bell,TEXT("Bell"),TEXT("B"),SignalRight-244,SignalY,74,52);
    Action(TEXT("Red"),ETile::Flare,TEXT("Red flare"),TEXT("F"),SignalRight-162,SignalY,74,52,
           ETile::Button,FLinearColor(1.f,.16f,.13f));
    Action(TEXT("Green"),ETile::Flare,TEXT("Green flare"),TEXT("G"),SignalRight-80,SignalY,74,52,
           ETile::Button,FLinearColor(.19f,1.f,.34f));

    constexpr float EngineWidth=132, EngineHeight=48;
    const float EngineX=Right-15-EngineWidth, EngineY=Bottom-EngineHeight-2;
    if (Helm.bEngineOn || (Helm.Mooring.Active() && !Helm.Mooring.bReleasing))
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
    Action(TEXT("Engine"),ETile::Engine,Helm.bEngineOn ? TEXT("Engine on") : TEXT("Engine off"),TEXT("Space"),
           EngineX,EngineY,EngineWidth,EngineHeight,Helm.bEngineOn ? ETile::Running : ETile::Stopped,
           FLinearColor::White,true);
}
