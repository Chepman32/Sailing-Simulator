#include "SailingTrial.h"

#include "Engine/Canvas.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Kismet/KismetRenderingLibrary.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "StaticMeshResources.h"
#include "GlobalRenderResources.h"
#include "SailingCanvasText.h"
#include "SailingCollection.h"
#include "SailingMegaIsland.h"
#include "SailingPlayerController.h"
#include "SailingWeather.h"
#include "SailingHands.h"

namespace
{
using namespace Sailing::Phone;
namespace Loc=Sailing::Localization;
constexpr double Width=360., Height=814., Density=3.;
const FLinearColor White=FLinearColor::White;
const FLinearColor Ink(.014,.028,.064), Muted(.11,.16,.23), Blue(.018,.14,.63), Pale(.82,.89,1.);
const TCHAR* Titles[]={TEXT("Messages"),TEXT("Collection"),TEXT("Store"),TEXT("Map"),
    TEXT("Guide"),TEXT("Phone"),TEXT("Tasks"),TEXT("Weather"),TEXT(""),TEXT("Recent apps")};
FName AppButton(EApp App) { return FName(TEXT("PhonePage"),int32(App)+1); }
}

// Project the imported mesh in the HUD pass. This keeps the physical bezel, side keys and
// exact display silhouette at output resolution, independent of the world's TSR resolution.
// Reproject the grip and case together during wrist rotation. Once raised, only
// the screen contents, small breathing offset and reflected sun need updating.
struct FPhoneProjection
{
    struct FTarget { FName Id; FVector2D Position, Extent; };
    TArray<FTarget> Targets;
    Sailing::Hands::FSurface Hand;
    TStrongObjectPtr<UTexture2D> Grain;
    FCanvasTriangleItem Palm{FCanvasUVTri{},GWhiteTexture};
    FCanvasTriangleItem Fingers{FCanvasUVTri{},GWhiteTexture};
    float Lift=-1.f, Night=-1.f;
    FCanvasTriangleItem Body{FCanvasUVTri{},GWhiteTexture};
    TArray<FCanvasUVTri> Screen;
    FVector2D Size, Origin, Scale;
    FState Last;
    double NextRefresh=0.;

    bool NeedsRefresh(const FState& Now) const
    {
        return FPlatformTime::Seconds()>=NextRefresh || Last.App!=Now.App || Last.Number!=Now.Number ||
            Last.bCalling!=Now.bCalling || Last.bLocalMap!=Now.bLocalMap || Last.Habitat!=Now.Habitat;
    }

    explicit FPhoneProjection(FVector2D Viewport) : Size(Viewport)
    {
        Hand.PhoneGrip();
        // Small seamless detail tile, mapped in grip space. Its weave stays on
        // the wrist rather than sliding across the skin when the handset turns.
        TArray<uint8> Detail;
        FRandomStream Random(357);
        for (int32 Y=0; Y<128; ++Y)
            for (int32 X=0; X<128; ++X)
            {
                const double Weave=FMath::Cos((X+Y)*UE_HALF_PI)*FMath::Sin((X-Y)*UE_PI*.25);
                const uint8 Value=uint8(226.+13.*Weave+Random.FRandRange(-16.f,16.f));
                Detail.Append({Value,Value,Value,255});
            }
        Grain.Reset(UTexture2D::CreateTransient(128,128,PF_B8G8R8A8,NAME_None,Detail));
        Grain->SRGB=false;
        Grain->Filter=TF_Bilinear;
        Grain->UpdateResource();
        Palm.Texture=Fingers.Texture=Grain->GetResource();
    }

