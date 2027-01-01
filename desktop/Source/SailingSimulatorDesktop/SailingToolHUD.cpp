#include "SailingTrial.h"

#include "Camera/PlayerCameraManager.h"
#include "GlobalRenderResources.h"
#include "SailingCanvasText.h"
#include "SailingPlayerController.h"

namespace
{
using ETool = ESailingTool;
const FLinearColor Ink(.008f,.026f,.043f);
const FLinearColor Foam(.88f,.97f,.96f);
const FLinearColor Mint(.19f,.91f,.74f);
const FLinearColor Muted(.48f,.65f,.7f);

const TCHAR* NameOf(ETool Tool)
{
    switch (Tool)
    {
    case ETool::Binoculars: return TEXT("Binoculars");
    case ETool::Shovel: return TEXT("Shovel");
    case ETool::Flare: return TEXT("Flare gun");
    default: return TEXT("Empty hands");
    }
}

const TCHAR* ActionOf(ETool Tool)
{
    switch (Tool)
    {
    case ETool::Binoculars: return TEXT("LMB   Look through / lower");
    case ETool::Shovel: return TEXT("LMB   Dig");
    case ETool::Flare: return TEXT("LMB   Red   ·   RMB   Green");
    default: return TEXT("");
    }
}

void Caption(UCanvas& Canvas, FVector2D At, const FString& Text, int32 Pt, double Width,
             FLinearColor Tint, bool bBold = false)
{
    namespace Loc = Sailing::Localization;
    const auto Font = Loc::Font(bBold ? TEXT("Bold") : TEXT("Regular"), Pt);
    const auto Words = Sailing::ShapeCanvasText(Loc::String(Text), Font);
    const double Scale = FMath::Min(1., Width / FMath::Max(1, Words->GetMeasuredWidth()));
    At -= FVector2D(Words->GetMeasuredWidth(), Words->GetMaxTextHeight()) * (.5 * Scale);
    FCanvasShapedTextItem Item(At, Words, Tint);
    Item.Scale = FVector2D(Scale);
    Canvas.DrawItem(Item);
}

// Batch the ring, the three illustrations and the optical mask as untextured
// triangles. Interpolated vertex alpha softens the field stop at any resolution.
struct FShapes
{
    TArray<FCanvasUVTri> Tris;
    void Draw(UCanvas& Canvas)
    {
        FCanvasTriangleItem Item({}, {}, {}, GWhiteTexture);
        Item.BlendMode = SE_BLEND_Translucent;
        Item.TriangleList = MoveTemp(Tris);
        Canvas.DrawItem(Item);
    }

    void Tri(FVector2D A, FVector2D B, FVector2D C, FLinearColor X, FLinearColor Y, FLinearColor Z)
    {
        auto& T = Tris.AddDefaulted_GetRef();
        T.V0_Pos=A; T.V1_Pos=B; T.V2_Pos=C;
        T.V0_Color=X; T.V1_Color=Y; T.V2_Color=Z;
    }

    void Band(FVector2D A, FVector2D B, FVector2D C, FVector2D D, FLinearColor Inner, FLinearColor Outer)
    {
        Tri(A,B,C,Inner,Inner,Outer);
        Tri(A,C,D,Inner,Outer,Outer);
    }

    void Arc(FVector2D At, double In, double Out, FLinearColor Fill, double Start=0., double Sweep=360.)
    {
        const int32 Count = FMath::Max(12, FMath::CeilToInt(Sweep / (Out < 20. ? 15. : 3.)));
        FVector2D A = FVector2D(1.,0.).GetRotated(Start);
        for (int32 I=1; I<=Count; ++I)
        {
            const FVector2D B = FVector2D(1.,0.).GetRotated(Start+I*Sweep/Count);
            Band(At+A*In,At+B*In,At+B*Out,At+A*Out,Fill,Fill);
            A=B;
        }
    }