    void Pose(const UStaticMesh& Model,int32 GlassSlot,float Progress,float Darkness)
    {
        if (Lift==Progress && FMath::Abs(Night-Darkness)<.025f) return;
        Lift=Progress;
        Night=Darkness;
        Screen.Reset();
        const double Travel=1.-FMath::SmoothStep(.02,1.,double(Lift));
        const double Turn=1.-FMath::SmoothStep(.14,.93,double(Lift));
        const double Settle=FMath::Sin(UE_PI*FMath::SmoothStep(.62,1.,double(Lift)));
        const FQuat Rotation=FQuat(FVector::RightVector,FMath::DegreesToRadians(-31.*Turn+1.6*Settle))*
            FQuat(FVector::ForwardVector,FMath::DegreesToRadians(47.*Turn-2.7*Settle))*
            FQuat(FVector::UpVector,FMath::DegreesToRadians(-18.*Turn));
        const double Zoom=FMath::Min(Size.Y/21.5,Size.X/12.8)*(1.-.32*Travel);
        const FVector2D Center(Size.X*.5+Size.Y*(.36*Travel+.064*FMath::Sin(UE_PI*Travel)),
            Size.Y*(.434+.854*Travel-.022*Settle));
        const auto& LOD=Model.GetRenderData()->LODResources[0];
        const auto& Verts=LOD.VertexBuffers.PositionVertexBuffer;
        const auto& Attributes=LOD.VertexBuffers.StaticMeshVertexBuffer;
        const auto Ids=LOD.IndexBuffer.GetArrayView();
        FBox Display(ForceInit);
        for (const auto& Part : LOD.Sections)
            if (Part.MaterialIndex==GlassSlot)
                for (uint32 I=0; I<Part.NumTriangles*3; ++I) Display+=FVector(Verts.VertexPosition(Ids[Part.FirstIndex+I]));
        const double P=FMath::DegreesToRadians(Pitch), Y=FMath::DegreesToRadians(Yaw);
        const auto ToScreen=[&](const FVector& V)
        {
            return Center+Zoom*FVector2D(V.X*FMath::Cos(Y)-V.Y*FMath::Sin(Y),-V.Z*FMath::Cos(P)-V.Y*FMath::Sin(P));
        };
        const FVector2D Span=FVector2D(Display.GetSize().X*FMath::Cos(Y),Display.GetSize().Z*FMath::Cos(P))*Zoom;
        Origin=Center-Span*.5;
        Scale=Span/FVector2D(Width,Height);
        struct FFace { double Depth; FCanvasUVTri Tri; };
        TArray<FFace> Case,Back,Front;
        struct FVertex { FVector2D Point,UV; FLinearColor Color; double Depth; };
        TArray<FVertex> Projected;
        Projected.Reserve(Hand.Vertices.Num());
        const FVector Key=FVector(-.56,.67,.79).GetSafeNormal();
        // The thumb opens away from the side buttons during the draw, then
        // flexes back at the base as the wrist finishes turning.
        const FVector ThumbBase(5.26,-.15,-4.22);
        const FQuat Flex(FVector::RightVector,.22*(1.-FMath::SmoothStep(.44,.96,double(Lift))));
        const FVector Sight(.12,1.,-.21);
        for (int32 I=0; I<Hand.Vertices.Num(); ++I)
        {
            const FVector Local=Hand.Vertices[I];
            const bool bThumb=I>=Hand.Thumb;
            const FVector Grip=bThumb ? FMath::Lerp(Local,ThumbBase+Flex.RotateVector(Local-ThumbBase),
                FMath::SmoothStep(-5.8,-3.8,Local.Z)) : Local;
            const FVector V=Rotation.RotateVector(Grip);
            const FVector N=Rotation.RotateVector(bThumb ? Flex.RotateVector(Hand.Normals[I]) : Hand.Normals[I]);
            const FColor Pigment=Hand.Colors[I];
            // Soft contact darkening adjacent to the bezel. The display remains
            // a small cool light source on the fingertips after sunset.
            const double Gap=FMath::Max(FMath::Abs(Local.X)-3.74,FMath::Abs(Local.Z)-8.09);
            const double Edge=FMath::Max(Gap,FMath::Abs(Local.Y+.38)-.44);
            float Occlusion=.49+.51*FMath::SmoothStep(-.12,1.05,Edge);
            if (I>=Hand.Glove && I<Hand.Fingers)
            {
                const double Thenar=FVector::Distance(Local,FVector(5.,1.,-5.25));
                Occlusion*=.54+.46*FMath::SmoothStep(1.,3.4,Thenar);
            }
            const float Diffuse=.44f+.76f*FMath::Max(0.,N.Dot(Key))+.15f*N.Z;
            const float Gloss=FMath::Pow(FMath::Max(0.,N.Dot(FVector(-.28,.89,.35))),Pigment.A>240 ? 26. : 12.);
            const float Rim=FMath::Pow(1.-FMath::Abs(N.Y),3.)*FMath::Max(0.,N.Z);
            const auto Day=FLinearColor::FromSRGBColor(Pigment)*Diffuse+White*(Gloss*(Pigment.A>240 ? .127f : .032f)+Rim*.063f);
            const auto Tint=Day*FMath::Lerp(White,FLinearColor(.15,.21,.35),Night)*Occlusion;
            const FVector2D UV=FVector2D(Local.X+.36*Local.Y,Local.Z-.27*Local.Y)/(Pigment.A>=200 ? 2.45 : 3.65);
            Projected.Add({ToScreen(V),UV,(Tint*1.09f).CopyWithNewOpacity(1.f),V.Dot(Sight)});
        }
        for (int32 I=0; I<Hand.Faces.Num(); I+=3)
        {
            const auto& A=Projected[Hand.Faces[I]];
            const auto& B=Projected[Hand.Faces[I+1]];
            const auto& C=Projected[Hand.Faces[I+2]];
            if (((B.Point-A.Point)^(C.Point-A.Point))>=0.) continue;
            if (FMath::Max3(A.Point.Y,B.Point.Y,C.Point.Y)<0. || FMath::Min3(A.Point.Y,B.Point.Y,C.Point.Y)>Size.Y) continue;
            FCanvasUVTri Tri{};
            Tri.V0_Pos=A.Point; Tri.V1_Pos=B.Point; Tri.V2_Pos=C.Point;
            Tri.V0_Color=A.Color; Tri.V1_Color=B.Color; Tri.V2_Color=C.Color;
            Tri.V0_UV=A.UV; Tri.V1_UV=B.UV; Tri.V2_UV=C.UV;
            // The leather and wrist always sit behind the case. Keep the binding
            // over the sleeve and the curled pads over the left and right rails.
            const int32 Index=Hand.Faces[I];
            const bool bDigit=Index>=Hand.Fingers;
            const bool bPad=bDigit && Hand.Colors[Index].A>200 && Hand.Vertices[Index].Y>-.25;
            const int32 Layer=bDigit ? (Hand.Colors[Index].A==130 ? 0 : 2) : Index>=Hand.Glove ? 1 : 3;
            (bPad ? Front : Back).Add({Layer*200.+A.Depth+B.Depth+C.Depth,Tri});
        }
        for (const auto& Part : LOD.Sections)
        {
            const bool bGlass=Part.MaterialIndex==GlassSlot;
            const bool bRim=Model.GetStaticMaterials()[Part.MaterialIndex].MaterialSlotName==TEXT("Plastic_Blue_16");
            for (uint32 I=0; I<Part.NumTriangles; ++I)
            {
                FCanvasUVTri Tri{};
                double Depth=0.;
                const auto Project=[&](int32 Corner,FVector2D& Pos,FVector2D& UV,FLinearColor& Tint)
                {
                    const int32 Index=Ids[Part.FirstIndex+I*3+Corner];
                    const FVector V=FVector(Verts.VertexPosition(Index))-Display.GetCenter();
                    Depth+=V.Y;
                    UV=FVector2D(Attributes.GetVertexUV(Index,0));
                    Pos=ToScreen(Rotation.RotateVector(V));
                    const FVector N=Rotation.RotateVector(FVector(FVector3f(Attributes.VertexTangentZ(Index))));
                    const float Light=FMath::Max(0.,N.Dot(FVector(-.48,.6,.64)));
                    const float Spec=FMath::Pow(FMath::Max(0.,N.Dot(FVector(.57,.82,.04))),24.);
                    const FLinearColor Base=bRim ? FLinearColor(.148,.404,.628) : FLinearColor(.011,.015,.024);
                    Tint=bGlass ? White : (Base*(.34f+Light)+White*(Spec*.27f)).CopyWithNewOpacity(1.f);
                };
                Project(0,Tri.V0_Pos,Tri.V0_UV,Tri.V0_Color);
                Project(1,Tri.V1_Pos,Tri.V1_UV,Tri.V1_Color);
                Project(2,Tri.V2_Pos,Tri.V2_UV,Tri.V2_Color);
                if (bGlass) Screen.Add(Tri);
                else if (Depth> -2.5 && FMath::Abs((Tri.V1_Pos-Tri.V0_Pos)^(Tri.V2_Pos-Tri.V0_Pos))>.001)
                    Case.Add({Depth,Tri});
            }
        }
        const auto Sort=[](TArray<FFace>& Layer,FCanvasTriangleItem& Item)
        {
            Layer.Sort([](const FFace& A,const FFace& B){return A.Depth<B.Depth;});
            Item.TriangleList.Reset(Layer.Num());
            for (const auto& Face : Layer) Item.TriangleList.Add(Face.Tri);
        };
        Sort(Back,Palm);
        Sort(Case,Body);
        Sort(Front,Fingers);
    }
};