    void Icon(FVector2D At, ETool Tool, FLinearColor Face, FLinearColor Shade)
    {
        const double Angle = Tool==ETool::Shovel ? 38. : Tool==ETool::Flare ? -18. : 0.;
        const auto P = [&](double X, double Y) { return At+FVector2D(X,Y).GetRotated(Angle); };
        const auto Box = [&](double X,double Y,double W,double H,FLinearColor Color)
        {
            Band(P(X,Y),P(X+W,Y),P(X+W,Y+H),P(X,Y+H),Color,Color);
        };
        if (Tool==ETool::Binoculars)
        {
            Box(-15,-8,30,15,Face);
            for (double S : {-1.,1.})
            {
                Box(12*S-7,-27,14,7,Face);
                Band(P(12*S-8,-18),P(12*S+8,-18),P(19*S+16,10),P(19*S-16,10),Face,Face);
                const FVector2D Lens=P(19*S,10);
                Arc(Lens,0,16,Face);
                Arc(Lens,0,12,Shade);
                Arc(Lens,7,9,Face,195,82);
            }
            Arc(At,0,6,Shade);
            Arc(At,0,3,Face);
        }
        else if (Tool==ETool::Flare)
        {
            Box(-28,-20,59,15,Face);
            Box(-34,-23,4,21,Face);
            Box(-25,-4,45,6,Face);
            Band(P(7,1),P(23,1),P(30,26),P(12,26),Face,Face);
            Box(13,23,19,4,Face);
            Box(-9,2,3,11,Face);
            Box(-9,11,20,3,Face);
            Box(-20,-20,3,15,Shade);
            Box(29,-17,6,4,Face);
            Arc(P(17,-4),0,3,Shade);
        }
        else
        {
            Box(-11,-37,22,5,Face);
            for (double S : {-1.,1.})
                Band(P(11*S,-34),P(7*S,-34),P(0,-18),P(3*S,-18),Face,Face);
            Box(-3,-20,6,40,Face);
            Band(P(-16,9),P(16,9),P(14,26),P(-14,26),Face,Face);
            Tri(P(-14,26),P(14,26),P(0,37),Face,Face,Face);
            Box(-1.5,9,3,14,Shade);
        }
    }
};

void Wheel(UCanvas& Canvas, FVector2D Centre, const FSailingToolBelt& Belt)
{
    const ETool Focus=Belt.Hovered();
    FShapes Art;
    Art.Tris.Reserve(1800);
    Art.Arc(Centre,0,115,Ink.CopyWithNewOpacity(.96f));
    Art.Arc(Centre,111,112,Muted.CopyWithNewOpacity(.36f));
    Art.Arc(Centre,271,272,Foam.CopyWithNewOpacity(.47f));
    for (ETool Slot : {ETool::Binoculars,ETool::Flare,ETool::Shovel})
    {
        const FVector2D D=Belt.Direction(Slot);
        const double Start=FMath::RadiansToDegrees(FMath::Atan2(D.Y,D.X))-59.4;
        const bool bHot=Focus==Slot;
        Art.Arc(Centre,120,264,bHot ? FLinearColor(.009f,.102f,.125f,.98f) : Ink.CopyWithNewOpacity(.89f),Start,118.8);
        Art.Arc(Centre,bHot ? 257 : 262,264,bHot ? Mint : Muted.CopyWithNewOpacity(.75f),Start,118.8);
        if (Belt.Equipped==Slot) Art.Arc(Centre,120,124,Mint,Start+49.4,20.);
        Art.Icon(Centre+D*189.-FVector2D(0.,13.),Slot,bHot ? Mint : Foam,Ink);
    }
    if (Focus!=ETool::None)
    {
        const auto D=Belt.Cursor.GetSafeNormal();
        const FVector2D Side(-D.Y,D.X);
        Art.Tri(Centre+D*130.,Centre+D*106.+Side*12.,Centre+D*106.-Side*12.,Mint,Mint,Mint);
    }
    Art.Draw(Canvas);
    Caption(Canvas,Centre-FVector2D(0,307),TEXT("Equipment"),20,460,Foam,true);
    for (ETool Slot : {ETool::Binoculars,ETool::Flare,ETool::Shovel})
    {
        const FVector2D D=Belt.Direction(Slot);
        const FString Key=FString::FromInt(int32(Slot));
        const FString Text=Key+TEXT("   ")+Sailing::Localization::String(NameOf(Slot));
        Caption(Canvas,Centre+FVector2D(D.X*161.,D.Y*189.+37.),Text,15,151,Slot==Focus ? Mint : Foam,true);
    }
    Caption(Canvas,Centre-FVector2D(0,16),NameOf(Focus),18,192,Foam,true);
    Caption(Canvas,Centre+FVector2D(0,19),Focus==ETool::None ? TEXT("U") : ActionOf(Focus),13,184,Mint);
    if (Focus==ETool::Binoculars) Caption(Canvas,Centre+FVector2D(0,53),TEXT("10×"),14,92,Mint,true);
    Caption(Canvas,Centre+FVector2D(0,307),Focus==ETool::None ? TEXT("Release U to stow") :
        TEXT("Release U to equip"),16,560,Foam);
}

void FieldStop(UCanvas& Canvas, FVector2D Centre)
{
    const double Radius=FMath::Min(Centre.Y*.935,Centre.X*.65), Offset=Radius*.44;
    const auto Black=FLinearColor::Black;
    FShapes Mask;
    Mask.Tris.Reserve(1440);
    // Intersect a ray from the bridge with the farther of the two circular eyepieces.
    const auto Rim = [=](FVector2D Axis)
    {
        return FMath::Abs(Axis.X)*Offset + FMath::Sqrt(Radius*Radius-FMath::Square(Axis.Y*Offset));
    };
    FVector2D A(1.,0.);
    const double Far=Centre.Size()+10.;
    for (int32 I=1; I<=240; ++I)
    {
        const FVector2D B=FVector2D(1.,0.).GetRotated(1.5*I);
        const FVector2D U=A*Rim(A), V=B*Rim(B);
        Mask.Band(Centre+U*.72,Centre+V*.72,Centre+V*.987,Centre+U*.987,
            Black.CopyWithNewOpacity(0.f),Black.CopyWithNewOpacity(.33f));
        Mask.Band(Centre+U*.987,Centre+V*.987,Centre+V,Centre+U,Black.CopyWithNewOpacity(.33f),Black);
        Mask.Band(Centre+U,Centre+V,Centre+B*Far,Centre+A*Far,Black,Black);
        A=B;
    }
    Mask.Draw(Canvas);
}
}