namespace
{
struct FPhonePainter
{
    UCanvas& Surface;
    UTexture2D* Atlas;
    UTexture2D* Wallpaper;
    UTexture2D* Cargo;
    FPhoneProjection& Model;
    const ASailingPlayerController& Player;
    const ASailingYachtPawn& Yacht;
    const ASailingMegaIsland& City;

    void Hit(FName Id,double X,double Y,double W,double H) const
    {
        Model.Targets.Add({Id,Model.Origin+Model.Scale*FVector2D(X,Y),Model.Scale*FVector2D(W,H)});
    }
    void Tile(int32 Id,double X,double Y,double W,double H,FLinearColor Tint=White) const
    {
        Surface.K2_DrawTexture(Atlas,{X,Y},{W,H},{(Id%4)*.25,(Id/4)*.25},{.25,.25},Tint);
    }
    void Box(double X,double Y,double W,double H,FLinearColor Tint,double R=16.) const
    {
        const double D=FMath::Min3(R*2.,W*.5,H*.5);
        const double U[]={0,.4,.6,1}, L[]={X,X+D,X+W-D,X+W}, T[]={Y,Y+D,Y+H-D,Y+H};
        for (int I=0; I<3; ++I) for (int J=0; J<3; ++J)
            Surface.K2_DrawTexture(Atlas,{L[I],T[J]},{L[I+1]-L[I],T[J+1]-T[J]},
                {(.02+.96*U[I])*.25,.5+(.02+.96*U[J])*.25},{.24*(U[I+1]-U[I]),.24*(U[J+1]-U[J])},Tint);
    }
    void Text(const FString& Value,double X,double Y,double W,float Size,FLinearColor Tint=Ink,
        bool Bold=false,bool Center=false) const
    {
        if (Value.IsEmpty()) return;
        const auto Font=Loc::Font(Bold ? TEXT("Bold") : TEXT("Regular"),Size*Density);
        const auto Glyphs=Sailing::ShapeCanvasText(Value,Font);
        const double Length=Glyphs->GetMeasuredWidth()/Density;
        const double Fit=FMath::Min(1.,W/FMath::Max(1.,Length));
        const double Offset=Center ? (W-Length*Fit)*.5 : Loc::IsRightToLeft() ? W-Length*Fit : 0.;
        FCanvasShapedTextItem Item({X+Offset,Y+(1.-Fit)*Size*.7},Glyphs,Tint);
        Item.Scale=FVector2D(Fit/Density);
        Surface.DrawItem(Item);
    }
    void Paragraph(FString Value,double X,double Y,double W,float Size,int32 Lines,FLinearColor Tint=Ink) const
    {
        const auto Font=Loc::Font(TEXT("Regular"),Size*Density);
        while (!Value.IsEmpty() && Lines-->0)
        {
            int32 End=Value.Len();
            while (Lines>0 && Sailing::ShapeCanvasText(Value.Left(End),Font)->GetMeasuredWidth()>W*Density)
            {
                int32 Space=INDEX_NONE;
                if (!Value.Left(End).FindLastChar(' ',Space) || Space<1) break;
                End=Space;
            }
            Text(Value.Left(End),X,Y,W,Size,Tint);
            Value=Value.Mid(End).TrimStart();
            Y+=Size*1.72;
        }
    }
    void Button(FName Id,const FString& Title,double Y) const
    {
        Box(24,Y,312,55,Blue,26);
        Text(Title,36,Y+13,288,16,White,true,true);
        Hit(Id,24,Y,312,55);
    }
    void Draw() const;
    void Home(const FString& Time,const FString& Weather) const;
    void Lists(EApp App) const;
    void Tasks() const;
    void ItemIcon(Sailing::Cargo::EItem Item,double X,double Y) const
    {
        const int32 Icon=int32(Item)-Sailing::Cargo::GearCount;
        Surface.K2_DrawTexture(Cargo,{X,Y},{44,44},{(Icon%6)/6.,(Icon/6)/4.},{1./6.,.25});
    }
    void Dialler() const;
    void Guide() const;
    void Chart() const;
};

void FPhonePainter::Home(const FString& Time,const FString& Weather) const
{
    Surface.K2_DrawTexture(Wallpaper,{0,0},{Width,Height},{0,0});
    Text(Time,18,58,324,58,White,false,true);
    const auto& Pier=Sailing::Islands::NearestPier(Sailing::Meridian::LocalXY(Yacht.WorldFocus()));
    Text(Loc::String(Pier.Name)+TEXT("  ·  ")+Weather,26,153,308,14,White,false,true);
    const EApp Apps[]={EApp::Guide,EApp::Tasks,EApp::Collection,EApp::Weather,
                       EApp::Dialler,EApp::Messages,EApp::Map,EApp::Store};
    Box(10,635,340,113,FLinearColor(1,1,1,.14f),30);
    for (int I=0; I<8; ++I)
    {
        const double X=54.+84.*(I%4), Y=I<4 ? 512. : 649.;
        Tile(int32(Apps[I]),X-30,Y,60,60);
        Text(Loc::String(Titles[int32(Apps[I])]),X-40,Y+64,80,11,White,false,true);
        Hit(AppButton(Apps[I]),X-42,Y-9,84,100);
    }
    Hit(TEXT("PhoneWeather"),25,54,310,135);
}

void FPhonePainter::Lists(EApp App) const
{
    const auto Rows=City.PhoneRows(int32(App),Player.Wallet(),false);
    for (int32 I=0; I<Rows.Num(); ++I)
    {
        const double Y=138.+I*119.;
        Box(15,Y,330,110,White);
        Tile(9,25,Y+31,42,42,Pale);
        Text(FString::FromInt(I+4),25,Y+39,42,15,Blue,true,true);
        if (App==EApp::Messages && I<ContactCount)
        {
            const FString Name=City.PhoneContact(I);
            Text(Name,79,Y+9,250,14,Ink,true);
            Paragraph(Rows[I],79,Y+35,250,13,3,Muted);
        }
        else Paragraph(Rows[I],79,Y+18,250,13,4);
        Hit(FName(TEXT("PhoneAction"),I+1),15,Y,330,110);
    }
    const FString Note=App==EApp::Collection ? Player.CollectionHint() : Player.NoticeText();
    if (!Note.IsEmpty())
    {
        Box(15,630,330,116,Pale);
        Paragraph(Note,30,642,300,13,4,Blue);
    }
}

void FPhonePainter::Tasks() const
{
    for (int32 I=0; I<ContactCount; ++I)
    {
        const auto Job=City.PhoneTask(I,Player.Wallet());
        const double Y=132.+I*112.;
        Box(15,Y,330,101,White);
        ItemIcon(Job.Item,27,Y+26);
        Text(Loc::String(Sailing::Cargo::Get(Job.Item).Name),82,Y+13,171,14,Ink,true);
        Text(Job.bSent ? Loc::String(TEXT("Sent")) : FString::Printf(TEXT("+%d"),Job.Reward),
            255,Y+15,80,13,Blue,true,true);
        Text(City.PhoneContact(I),82,Y+45,145,13,Muted);
        Text(FString::Printf(TEXT("%d / %d"),Job.Found,Job.Required),256,Y+45,75,13,Muted,false,true);
        Box(82,Y+76,237,7,Pale,3);
        if (Job.Found) Box(82,Y+76,237.*Job.Found/Job.Required,7,Job.bSent ? FLinearColor(.02,.54,.35) : Blue,3);
        Hit(FName(TEXT("PhoneAction"),I+1),15,Y,330,101);
    }
    const auto Port=City.ServiceActions(EMeridianService::Port,Player.Wallet());
    if (!Port.IsEmpty())
    {
        Box(15,481,330,137,Pale);
        Text(Loc::String(TEXT("Harbour office")),31,497,296,15,Blue,true);
        Paragraph(Port[0],31,534,296,14,3);
        Hit(AppButton(EApp::Map),15,481,330,137);
    }
    Button(AppButton(EApp::Messages),Loc::String(TEXT("Open Messages")),656);
}

void FPhonePainter::Dialler() const
{
    const auto& State=Player.Phone();
    if (State.bCalling)
    {
        const int32 I=State.Contact();
        const FString Name=City.PhoneContact(I);
        Tile(9,120,156,120,120,Pale);
        Text(Name.IsEmpty() ? TEXT("?") : Name.Left(1),120,174,120,49,Blue,true,true);
        Text(Name,18,298,324,23,Ink,true,true);
        Text(State.Number,18,344,324,18,Muted,false,true);
        Box(18,409,324,173,White);
        Paragraph(City.PhoneReply(I,Player.Wallet()),36,431,288,16,5);
        Tile(15,145,639,70,70);
        Hit(TEXT("HangUp"),130,625,100,100);
        return;
    }
    for (int32 I=0; I<ContactCount; ++I)
    {
        const double X=15+112*I;
        Box(X,133,105,78,White);
        Text(City.PhoneContact(I),X+6,143,93,14,Ink,true,true);
        Text(FString::FromInt(FirstNumber+I),X+5,170,95,13,Blue,false,true);
        Hit(FName(TEXT("Contact"),I+1),X,133,105,78);
    }
    Text(State.Number,32,245,248,24,Ink,false,true);
    Text(TEXT("←"),282,245,54,24,Blue,false,true);
    Hit(FName(TEXT("Dial"),13),277,236,65,66);
    constexpr int32 Codes[]={1,2,3,4,5,6,7,8,9,10,0,11};
    for (int32 I=0; I<12; ++I)
    {
        const double X=44+(I%3)*101, Y=316+I/3*82;
        Tile(9,X,Y,70,70,White);
        Text(FString::Chr(Keys[Codes[I]]),X,Y+12,70,26,Ink,false,true);
        Hit(FName(TEXT("Dial"),Codes[I]+1),X-10,Y-4,90,78);
    }
    Tile(int32(EApp::Dialler),145,660,70,70);
    Hit(FName(TEXT("Dial"),14),132,650,96,90);
}

void FPhonePainter::Guide() const
{
    using namespace Sailing::Collection;
    const int32 Selected=Player.Phone().Habitat;
    for (int32 I=0; I<Sets().Num(); ++I)
    {
        const double X=14+I*112;
        Box(X,130,108,45,I==Selected ? Blue : White);
        Text(Loc::String(Sets()[I].Name),X+5,142,98,13,I==Selected ? White : Blue,true,true);
        Hit(FName(TEXT("PhoneAction"),I+1),X,130,108,45);
    }
    Paragraph(Loc::String(Sets()[Selected].Hint),24,193,312,13,4,Muted);
    Text(Loc::String(TEXT("First discovery")),24,298,310,13,Blue,true);
    double Y=332;
    for (const auto& Find : Catalog())
    {
        if (int32(Find.Habitat)!=Selected) continue;
        ItemIcon(Find.Item,21,Y);
        Text(Loc::String(Sailing::Cargo::Get(Find.Item).Name),75,Y+10,176,13,Ink,true);
        Text(FString::Printf(TEXT("+%d"),Find.FirstCredit),265,Y+10,66,14,Blue,true,true);
        Y+=51;
    }
}

void FPhonePainter::Chart() const
{
    const FVector Position=Yacht.WorldFocus();
    const FVector2D Local=Sailing::Meridian::LocalXY(Position);
    const auto& Pier=Sailing::Islands::NearestPier(Local);
    if (Player.Phone().bLocalMap)
        FSailingChart::DrawMeridianInset(Surface,{21,136},318.,FVector2D(Position)*.01,
            FVector2D(Player.PlayerCameraManager->GetCameraRotation().Vector()));
    else Player.ChartView().DrawPhoneMap(Surface,{21,136},318.,FVector2D(Position)*.01);
    Tile(9,280,393,48,48,White);
    Text(Player.Phone().bLocalMap ? TEXT("−") : TEXT("+"),280,393,48,27,Blue,true,true);
    Hit(TEXT("PhoneZoom"),21,136,318,318);
    Text(Loc::String(TEXT("Nearest pier")),25,477,310,14,Muted);
    Text(Loc::String(Pier.Name)+TEXT("  ·  ")+Loc::Format(TEXT("{0} m"),{FMath::RoundToInt((Pier.Pier()-Local).Size())}),25,508,310,17,Ink,true);
    if (Player.ChartView().HasWaypoint())
        Paragraph(Player.ChartView().WaypointReadout(Yacht),25,564,310,13,3,Blue);
    Button(TEXT("ChartPage"),Loc::String(TEXT("Open chart"))+TEXT("  ·  Q"),656);
}

void FPhonePainter::Draw() const
{
    const auto& State=Player.Phone();
    const auto App=State.App;
    const bool bHome=App==EApp::Home;
    const auto* Weather=Player.WorldWeather();
    const FString Sky=Weather ? Loc::String(Weather->ConditionName()) : FString();
    const FString Time=FDateTime::Now().ToString(TEXT("%H:%M"));
    if (bHome) Home(Time,Sky);
    else
    {
        Surface.K2_DrawTexture(nullptr,{0,0},{Width,Height},{0,0},{1,1},FLinearColor(.9,.937,.99),BLEND_Opaque);
        Text(Loc::String(Titles[int32(App)]),21,58,212,24,Ink,true);
        if (App<=EApp::Store || App==EApp::Tasks)
            Text(Loc::Format(TEXT("{0} coins"),{Player.Coins()}),238,72,101,13,Blue,true,true);
        switch (App)
        {
        case EApp::Messages: case EApp::Collection: case EApp::Store: Lists(App); break;
        case EApp::Tasks: Tasks(); break;
        case EApp::Map: Chart(); break;
        case EApp::Dialler: Dialler(); break;
        case EApp::Guide: Guide(); break;
        case EApp::Weather:
        {
            Tile(int32(EApp::Weather),135,150,90,90);
            Text(Sky,25,257,310,24,Ink,true,true);
            const auto Row=[&](double Y,const TCHAR* Label,const FString& Value)
            {
                Box(17,Y,326,88,White);
                Text(Loc::String(Label),31,Y+29,174,14,Muted);
                Text(Value,213,Y+26,118,17,Blue,true,true);
            };
            Row(356,TEXT("Apparent wind"),FString::Printf(TEXT("%.1f kn"),Yacht.ReadSail().ApparentSpeedMps*Sailing::KnotsPerMps));
            Row(457,TEXT("Rain intensity"),FString::Printf(TEXT("%.0f%%"),Weather ? 100.*Weather->Rainfall() : 0.));
            Row(558,TEXT("Yacht speed"),FString::Printf(TEXT("%.1f kn"),Yacht.GetVelocity().Size2D()*.01*Sailing::KnotsPerMps));
            break;
        }
        case EApp::Recent:
            if (State.Recent.IsEmpty()) Text(Loc::String(TEXT("No recent apps")),22,350,316,16,Muted,false,true);
            for (int I=0; I<State.Recent.Num(); ++I)
            {
                const double Y=140.+I*110.;
                const int32 Id=int32(State.Recent[I]);
                Box(16,Y,328,98,White);
                Tile(Id,35,Y+19,60,60);
                Text(Loc::String(Titles[Id]),117,Y+31,204,18,Ink,true);
                Hit(AppButton(State.Recent[I]),16,Y,328,98);
            }
            break;
        default: break;
        }
    }
    const auto Tint=bHome ? White : Ink;
    Text(Time,24,10,89,11,Tint,true);
    Tile(12,276,11,15,15,Tint);
    Tile(14,295,11,17,17,Tint);
    Tile(13,316,8,22,22,Tint);
    Tile(10,61,773,25,25,Tint);
    Tile(9,170,776,20,20,Tint);
    Tile(11,274,771,28,28,Tint);
    Hit(TEXT("PhoneBack"),24,758,100,56);
    Hit(AppButton(EApp::Home),130,758,100,56);
    Hit(AppButton(EApp::Recent),238,758,100,56);
}
}

void ASailingTrialHUD::DrawPhone(const ASailingPlayerController& Player,const ASailingYachtPawn& Yacht,FVector2D Size)
{
    const float Lift=Yacht.PhoneLift();
    if (Lift<=0.f || !PhoneModel || !PhoneModel->GetRenderData()) return;
    const int32 Slot=PhoneModel->GetMaterialIndex(TEXT("screen"));
    if (!ensure(Slot!=INDEX_NONE)) return;
    if (!PhoneProjection || PhoneProjection->Size!=Size) PhoneProjection=MakeShared<FPhoneProjection>(Size);
    if (!PhoneDisplay)
    {
        PhoneDisplay=UKismetRenderingLibrary::CreateRenderTarget2D(this,Width*Density,Height*Density,RTF_RGBA8_SRGB);
        PhoneGlass=UMaterialInstanceDynamic::Create(PhoneModel->GetMaterial(Slot),this);
        PhoneGlass->SetTextureParameterValue(TEXT("Display"),PhoneDisplay);
    }
    // Redraw on navigation or keypad input. Poll live readings at 10 Hz and keep the
    // glass at the game's frame rate. HUD hit boxes are transient even on cached frames.
    auto& Model=*PhoneProjection;
    Model.Pose(*PhoneModel,Slot,Lift,Weather ? Weather->NightWeight() : 0.f);
    const bool bOpen=Player.GetPanel()==ESailingPanel::Phone;
    // Leave the last app on the glass until it passes below the frame.
    if (bOpen && (Model.NeedsRefresh(Player.Phone()) || (Lift==1.f && Model.Targets.IsEmpty())))
    {
        UCanvas* Surface=nullptr;
        FVector2D Pixels;
        FDrawToRenderTargetContext Context;
        UKismetRenderingLibrary::BeginDrawCanvasToRenderTarget(this,PhoneDisplay,Surface,Pixels,Context);
        if (!Surface) return;
        Model.Targets.Reset();
        Surface->Canvas->PushRelativeTransform(FScaleMatrix(FVector(Density,Density,1)));
        FPhonePainter{*Surface,PhoneAtlas,PhoneWallpaper,CargoArt,Model,Player,Yacht,*Yacht.Meridian()}.Draw();
        Surface->Canvas->PopTransform();
        UKismetRenderingLibrary::EndDrawCanvasToRenderTarget(this,Context);
        Model.Last=Player.Phone();
        Model.NextRefresh=FPlatformTime::Seconds()+.1;
    }
    const double Time=GetWorld()->GetTimeSeconds();
    const FVector2D Sway=Size.Y*Lift*FVector2D(.0013*FMath::Sin(Time*1.47),.0022*FMath::Sin(Time*2.17));
    if (Lift<1.f) Model.Targets.Reset();
    else if (bOpen)
        for (const auto& Target : Model.Targets)
            AddHitBox((Target.Position+Sway)*UIScale,Target.Extent*UIScale,Target.Id,true);

    FLinearColor Glint=FLinearColor::Black;
    if (Weather && Weather->DirectSunlight()>0.)
    {
        FVector Eye;
        FRotator View;
        Player.GetPlayerViewPoint(Eye,View);
        const FVector Sun=Weather->SunDirection();
        Glint=Highlight(View,Sun,Weather->DirectSunlight()*FMath::SmoothStep(.82f,1.f,Lift));
        if (Glint.B>0.f && (Yacht.Meridian()->UnderRoof(Eye) || GetWorld()->LineTraceTestByChannel(Eye,Eye+Sun*100000.,ECC_Visibility)))
            Glint.B=0.f;
    }
    PhoneGlass->SetVectorParameterValue(TEXT("Highlight"),Glint);
    DrawRect(FLinearColor(.004,.012,.028,.24*FMath::SmoothStep(0.f,1.f,Lift)),0,0,Size.X,Size.Y);
    Canvas->Canvas->PushRelativeTransform(FTranslationMatrix(FVector(Sway,0.)));
    if (!Model.Palm.TriangleList.IsEmpty()) Canvas->DrawItem(Model.Palm);
    if (!Model.Body.TriangleList.IsEmpty()) Canvas->DrawItem(Model.Body);
    Canvas->K2_DrawMaterialTriangle(PhoneGlass,Model.Screen);
    if (!Model.Fingers.TriangleList.IsEmpty()) Canvas->DrawItem(Model.Fingers);
    Canvas->Canvas->PopTransform();
}