bool ASailingTrialHUD::DrawTools(const ASailingPlayerController& Player, FVector2D Size)
{
    const auto& Belt=Player.Tools();
    const auto Held=Belt.Equipped;
    const FVector2D C=Size*.5;
    if (Belt.bOpen)
    {
        DrawRect(Ink.CopyWithNewOpacity(.56f),0,0,Size.X,Size.Y);
        Wheel(*Canvas,C,Belt);
        return true;
    }
    if (Held==ETool::None) return false;
    if (Belt.Lift>.44f)
    {
        if (Belt.Lift>=.75f)
        {
            FieldStop(*Canvas,C);
            const double Yaw=Player.PlayerCameraManager->GetCameraRotation().Yaw;
            const int32 Heading=(FMath::RoundToInt(Yaw)%360+360)%360;
            const float Y=Size.Y-25;
            const FLinearColor Gold(1.f,.72f,.28f);
            Caption(*Canvas,{C.X-55,Y},TEXT("10×"),17,68,Gold,true);
            Caption(*Canvas,{C.X+42,Y},FString::Printf(TEXT("%03d°"),Heading),17,82,Foam,true);
            DrawRect(Muted,C.X-7,Y-10,1,20);
            for (int32 Side : {-1,1})
            {
                const FLinearColor Mark(0.f,.008f,.008f,.82f);
                DrawRect(Mark,C.X+(Side<0 ? -108 : 12),C.Y-1,96,2);
                for (int32 I=1; I<=6; ++I)
                {
                    const int32 H=I%3 ? 5 : 10;
                    DrawRect(Mark,C.X+Side*18*I-1,C.Y-H,2,H*2);
                }
                DrawRect(Mark,C.X-1,C.Y+(Side<0 ? -34 : 12),2,22);
            }
        }
        const float Fade=FMath::SmoothStep(.44f,.74f,Belt.Lift)*(1.f-FMath::SmoothStep(.75f,.98f,Belt.Lift));
        DrawRect(FLinearColor(0,0,0,Fade),0,0,Size.X,Size.Y);
        return true;
    }
    DrawRect(Ink.CopyWithNewOpacity(.87f),C.X-204,Size.Y-55,408,39);
    Caption(*Canvas,{C.X-121,Size.Y-35},NameOf(Held),14,135,Mint,true);
    DrawRect(Muted.CopyWithNewOpacity(.52f),C.X-46,Size.Y-45,1,20);
    Caption(*Canvas,{C.X+79,Size.Y-35},ActionOf(Held),14,230,Foam);
    return false;
}
