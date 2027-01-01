#include "Internationalization/Internationalization.h"
#include "SailingTrial.h"

#include "Engine/Canvas.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Kismet/KismetRenderingLibrary.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "StaticMeshResources.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/StaticMeshComponent.h"
#include "ProceduralMeshComponent.h"
#include "SailingCanvasText.h"
#include "SailingCollection.h"
#include "SailingMegaIsland.h"
#include "SailingPlayerController.h"
#include "SailingWeather.h"
#include "SailingHands.h"
#include "SailingPortState.h"
#include "SailingPortBalance.h"
#include "SailingPortMissions.h"
#include "SailingMissionGuide.h"
#include "SailingPhoneFinance.h"
#include "SailingPhonePhotos.h"
#include "SailingWallet.h"

namespace
{
using namespace Sailing::Phone;
namespace Loc=Sailing::Localization;
constexpr double Width=360., Height=814., Density=3.;
const FLinearColor White=FLinearColor::White;
const FLinearColor Ink(.014,.028,.064), Muted(.11,.16,.23), Blue(.018,.14,.63), Pale(.82,.89,1.);
const FLinearColor Pine(.005,.135,.11), Mint(.38,.98,.69), Rust(.49,.09,.04);
FString PhoneAmount(int64 Value)
{
    // The handset language can differ from the engine's active locale.
    return FText::AsNumber(Value,nullptr,FInternationalization::Get().GetCulture(Loc::ActiveLanguage().Code)).ToString();
}
FString Money(int64 Price)
{
    if (FCString::Strcmp(Loc::ActiveLanguage().Code,TEXT("ru"))==0)
    {
        const int64 Digit=Price%10, Pair=Price%100;
        const TCHAR* Unit=Pair>=11 && Pair<=14 ? TEXT("coins (many)") :
            Digit==1 ? TEXT("coin") : Digit>=2 && Digit<=4 ? TEXT("coins (few)") : TEXT("coins (many)");
        return PhoneAmount(Price)+TEXT(" ")+Loc::String(Unit);
    }
    return Loc::Format(TEXT("{0} coins"),{PhoneAmount(Price)});
}
FString SignedAmount(int64 Value)
{
    return (Value>0 ? TEXT("+") : TEXT(""))+PhoneAmount(Value);
}
const TCHAR* Titles[]={TEXT("Messages"),TEXT("Collection"),TEXT("Store"),TEXT("Map"),
    TEXT("Guide"),TEXT("Phone"),TEXT("Tasks"),TEXT("Weather"),TEXT("Camera"),TEXT("Gallery"),
    TEXT("Finance"),TEXT("Trading"),TEXT("Transport"),TEXT(""),TEXT("Recent apps")};
int32 AppIcon(EApp App) { return int32(App)+(App>=EApp::Camera ? 8 : 0); }
}

// Render the original static mesh and articulated grip in a separate perspective
// pass. Its depth buffer keeps the wrist clear of nearby scenery and resolves
// individual fingertips against the bezel, glass and keys.
struct FPhoneProjection
{
    struct FTarget { FName Id; FVector2D Position, Extent; };
    TArray<FTarget> Targets;
    Sailing::Hands::FSurface Hand;
    TWeakObjectPtr<UStaticMeshComponent> Body;
    TWeakObjectPtr<UProceduralMeshComponent> Grip;
    TWeakObjectPtr<USceneCaptureComponent2D> Camera;
    TStrongObjectPtr<UMaterialInstanceDynamic> Layer;
    UMaterialInstanceDynamic* Glass=nullptr;
    TArray<UMaterialInstanceDynamic*> Materials;
    FBox Display{ForceInit};
    FQuat Rotation=FQuat::Identity;
    FVector Center=FVector::ZeroVector;
    float Lift=-1.f;
    FVector2D Size,Sway=FVector2D::ZeroVector;
    bool Fullscreen=false;
    static constexpr double Aspect=1.6;
    double Focal=0.;
    double LastReach=-1.,LastFlex=0.;
    FVector2D LastTouch=FVector2D::ZeroVector;
    FState Last;
    double NextRefresh=0.;

    bool NeedsRefresh(const FState& Now) const
    {
        return FPlatformTime::Seconds()>=NextRefresh || Last.App!=Now.App || Last.Number!=Now.Number ||
            Last.bCalling!=Now.bCalling || Last.bLocalMap!=Now.bLocalMap || Last.Habitat!=Now.Habitat ||
            Last.MapZoom!=Now.MapZoom || Last.Focus!=Now.Focus || Last.Photo!=Now.Photo || Last.Page!=Now.Page || Last.Pending!=Now.Pending ||
            Last.FinancePage!=Now.FinancePage || Last.Practice.Choice!=Now.Practice.Choice ||
            Last.Practice.Active!=Now.Practice.Active ||
            Last.Feedback!=Now.Feedback || Last.Zoom!=Now.Zoom;
    }

    explicit FPhoneProjection(FVector2D Viewport) : Size(Viewport) {}

    ~FPhoneProjection()
    {
        if (Camera.IsValid()) Camera->DestroyComponent();
        if (Grip.IsValid()) Grip->DestroyComponent();
        if (Body.IsValid()) Body->DestroyComponent();
    }

    void Create(AHUD& Owner,float OutputHeight,UStaticMesh* Mesh,int32 Slot,UTextureRenderTarget2D* UI,
                UMaterialInterface* Finish,UMaterialInterface* Composite)
    {
        Owner.SetActorHiddenInGame(false);
        const auto& LOD=Mesh->GetRenderData()->LODResources[0];
        const auto& Verts=LOD.VertexBuffers.PositionVertexBuffer;
        const auto Ids=LOD.IndexBuffer.GetArrayView();
        for (const auto& Part : LOD.Sections)
            if (Part.MaterialIndex==Slot)
                for (uint32 I=0; I<Part.NumTriangles*3; ++I) Display+=FVector(Verts.VertexPosition(Ids[Part.FirstIndex+I]));
        auto* Lens=NewObject<USceneCaptureComponent2D>(&Owner);
        Camera=Lens;
        Lens->bCaptureEveryFrame=false;
        Lens->bCaptureOnMovement=false;
        Lens->PrimitiveRenderMode=ESceneCapturePrimitiveRenderMode::PRM_UseShowOnlyList;
        Lens->CaptureSource=ESceneCaptureSource::SCS_SceneColorHDR;
        Lens->ShowFlags.SetAtmosphere(false);
        Lens->ShowFlags.SetFog(false);
        Lens->ShowFlags.SetVolumetricFog(false);
        Lens->ShowFlags.SetLighting(false);
        Lens->ShowFlags.SetPostProcessing(false);
        Lens->ShowFlags.SetAntiAliasing(false);
        Lens->ShowFlags.SetDynamicShadows(false);
        Lens->SetWorldLocation({0.,0.,500000.});
        Lens->MaxViewDistanceOverride=180.f;
        const int32 H=FMath::Clamp(FMath::RoundToInt(OutputHeight*1.55),1300,2340);
        Lens->TextureTarget=UKismetRenderingLibrary::CreateRenderTarget2D(&Owner,FMath::RoundToInt(H*Aspect),H,RTF_RGBA16f,FLinearColor(0,0,0,1));
        Layer.Reset(UMaterialInstanceDynamic::Create(Composite,&Owner));
        Layer->SetTextureParameterValue(TEXT("Frame"),Lens->TextureTarget);
        Body=NewObject<UStaticMeshComponent>(&Owner);
        Grip=NewObject<UProceduralMeshComponent>(&Owner);
        Body->SetStaticMesh(Mesh);
        for (int32 I=0; I<Body->GetNumMaterials(); ++I)
        {
            auto* M=Body->CreateDynamicMaterialInstance(I,I==Slot ? Mesh->GetMaterial(I) : Finish);
            Materials.Add(M);
            if (I==Slot) { Glass=M; Glass->SetTextureParameterValue(TEXT("Display"),UI); }
            else
            {
                const auto Name=Mesh->GetStaticMaterials()[I].MaterialSlotName;
                M->SetScalarParameterValue(TEXT("Kind"),Name==TEXT("Plastic_Blue_16") ? 1.f :
                    Name==TEXT("Metal") || Name==TEXT("Iron_Metal") ? 3.f : 2.f);
            }
        }
        Hand.PhoneGrip();
        Hand.Apply(*Grip,0);
        auto* Skin=Grip->CreateDynamicMaterialInstance(0,Finish);
        Skin->SetScalarParameterValue(TEXT("Kind"),0.f);
        Materials.Add(Skin);
        for (UPrimitiveComponent* Part : {static_cast<UPrimitiveComponent*>(Body.Get()),static_cast<UPrimitiveComponent*>(Grip.Get())})
        {
            Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            Part->SetCastShadow(false);
            Part->SetVisibleInSceneCaptureOnly(true);
            Part->SetCanEverAffectNavigation(false);
            Part->RegisterComponent();
            Lens->ShowOnlyComponent(Part);
        }
        Lens->RegisterComponent();
    }

    FVector2D Project(FVector2D UV) const
    {
        if (Fullscreen) return UV*Size;
        const FVector Span=Display.GetSize();
        const FVector V=Center+Rotation.RotateVector({(UV.X-.5)*Span.X,0.,(.5-UV.Y)*Span.Z});
        return Size*.5+Sway+FVector2D(V.Y,-V.Z)*(Focal/V.X);
    }

    FVector2D Unproject(FVector2D XY,double Pad=0.) const
    {
        if (Fullscreen) return XY/Size;
        const auto D=XY-Size*.5-Sway;
        const FVector Ray=Rotation.UnrotateVector({Focal,D.X,-D.Y});
        const FVector Start=Rotation.UnrotateVector(-Center);
        const FVector V=Start+Ray*((Pad-Start.Y)/Ray.Y);
        return {.5+V.X/Display.GetSize().X,.5-V.Z/Display.GetSize().Z};
    }

    void Pose(float Progress,const FTouch& Touch,double Time)
    {
        Lift=Progress;
        const double Travel=1.-FMath::SmoothStep(.02,1.,double(Lift));
        const double Turn=1.-FMath::SmoothStep(.14,.93,double(Lift));
        const double Settle=FMath::Sin(UE_PI*FMath::SmoothStep(.62,1.,double(Lift)));
        const double Reach=Lift==1.f ? Touch.Pressure() : 0.;
        Focal=FMath::Min(Size.Y/21.8,Size.X/13.8)*44.;
        Camera->FOVAngle=FMath::RadiansToDegrees(2.*FMath::Atan(Aspect*Size.Y*.5/Focal));
        Rotation=FRotator(-Pitch-22.*Turn+1.6*Settle,-Yaw+14.*Turn,-5.+44.*Turn-2.7*Settle+.65*FMath::Sin(Time*1.4)).Quaternion()*
            FQuat(FVector::UpVector,UE_HALF_PI);
        Center=FVector(45.8+15.*Travel+.48*Reach,Travel*13.+1.2*FMath::Sin(UE_PI*Travel)+1.65*Lift,
            .80-Travel*24.-.28*Reach);
        Sway=Size.Y*Lift*FVector2D(.0013*FMath::Sin(Time*1.47),.0022*FMath::Sin(Time*2.17));
        const FVector Location=Camera->GetComponentLocation()+Center;
        Grip->SetWorldLocationAndRotation(Location,Rotation);
        Body->SetWorldLocationAndRotation(Location-Rotation.RotateVector(Display.GetCenter()),Rotation);
        const auto Aim=Touch.AimUV();
        // Brief, subtle grip adjustments between presses. Keep the resting
        // vertex buffer untouched for most frames.
        const double Phase=FMath::Fmod(Time,6.8);
        const double Flex=(1.-Reach)*FMath::Square(FMath::Sin(UE_PI*FMath::Min(1.,Phase/1.26)));
        if (LastReach==Reach && (!Reach || LastTouch==Aim) && Flex==LastFlex) return;
        LastFlex=Flex;
        LastReach=Reach;
        LastTouch=Aim;
        const auto UV=Unproject(Project(Aim),.83);
        const FVector Span=Display.GetSize();
        const FVector Contact((UV.X-.5)*Span.X,.83,(.5-UV.Y)*Span.Z);
        Hand.PhoneGrip(Contact,Reach,Flex);
        // Soften the contact between the fingers, wrist and the solid case.
        for (int32 I=0; I<Hand.Vertices.Num(); ++I)
        {
            const FVector V=Hand.Vertices[I];
            const double Gap=FMath::Max3(FMath::Abs(V.X)-3.72,FMath::Abs(V.Z)-8.08,FMath::Abs(V.Y+.39)-.41);
            double Light=.68+.32*FMath::SmoothStep(-.2,1.35,Gap);
            if (V.Y<0.) Light*=.76+.24*FMath::SmoothStep(0.,2.4,Gap);
            auto& C=Hand.Colors[I];
            C.R*=Light; C.G*=Light; C.B*=Light;
        }
        Hand.Apply(*Grip,0);
        const auto Bones=Sailing::Hands::PhoneThumb(Contact,Reach);
        Glass->SetVectorParameterValue(TEXT("Pad"),FLinearColor(.5+Bones.Pad.X/Span.X,.5-Bones.Pad.Z/Span.Z,Reach,1.));
        Glass->SetVectorParameterValue(TEXT("Joint"),FLinearColor(.5+Bones.Knuckle.X/Span.X,.5-Bones.Knuckle.Z/Span.Z,Bones.Slide/Span.X,1.));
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
        Model.Targets.Add({Id,FVector2D(X,Y),FVector2D(W,H)});
    }
    void Tile(int32 Id,double X,double Y,double W,double H,FLinearColor Tint=White) const
    {
        Surface.K2_DrawTexture(Atlas,{X,Y},{W,H},{(Id%4)*.25,(Id/4)/6.},{.25,1./6.},Tint);
    }
    void Box(double X,double Y,double W,double H,FLinearColor Tint,double R=16.) const
    {
        const double D=FMath::Min3(R*2.,W*.5,H*.5);
        const double U[]={0,.4,.6,1}, L[]={X,X+D,X+W-D,X+W}, T[]={Y,Y+D,Y+H-D,Y+H};
        for (int I=0; I<3; ++I) for (int J=0; J<3; ++J)
            Surface.K2_DrawTexture(Atlas,{L[I],T[J]},{L[I+1]-L[I],T[J+1]-T[J]},
                {(.02+.96*U[I])*.25,(2.02+.96*U[J])/6.},{.24*(U[I+1]-U[I]),.16*(U[J+1]-U[J])},Tint);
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
    void Home(const FString& Weather) const;
    void Finance(const FState& State) const;
    void Activity() const;
    void Investments(const FState& State) const;
    void Exchange(const FState& State) const;
    void Photography(const FState& State) const;
    void Focus(FName Name,bool Dark) const;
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

void FPhonePainter::Home(const FString& Weather) const
{
    Surface.K2_DrawTexture(Wallpaper,{0,0},{Width,Height},{0,0});
    const auto& Pier=Sailing::Islands::NearestPier(Sailing::Meridian::LocalXY(Yacht.WorldFocus()));
    Text(Loc::String(TEXT("Apps")),20,53,160,22,White,true);
    Tile(7,188,49,34,34);
    Text(Weather,229,46,111,14,White,true);
    Text(Loc::String(Pier.Name),229,72,111,11,FLinearColor(.54,.84,1.));
    for (int32 I=0; I<UE_ARRAY_COUNT(Grid); ++I)
    {
        const double X=72.+108.*(I%3), Y=145.+153.*(I/3);
        Tile(AppIcon(Grid[I]),X-37,Y,74,74);
        Text(Loc::String(Titles[int32(Grid[I])]),X-51,Y+81,102,14,White,true,true);
        Hit(AppButton(Grid[I]),X-51,Y-12,102,130);
    }
    Hit(AppButton(EApp::Weather),180,39,165,61);
}

void FPhonePainter::Focus(FName Name,bool Dark) const
{
    if (Name.IsNone()) return;
    for (const auto& Target : Model.Targets)
    {
        if (Target.Id!=Name) continue;
        const FVector2D At=Target.Position, Area=Target.Extent;
        const FLinearColor Highlight=Dark ? FLinearColor(.21,1.,.84) : FLinearColor(.01,.24,.89);
        Box(At.X,At.Y,Area.X,Area.Y,Highlight.CopyWithNewOpacity(.18f),12.);
        for (double I : {0.,1.}) for (double J : {0.,1.})
        {
            const FVector2D Corner=At+Area*FVector2D(I,J);
            Surface.K2_DrawLine(Corner,Corner+FVector2D(14.-I*28.,0),2.5,Highlight);
            Surface.K2_DrawLine(Corner,Corner+FVector2D(0,14.-J*28.),2.5,Highlight);
        }
    }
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
            const auto Job=City.PhoneTask(I,Player.Wallet());
            Text(City.PhoneContact(I),79,Y+9,147,15,Ink,true);
            Text(Job.bSent ? Loc::String(TEXT("Sent")) : SignedAmount(Job.Reward),226,Y+10,103,14,Pine,true,true);
            Text(Loc::String(Sailing::Cargo::Get(Job.Item).Name),79,Y+40,185,14,Muted);
            Text(FString::Printf(TEXT("%d / %d"),Job.Found,Job.Required),264,Y+40,65,14,Muted,true,true);
            if (!Job.bSent)
                Text(Loc::String(Job.Found==Job.Required ? TEXT("Ready · Select to send") : TEXT("Mark nearest"))+TEXT("   ›"),
                    79,Y+73,250,13,Blue,true);
        }
        else Paragraph(Rows[I],79,Y+18,250,13,4);
        Hit(FName(TEXT("PhoneAction"),I+1),15,Y,330,110);
    }
    const FString Note=App==EApp::Collection ? Player.CollectionHint() : Player.NoticeText();
    if (App==EApp::Collection)
    {
        using namespace Sailing::Collection;
        const uint32 Batch=City.PhoneAccount().SampleBatch, Journal=City.PhoneAccount().FieldJournal;
        const int32 Found=FPlatformMath::CountBits(Batch);
        Box(15,495,330,126,Pine);
        Text(Loc::String(TEXT("Pick up 3 different types")),29,504,242,14,White,true);
        Text(FString::Printf(TEXT("%d / 3"),Found),273,504,58,14,Mint,true,true);
        FString Items;
        for (const auto& Entry : Catalog())
            if (Batch&ItemBit(Entry.Item))
            {
                if (!Items.IsEmpty()) Items+=TEXT("  ·  ");
                Items+=Loc::String(Sailing::Cargo::Get(Entry.Item).Name);
            }
        Text(Found ? Items : Loc::String(TEXT("Any 3 types, even ones you know")),29,531,302,13,Mint);
        Text(Loc::Format(TEXT("Coast {0} · Reef {1} · Deep {2}"),{SampleCredit(CoastBatch,Journal),
            SampleCredit(ReefBatch,Journal),SampleCredit(DeepBatch,Journal)}),29,562,302,13,White,true);
        Text(Loc::Format(TEXT("Best rate · +1 influence · +{0}% per set"),{SetBonusPercent}),29,588,302,13,White);
    }
    if (!Note.IsEmpty())
    {
        Box(15,630,330,116,Pale);
        Paragraph(Note,30,642,300,13,4,Blue);
    }
}

void FPhonePainter::Tasks() const
{
    using namespace Sailing::Missions;
    using namespace Sailing::Balance;
    const auto& P=City.PhoneAccount();
    const auto& State=Player.Phone();
    const auto Card=[&](int32 Row,const FString& Name,const FString& Pay,const FString& Detail,
                        const FString& Action,FName Next=NAME_None)
    {
        const double Y=108.+Row*137.;
        const bool Hero=Row==0;
        Box(15,Y,330,130,Hero ? Pine : White);
        Text(Name,29,Y+8,218,16,Hero ? White : Ink,true);
        Text(Pay,249,Y+10,84,14,Hero ? Mint : Pine,true,true);
        Paragraph(Detail,29,Y+37,302,13,2,Hero ? White : Muted);
        if (Action.IsEmpty()) return;
        const double W=Next.IsNone() ? 302. : 195.;
        Box(29,Y+85,W,35,Hero ? Mint : Pale,12);
        Text(FString::FromInt(4+Row)+TEXT("  ·  ")+Action,39,Y+91,W-20,13,Hero ? Pine : Blue,true,true);
        Hit(FName(TEXT("PhoneAction"),Row+1),15,Y,Next.IsNone() ? 330. : 211.,130);
        if (!Next.IsNone())
        {
            Text(FString::FromInt(8+Row)+TEXT(" · ")+Loc::String(TEXT("Another ›")),230,Y+91,103,13,Hero ? White : Blue,true,true);
            Hit(Next,227,Y+77,118,53);
        }
    };
    const auto Distance=[](FVector2D FromM,FVector2D ToM)
    {
        return Loc::Format(TEXT("{0} m"),{FMath::RoundToInt(FVector2D::Distance(FromM,ToM))});
    };
    const FVector2D Here=FVector2D(Yacht.WorldFocus())*.01;
    const auto& Practice=State.Practice;
    const auto Trial=Practice.Available(P.LocalAwards);
    if (Trial==ETrial::None)
    {
        const auto Garage=Sailing::Meridian::OriginM+Sailing::Islands::FirstStop(EMeridianService::Garage).Pier();
        Card(0,Loc::String(TEXT("Harbour Ring")),SignedAmount(P.RoadBest>0. ? RaceFinish : RaceFirst),
            Instructions(Trial),Loc::String(TEXT("Mark garage"))+TEXT(" · ")+Distance(Here,Garage));
    }
    else
    {
        const bool Active=Practice.Active==Trial && Trial!=ETrial::Photo;
        const bool More=Practice.Available(P.LocalAwards|AwardBit(Trial))!=ETrial::None;
        const TCHAR* Action=Active ? TEXT("Stop trial") : Trial==ETrial::Photo ? TEXT("Open camera") : TEXT("Start here");
        Card(0,Title(Trial),SignedAmount(Reward(Trial)),Active ? Practice.Progress() : Instructions(Trial),
            Loc::String(Action),More ? FName(TEXT("NextTrial")) : NAME_None);
    }

    const bool Offered=P.Active==INDEX_NONE;
    const int32 Route=Offered ? P.Offer : P.Active;
    const auto& Stop=Sailing::Meridian::Outposts[Route];
    const bool InPort=AtHarbour(Yacht);
    const bool Claim=P.CanClaim() && InPort;
    const bool Return=P.Trip==EPortTrip::ObjectiveMet || P.CanClaim();
    const bool Load=!InPort && (Offered || (P.Trip==EPortTrip::Accepted && !P.bDepartingFromMarina));
    const auto Pay=DeliveryPay(Route,!(P.RareFinds&(1<<Route)),Offered || P.Trip==EPortTrip::Accepted ? 0. : P.Clock-P.DepartedAt);
    const TCHAR* Step=Claim ? TEXT("Cargo delivered. Collect payment here, without going ashore.") :
        Return ? TEXT("Sail within 58 m of any harbour pier. Claim here on arrival.") :
        Load ? TEXT("Sail within 58 m of the marked pier to load. Then follow the new mark.") :
        TEXT("Sail within 30 m of the mark. Slow to 4 knots, press E, then return to port.");
    FString Action=Loc::String(Claim ? TEXT("Collect payment") : Offered ? TEXT("Accept") : TEXT("Follow mark"));
    if (!Claim) Action+=TEXT(" · ")+Distance(FVector2D(Yacht.GetActorLocation())*.01,Load || Return ? NearestHarbourM(Yacht) : Stop.Position);
    Card(1,Loc::Format(TEXT("Delivery · {0}"),{Loc::String(Stop.Name)}),
        Claim ? SignedAmount(Pay) : Loc::Format(TEXT("Up to {0}"),{Pay}),Loc::String(Step),Action,
        Offered ? FName(TEXT("NextRoute")) : NAME_None);

    const int32 Chapter=P.SurveyChapter;
    if (Chapter<UE_ARRAY_COUNT(ExpeditionRewards))
    {
        const bool Sub=Chapter%2==1;
        const bool Locked=P.SurveyStage==0 && !(Sub ? P.bSubmersible : P.bDrone);
        const bool Submit=P.SurveyStage==2;
        const auto Detail=Locked ? Loc::Format(Sub ? TEXT("Fit a sub at Shipwright Cay · {0} coins · {1} influence") :
            TEXT("Fit a drone at Shipwright Cay · {0} coins · {1} influence"),
            {Sub ? SubPrice : DronePrice,Sub ? SubInfluence : DroneInfluence}) :
            Submit ? Loc::String(TEXT("Recording complete. Send it now from your phone.")) : SurveyDirections(Chapter);
        FString SurveyAction=Loc::String(Locked ? TEXT("Mark boatyard") : Submit ? TEXT("Submit report") :
            P.SurveyStage==0 ? TEXT("Start survey") : TEXT("Follow mark"));
        if (Locked)
            SurveyAction+=TEXT(" · ")+Distance(Here,Sailing::Meridian::OriginM+Sailing::Islands::FirstStop(EMeridianService::Yard).Pier());
        else if (const auto Site=City.ResearchLocation()) SurveyAction+=TEXT(" · ")+Distance(Here,*Site);
        Card(2,SurveyTitle(Chapter),SignedAmount(ExpeditionRewards[Chapter]),Detail,SurveyAction);
    }
    else Card(2,Loc::String(TEXT("Archipelago survey complete")),TEXT("4 / 4"),Loc::String(TEXT("All reports paid.")),{});

    const auto Cache=Loc::String(TEXT("Sunken cargo"));
    if (!P.bSonar)
    {
        int32 Best=0;
        for (const int32 Price : CacheRewards) Best=FMath::Max(Best,Price);
        Card(3,Cache,Loc::Format(TEXT("Up to {0}"),{Best}),
            Loc::Format(TEXT("Sonar reveals four yellow crates on the seabed. Buy it for {0} coins."),{SonarPrice}),Loc::String(TEXT("View sonar in Store")));
    }
    else if (const auto Site=NearestCache(Yacht); Site!=INDEX_NONE)
    {
        const auto Point=City.SurveyLocation(Site).GetValue()*.01;
        Card(3,Cache,SignedAmount(CacheRewards[Site]),
            Loc::Format(TEXT("{0} · Dive to {1} m. Press E beside the yellow crate."),{Loc::String(Sailing::Meridian::Outposts[Site].Name),FMath::RoundToInt(-Point.Z)}),
            Loc::String(TEXT("Mark crate"))+TEXT(" · ")+Distance(Here,FVector2D(Point)));
    }
    else if (P.Recovered==(1<<UE_ARRAY_COUNT(CacheRewards))-1)
        Card(3,Cache,TEXT("4 / 4"),Loc::String(TEXT("All four crates recovered.")),{});
    else Card(3,Cache,{},Loc::String(TEXT("Scanning the seabed…")),{});

    if (!State.Feedback.IsEmpty()) Paragraph(Loc::String(State.Feedback),24,654,312,13,2,Pine);
    Box(15,705,330,45,White);
    Text(Loc::String(TEXT("Orders · Mark missing items in Messages ›")),25,716,310,13,Blue,true,true);
    Hit(AppButton(EApp::Messages),15,705,330,45);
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
    Player.ChartView().DrawPhoneMap(Surface,{21,136},318.,FVector2D(Position)*.01,Player.Phone().MapZoom,
        FVector2D(Player.PlayerCameraManager->GetCameraRotation().Vector()));
    const FLinearColor Margin(.9,.937,.99);
    for (const FBox2D Rect : {FBox2D({0,0},{360,136}),FBox2D({0,454},{360,814}),
        FBox2D({0,136},{21,454}),FBox2D({339,136},{360,454})})
        Surface.K2_DrawTexture(nullptr,Rect.Min,Rect.GetSize(),{0,0},{1,1},Margin,BLEND_Opaque);
    Text(Loc::String(TEXT("Map")),21,58,212,24,Ink,true);
    Tile(9,280,393,48,48,White);
    Text(Player.Phone().bLocalMap ? TEXT("−") : TEXT("+"),280,393,48,27,Blue,true,true);
    Hit(TEXT("PhoneZoom"),21,136,318,318);
    const auto& Route=Player.ChartView();
    const auto Nearest=Loc::String(Pier.Name)+TEXT("  ·  ")+Loc::Format(TEXT("{0} m"),{FMath::RoundToInt((Pier.Pier()-Local).Size())});
    if (Route.HasWaypoint())
    {
        Box(16,472,328,107,White);
        Text(Route.WaypointCaption(),31,484,298,17,Ink,true);
        Text(Route.WaypointReadout(Yacht),31,527,298,18,Blue,true);
        Text(Loc::String(TEXT("Nearest pier"))+TEXT("  ·  ")+Nearest,21,597,318,13,Muted);
    }
    else
    {
        Text(Loc::String(TEXT("Nearest pier")),25,477,310,14,Muted);
        Text(Nearest,25,508,310,17,Ink,true);
    }
    Button(TEXT("ChartPage"),Loc::String(TEXT("Open chart"))+TEXT("  ·  Q"),656);
}

void FPhonePainter::Finance(const FState& State) const
{
    const auto& Wallet=Player.Wallet();
    const auto& P=City.PhoneAccount();
    if (State.FinancePage!=EFinancePage::Overview)
    {
        if (State.FinancePage==EFinancePage::Activity) Activity();
        else Investments(State);
        Box(16,682,328,56,Pine);
        Text(Loc::String(TEXT("Back to balance")),30,696,300,15,White,true,true);
        Hit(TEXT("FinanceOverview"),16,682,328,56);
        return;
    }

    Box(16,112,328,171,Pine,22);
    Text(Loc::String(TEXT("Available")),33,125,155,14,White,true);
    Text(Loc::String(TEXT("This session"))+TEXT("   ›"),191,125,139,14,Mint,true,true);
    Text(Money(Wallet.Balance()),31,150,297,27,White,true);
    Text(Loc::String(TEXT("Income")),33,209,141,13,White);
    Text(Loc::String(TEXT("Expenses")),191,209,138,13,White);
    Text(SignedAmount(Wallet.Income()),33,232,140,18,Mint,true);
    Text(SignedAmount(-Wallet.Expenses()),191,232,138,18,FLinearColor(1.,.68,.51),true);
    Hit(TEXT("FinanceActivity"),16,112,328,171);

    const FFinancePlan Plan(City,Wallet);
    Box(16,297,328,230,White,21);
    Text(Loc::String(Plan.Requirement ? Plan.Requirement : TEXT("Savings goal")),33,313,173,14,Muted,true);
    if (!Plan.Id.IsNone())
    {
        if (!Plan.Next.IsNone())
        {
            for (int32 I=0; I<2; ++I)
            {
                const double X=217+58*I;
                Box(X,306,52,44,Pale,14);
                Text(I ? TEXT("›") : TEXT("‹"),X,305,52,24,Blue,true,true);
                Hit(I ? TEXT("NextGoal") : TEXT("PreviousGoal"),X,304,52,48);
            }
        }
        const auto& Offer=Plan.Goal;
        const FString Name=Loc::String(Offer.Label);
        const int64 Shortfall=FMath::Max<int64>(0,Offer.Price-Wallet.Balance());
        const int32 Influence=Offer.Influence-P.Influence;
        const double Fraction=1.-double(Shortfall)/Offer.Price;
        Text(Offer.bUpgrade ? Loc::Format(TEXT("{0} engine"),{Name}) : Name,33,356,197,17,Ink,true);
        Text(PhoneAmount(Offer.Price),236,356,92,17,Pine,true,true);
        Box(33,396,294,9,Pale,4);
        if (Fraction>0.) Box(33,396,294*Fraction,9,FLinearColor(.012,.43,.27),4);
        const auto Need=Shortfall ? Loc::Format(TEXT("{0} to go"),{Money(Shortfall)}) : Loc::String(TEXT("Fully funded"));
        Text(Need,33,414,Influence>0 ? 170 : 294,14,Shortfall ? Muted : Pine,true);
        if (Influence>0) Text(Loc::Format(TEXT("Need {0} influence"),{Influence}),208,414,120,14,Rust,true,true);
        const auto Destination=Plan.Destination==EApp::Map ? Loc::Format(TEXT("Pin {0} · {1}"),
            {Loc::String(Sailing::Islands::ServiceTitle(Plan.Service)),Loc::String(Sailing::Islands::FirstStop(Plan.Service).Name)}) :
            Loc::String(Plan.Destination==EApp::Finance ? TEXT("Investments") : Titles[int32(Plan.Destination)]);
        Box(30,455,300,57,Pine);
        Text(Destination+TEXT("   ›"),39,469,282,15,White,true,true);
        Hit(TEXT("OpenGoal"),30,455,300,57);
    }
    else
    {
        Text(Loc::String(TEXT("All goals reached")),32,371,296,19,Pine,true,true);
        Text(Loc::String(TEXT("More upgrades at the harbour")),32,417,296,14,Muted,false,true);
    }

    const auto Link=[&](FName Id,EApp App,double Y,const TCHAR* Caption,const FString& Detail)
    {
        Box(16,Y,328,88,White,18);
        Tile(AppIcon(App),31,Y+19,50,50);
        Text(Loc::String(Caption),96,Y+12,206,16,Ink,true);
        Text(Detail,96,Y+47,206,13,Pine,true);
        Text(TEXT("›"),302,Y+19,26,24,Muted,true,true);
        Hit(Id,16,Y,328,88);
    };
    const auto Trial=State.Practice.Available(P.LocalAwards);
    if (P.CanClaim() && Sailing::Missions::AtHarbour(Yacht))
    {
        const auto Pay=Sailing::Balance::DeliveryPay(P.Active,!(P.RareFinds&(1<<P.Active)),P.Clock-P.DepartedAt);
        Link(TEXT("ClaimDelivery"),EApp::Tasks,541,TEXT("Collect payment"),TEXT("+")+Money(Pay));
    }
    else if (P.SurveyStage==2)
        Link(TEXT("ClaimReport"),EApp::Tasks,541,TEXT("Submit report"),TEXT("+")+Money(Sailing::Balance::ExpeditionRewards[P.SurveyChapter]));
    else if (Plan.ReadyCredits)
        Link(TEXT("ReadyOrders"),EApp::Messages,541,TEXT("Ready to send"),TEXT("+")+Money(Plan.ReadyCredits));
    else if (Plan.Id==TEXT("Megayacht") && P.SurveyChapter<UE_ARRAY_COUNT(Sailing::Balance::ExpeditionRewards))
        Link(TEXT("ClaimReport"),EApp::Tasks,541,TEXT("Survey discount"),
            Loc::Format(TEXT("−{0} per chapter"),{Sailing::Balance::ChapterDiscount}));
    else if (Trial!=Sailing::Missions::ETrial::None)
        Link(TEXT("OpenTrial"),EApp::Tasks,541,TEXT("Try a mission here"),
            Sailing::Missions::Title(Trial)+TEXT("  ·  ")+SignedAmount(Sailing::Missions::Reward(Trial)));
    else
    {
        using namespace Sailing::Collection;
        const int32 Minimum=Count(P.SampleBatch,EHabitat::Deep) ? DeepBatch :
            Count(P.SampleBatch,EHabitat::Reef) ? ReefBatch : CoastBatch;
        Link(AppButton(EApp::Collection),EApp::Collection,541,TEXT("Collect a trio"),
            Loc::Format(TEXT("{0}/3 types · from {1} coins"),{int32(FPlatformMath::CountBits(P.SampleBatch)),
                SampleCredit(Minimum,P.FieldJournal)}));
    }
    const int32 Passive=Sailing::Balance::PassiveIncome(P);
    Link(TEXT("Investments"),EApp::Finance,642,TEXT("Investments"),Passive ?
        Loc::Format(TEXT("+{0} per {1} min"),{Passive,Sailing::Balance::PayoutSeconds/60}) :
        Loc::Format(TEXT("Influence · {0}"),{P.Influence}));
}

void FPhonePainter::Activity() const
{
    const auto& Wallet=Player.Wallet();
    const int64 Change=Wallet.Income()-Wallet.Expenses();
    Box(16,112,328,71,Pine);
    Text(Loc::String(TEXT("Session total")),33,134,158,15,White,true);
    Text(SignedAmount(Change),194,128,134,21,White,true,true);
    const auto Group=[&](double Y,double H,const TCHAR* Label,int64 Total)
    {
        Box(16,Y,328,H,White,19);
        Text(Loc::String(Label),33,Y+12,158,17,Ink,true);
        Text(SignedAmount(Total),206,Y+12,122,17,Total<0 ? Rust : Pine,true,true);
    };
    const auto Row=[&](double Y,const TCHAR* Label,ESailingFlow Flow,int32 Sign)
    {
        const int64 Amount=Wallet.Total(Flow)*Sign;
        Text(Loc::String(Label),33,Y,190,14,Muted);
        Text(SignedAmount(Amount),228,Y,100,14,Amount==0 ? Muted : Amount<0 ? Rust : Pine,true,true);
    };
    Group(196,257,TEXT("Income"),Wallet.Income());
    Row(251,TEXT("Finds & collections"),ESailingFlow::Finds,1);
    Row(291,TEXT("Orders & reports"),ESailingFlow::Orders,1);
    Row(331,TEXT("Sales"),ESailingFlow::Sales,1);
    Row(371,TEXT("Missions & races"),ESailingFlow::Port,1);
    Row(411,TEXT("Passive income"),ESailingFlow::Passive,1);
    Group(466,197,TEXT("Expenses"),-Wallet.Expenses());
    Row(526,TEXT("Vehicles & gear"),ESailingFlow::Assets,-1);
    Row(572,TEXT("Investments & crews"),ESailingFlow::Business,-1);
    Row(618,TEXT("Travel, supplies & lots"),ESailingFlow::Supplies,-1);
}

void FPhonePainter::Investments(const FState& State) const
{
    using namespace Sailing::Balance;
    const auto& P=City.PhoneAccount();
    Box(16,112,328,143,Pine,21);
    Text(Loc::String(TEXT("Passive income")),33,122,145,14,White,true);
    Text(Loc::Format(TEXT("+{0} per {1} min"),{PassiveIncome(P),PayoutSeconds/60}),32,151,295,19,Mint,true);
    if (PassiveIncome(P))
    {
        const auto Seconds=FMath::CeilToInt(NextPaymentIn(P));
        Text(Loc::Format(TEXT("Next in {0}"),{FString::Printf(TEXT("%d:%02d"),Seconds/60,Seconds%60)}),184,124,145,13,Mint,true,true);
    }
    Text(Loc::Format(TEXT("Shares · {0}%    Influence · {1}"),{P.CompanyShares*25,P.Influence}),33,205,294,14,White,true);
    for (int32 I=0; I<3; ++I)
    {
        const auto Deal=EDeal(int32(EDeal::Stake)+I);
        const auto Offer=City.PhoneOffer(Deal);
        const double Y=269+I*111;
        Box(16,Y,328,102,White);
        Text(Loc::String(Offer.Label),31,Y+11,205,15,Ink,true);
        Text(Offer.bSold ? Loc::String(TEXT("Owned")) : PhoneAmount(Offer.Price),241,Y+11,87,15,Pine,true,true);
        int32 Rate=ResortIncome;
        if (Deal==EDeal::Stake)
        {
            Rate=0;
            if (Offer.bSold) for (int32 Payment : StakeIncome) Rate+=Payment;
            else Rate=StakeIncome[P.CompanyShares];
        }
        Text(Deal==EDeal::Penthouse ? Loc::String(TEXT("Private access · no income")) :
             Loc::Format(TEXT("+{0} per {1} min"),{Rate,PayoutSeconds/60}),31,Y+42,296,14,Muted);
        if (!Offer.bSold)
        {
            const bool Locked=P.Influence<Offer.Influence;
            Text(Loc::Format(TEXT("Influence · {0} / {1}"),{P.Influence,Offer.Influence}),31,Y+70,179,13,Locked ? Rust : Muted);
            Text(Loc::String(TEXT("Purchase"))+TEXT("   ›"),215,Y+68,111,14,Blue,true,true);
            Hit(DealButton(Deal),16,Y,328,102);
        }
    }
    if (!State.Feedback.IsEmpty())
        Paragraph(Loc::String(State.Feedback),24,612,312,13,2,Pine);
    else if (!P.bPenthouse)
        Paragraph(Loc::Format(TEXT("Penthouse · Save {0} per research project and {1} for owning the resort. Applied · {2}"),
            {ProjectDiscount,ResortDiscount,PenthousePrice-HomeQuote(P)}),24,612,312,13,3,Muted);
    else Text(Loc::String(TEXT("Earn influence from trios, orders and voyages")),22,624,316,13,Muted,false,true);
}

void FPhonePainter::Exchange(const FState& State) const
{
    const bool bBank=State.App==EApp::Finance, bNight=State.App==EApp::Market;
    const auto Primary=bNight ? White : Ink, Secondary=bNight ? FLinearColor(.53,.69,.66) : Muted;
    const auto Accent=bNight ? FLinearColor(.34,1.,.15) : bBank ? Pine : Blue;
    const auto Paper=bNight ? FLinearColor(.025,.053,.049) : White;
    const auto Action=[&](FName Name,const FString& Title,double X,double Y,double W,const FLinearColor& Color)
    {
        Box(X,Y,W,58,Color,16);
        Text(Title,X+8,Y+15,W-16,15,Color==Paper ? Primary : bNight ? Ink : White,true,true);
        Hit(Name,X,Y,W,58);
    };
    const auto OfferRow=[&](EDeal Deal,double Y)
    {
        const auto Offer=City.PhoneOffer(Deal);
        Box(16,Y,328,94,Paper,17);
        Text(Loc::String(Offer.Label),31,Y+13,293,16,Primary,true);
        const auto Sub=Offer.Influence ? Loc::Format(TEXT("Influence · {0}"),{Offer.Influence}) :
            Offer.bUpgrade ? Loc::String(TEXT("Engine · +15%")) : Loc::String(TEXT("Purchase"));
        Text(Sub,31,Y+54,145,13,Secondary);
        Text(Offer.bSold ? Loc::String(TEXT("Owned")) : Money(Offer.Price),177,Y+52,151,14,Accent,true,true);
        if (!Offer.bSold) Hit(DealButton(Deal),16,Y,328,94);
    };
    if (State.Pending!=EDeal::None)
    {
        const auto Deal=State.Pending;
        const auto Offer=City.PhoneOffer(Deal);
        Box(16,144,328,334,Paper,25);
        Tile(AppIcon(State.App),146,172,68,68);
        Text(Loc::String(Offer.Label),30,255,300,18,Primary,true,true);
        Text(Money(Offer.Price),29,301,302,28,Accent,true,true);
        const bool Locked=bBank && City.PhoneAccount().Influence<Offer.Influence;
        const int64 Shortfall=Offer.Price-Player.Coins();
        if (Locked)
            Text(Loc::Format(TEXT("Influence · {0} / {1}"),{City.PhoneAccount().Influence,Offer.Influence}),30,392,300,15,Rust,true,true);
        else if (bBank && Shortfall>0)
            Text(Loc::Format(TEXT("{0} to go"),{Money(Shortfall)}),30,392,300,15,Rust,true,true);
        else
            Text(Loc::String(Offer.bUpgrade ? TEXT("Engine · +15%") : TEXT("Confirm purchase")),30,392,300,15,Secondary,false,true);
        if (!bBank || (!Locked && Shortfall<=0))
            Action(TEXT("Confirm"),Loc::String(TEXT("Confirm")),24,530,312,Accent);
        Action(TEXT("Cancel"),Loc::String(TEXT("Cancel")),24,603,312,Paper);
        return;
    }
    if (bBank) { Finance(State); return; }
    if (bNight)
    {
        const auto Offer=City.PhoneOffer(EDeal::Tank);
        Text(TEXT("DEEP  //  NET"),23,113,315,14,Accent,true);
        Box(16,158,328,313,Paper,21);
        Tile(21,88,164,184,184);
        Text(Loc::String(Offer.Label),21,354,318,20,Primary,true,true);
        Text(Loc::String(TEXT("+50% air at every depth")),21,404,318,15,Accent,true,true);
        if (!Offer.bSold)
            Action(DealButton(EDeal::Tank),Loc::String(TEXT("Purchase"))+TEXT("   ·   ")+Money(Offer.Price),16,497,328,Accent);
        else Text(Loc::String(TEXT("Tank fitted · 50% more air")),16,510,328,16,Accent,true,true);
        Action(AppButton(EApp::Store),Loc::String(TEXT("Port store")),16,584,328,Paper);
    }
    else
    {
        Box(16,115,328,110,FLinearColor(.05,.13,.29),20);
        Tile(20,30,137,64,64);
        Text(Loc::String(TEXT("Garage & shipyard")),106,135,222,17,White,true);
        Text(Loc::String(TEXT("Buy or tune an engine")),106,176,222,13,Pale);
        for (int32 I=0; I<4; ++I) OfferRow(EDeal(int32(EDeal::Car)+I),244+I*106);
    }
    if (!State.Feedback.IsEmpty())
        Paragraph(Loc::String(State.Feedback),21,688,320,13,2,Accent);
}

void FPhonePainter::Photography(const FState& State) const
{
    const auto* Photos=Player.Photos();
    if (!Photos) return;
    const auto Count=Photos->Count();
    {
        const bool Single=State.Photo!=INDEX_NONE;
        if (!Count) Text(Loc::String(TEXT("No photos yet")),22,333,316,18,White,true,true);
        const int32 Start=Single ? State.Photo : State.Page*FPhonePhotos::PageSize;
        for (int32 I=0; I<(Single ? 1 : FPhonePhotos::PageSize) && Start+I<Count; ++I)
        {
            const FVector2D At=Single ? FVector2D(0,116) : FVector2D(17+166*(I%2),119+166*(I/2));
            const FVector2D Area=Single ? FVector2D(360,480) : FVector2D(159,159);
            if (auto* Photo=Photos->Image(Start+I))
            {
                const double Ratio=double(Photo->GetSizeX())/Photo->GetSizeY();
                const FVector2D Fit=FVector2D(Ratio,1.)*FMath::Min(Area.X/Ratio,Area.Y);
                const FVector2D Crop(FMath::Min(1.,1./Ratio),FMath::Min(1.,Ratio));
                Surface.K2_DrawTexture(Photo,Single ? At+(Area-Fit)*.5 : At,Single ? Fit : Area,
                    Single ? FVector2D(0,0) : (FVector2D(1.)-Crop)*.5,Single ? FVector2D(1.) : Crop,White,BLEND_Opaque);
            }
            else Text(Loc::String(TEXT("Unavailable")),At.X,At.Y+55,Area.X,11,Pale,false,true);
            Hit(Single ? FName(TEXT("PhotoClose")) : FName(TEXT("Photo"),Start+I+1),At.X,At.Y,Area.X,Area.Y);
        }
        const int32 Current=Single ? State.Photo : State.Page;
        const int32 Total=Single ? Count : Photos->Pages();
        if (Count) Text(FString::Printf(TEXT("%d / %d"),Current+1,Total),110,630,140,14,Pale,true,true);
        for (int32 I=0; I<2; ++I)
        {
            if (I ? Current>=Total-1 : Current==0) continue;
            const double X=I ? 242 : 16;
            Box(X,661,102,58,FLinearColor(.055,.108,.19),20);
            Text(I ? TEXT("›") : TEXT("‹"),X,662,102,28,White,false,true);
            Hit(I ? TEXT("Next") : TEXT("Previous"),X,661,102,58);
        }
        Tile(16,150,664,60,60);
        Hit(AppButton(EApp::Camera),136,655,88,78);
    }
}

void FPhonePainter::Draw() const
{
    const auto& State=Player.Phone();
    const auto App=State.App;
    const bool bHome=App==EApp::Home;
    const bool bDark=bHome || App==EApp::Market || App==EApp::Camera || App==EApp::Gallery;
    const auto* Weather=Player.WorldWeather();
    const FString Sky=Weather ? Loc::String(Weather->ConditionName()) : FString();
    const FString Time=FDateTime::Now().ToString(TEXT("%H:%M"));
    if (bHome) Home(Sky);
    else
    {
        Surface.K2_DrawTexture(nullptr,{0,0},{Width,Height},{0,0},{1,1},bDark ? FLinearColor(.005,.011,.022) : FLinearColor(.9,.937,.99),BLEND_Opaque);
        const auto Title=App!=EApp::Finance || State.FinancePage==EFinancePage::Overview ? Titles[int32(App)] :
            State.FinancePage==EFinancePage::Activity ? TEXT("This session") : TEXT("Investments");
        Text(Loc::String(Title),21,58,212,24,bDark ? White : Ink,true);
        if (App<=EApp::Store || App==EApp::Tasks || App==EApp::Market || App==EApp::Transport ||
            (App==EApp::Finance && State.FinancePage!=EFinancePage::Overview))
            Text(Money(Player.Coins()),238,72,101,13,bDark ? White : Blue,true,true);
        switch (App)
        {
        case EApp::Messages: case EApp::Collection: case EApp::Store: Lists(App); break;
        case EApp::Tasks: Tasks(); break;
        case EApp::Map: Chart(); break;
        case EApp::Dialler: Dialler(); break;
        case EApp::Guide: Guide(); break;
        case EApp::Finance: case EApp::Market: case EApp::Transport: Exchange(State); break;
        case EApp::Camera: break;
        case EApp::Gallery: Photography(State); break;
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
                Tile(AppIcon(State.Recent[I]),35,Y+19,60,60);
                Text(Loc::String(Titles[Id]),117,Y+31,204,18,Ink,true);
                Hit(AppButton(State.Recent[I]),16,Y,328,98);
            }
            break;
        default: break;
        }
    }
    const auto Tint=bDark ? White : Ink;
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
    Focus(State.Focus,bDark);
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
    }
    auto& Model=*PhoneProjection;
    const auto& State=Player.Phone();
    const bool bOpen=Player.GetPanel()==ESailingPanel::Phone;
    const bool Previous=Model.Fullscreen;
    Model.Fullscreen=bOpen && State.App==EApp::Camera;
    Model.Lift=Lift;
    if (Model.Fullscreen)
    {
        Model.Targets.Reset();
        const auto Line=[&](FVector2D A,FVector2D B,float Thickness,float Opacity)
        { DrawLine(A.X,A.Y,B.X,B.Y,FLinearColor(1,1,1,Opacity),Thickness); };
        for (double I : {1.,2.})
        {
            Line({Size.X*I/3,0},{Size.X*I/3,Size.Y},1,.26);
            Line({0,Size.Y*I/3},{Size.X,Size.Y*I/3},1,.26);
        }
        for (double X : {-1.,1.}) for (double Y : {-1.,1.})
        {
            const FVector2D P=Size*.5+FVector2D(38.*X,29.*Y);
            Line(P,P-FVector2D(12.*X,0.),2,.87);
            Line(P,P-FVector2D(0.,12.*Y),2,.87);
        }
        const auto Label=[&](const FString& Text,FVector2D Mid,int32 FontSize)
        {
            const auto Glyphs=Sailing::ShapeCanvasText(Text,Loc::Font(TEXT("Bold"),FontSize));
            FCanvasShapedTextItem Item({Mid.X-Glyphs->GetMeasuredWidth()*.5,Mid.Y-FontSize*.85},Glyphs,White);
            Item.EnableShadow(FLinearColor::Black,FVector2D(1.,1.));
            Canvas->DrawItem(Item);
        };
        const auto Circle=[&](FVector2D Mid,double Radius,FLinearColor Tint)
        {
            Canvas->K2_DrawTexture(PhoneAtlas,Mid-FVector2D(Radius),FVector2D(2.*Radius),{.25,2./6.},{.25,1./6.},Tint);
        };
        const auto Control=[&](FName Name,FVector2D Mid,double Radius)
        {
            const bool Captioned=Name==AppButton(EApp::Gallery) || Name==TEXT("Shutter");
            const auto Area=Captioned ? FVector2D(132.,120.) : FVector2D(Radius*2.+12.);
            const auto P=Mid-Area*.5+FVector2D(0.,Captioned ? 15. : 0.);
            if (State.Focus==Name) Circle(Mid,Radius+5.,FLinearColor(.07,.96,.78));
            Circle(Mid,Radius,FLinearColor(.005,.01,.017,.78));
            Model.Targets.Add({Name,P,Area});
        };
        const double X=Size.X*.5, Y=Size.Y-92.;
        const FVector2D Release(X,Y),Album(X-146.,Y),Zoom(X+146.,Y),Back(65.,65.);
        Control(TEXT("Shutter"),Release,44.);
        Circle(Release,42.,White);
        Circle(Release,38.,Ink);
        Circle(Release,34.,White);
        Control(AppButton(EApp::Gallery),Album,32.);
        Canvas->K2_DrawTexture(PhoneAtlas,Album-FVector2D(21.),{42.,42.},{.25,4./6.},{.25,1./6.});
        Label(Loc::String(TEXT("Gallery")),Album+FVector2D(0.,58.),14);
        Label(Loc::String(TEXT("Photo · Space")),Release+FVector2D(0.,63.),14);
        Control(TEXT("LensZoom"),Zoom,32.);
        Label(FString::Printf(TEXT("%.2g×"),State.Zoom),Zoom,18);
        Control(TEXT("PhoneBack"),Back,28.);
        Line(Back-FVector2D(12,0),Back+FVector2D(12,0),2.6,1);
        for (double Sign : {-1.,1.}) Line(Back-FVector2D(12,0),Back+FVector2D(-1.,10.*Sign),2.6,1);
        Label(Loc::String(State.Feedback.IsEmpty() ? TEXT("WASD · Aim     +/− · Zoom") : *State.Feedback),{X,64.},16);
        return;
    }
    if (!Model.Camera.IsValid()) Model.Create(*this,Canvas->ClipY,PhoneModel,Slot,PhoneDisplay,PhoneFinish,PhoneLayer);
    Model.Pose(Lift,Player.PhoneTouch(),GetWorld()->GetTimeSeconds());
    if (bOpen && (Previous || Model.NeedsRefresh(State) || (Lift==1.f && Model.Targets.IsEmpty())))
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
        Model.Last=State;
        Model.NextRefresh=FPlatformTime::Seconds()+.1;
    }
    if (Lift<1.f) Model.Targets.Reset();
    FVector Eye;
    FRotator View;
    Player.GetPlayerViewPoint(Eye,View);
    const FVector Sun=Weather ? Weather->SunDirection() : FVector::UpVector;
    const FVector Local=View.UnrotateVector(Sun);
    float Direct=Weather ? Weather->DirectSunlight() : 0.f;
    if (Direct>0.f && (Yacht.Meridian()->UnderRoof(Eye) ||
        GetWorld()->LineTraceTestByChannel(Eye,Eye+Sun*100000.,ECC_Visibility))) Direct=0.f;
    const float Ambient=Weather ? 1.f-.78f*Weather->NightWeight() : 1.f;
    for (auto* Material : Model.Materials)
    {
        Material->SetVectorParameterValue(TEXT("Beam"),FLinearColor(Local.X,Local.Y,Local.Z));
        Material->SetVectorParameterValue(TEXT("Sky"),FLinearColor(Ambient,Direct,0.f));
    }
    Model.Glass->SetVectorParameterValue(TEXT("Highlight"),Highlight(View,Sun,Direct*FMath::SmoothStep(.82f,1.f,Lift)));
    Model.Camera->CaptureScene();
    DrawRect(FLinearColor(.004,.012,.028,.16*FMath::SmoothStep(0.f,1.f,Lift)),0,0,Size.X,Size.Y);
    Canvas->K2_DrawMaterial(Model.Layer.Get(),FVector2D((Size.X-Size.Y*Model.Aspect)*.5,-Size.Y*.004)+Model.Sway,FVector2D(Size.Y*Model.Aspect,Size.Y*1.008),{0,0},{1,1});
}

bool ASailingTrialHUD::PhoneTarget(FName Name,FVector2D& UV) const
{
    if (!PhoneProjection) return false;
    const auto& M=*PhoneProjection;
    for (const auto& T : M.Targets)
        if (T.Id==Name)
        {
            UV=(T.Position+T.Extent*.5)/(M.Fullscreen ? M.Size : FVector2D(Width,Height));
            return true;
        }
    return false;
}

FName ASailingTrialHUD::NavigatePhone(FName From,FVector2D Direction) const
{
    if (!PhoneProjection || PhoneProjection->Targets.IsEmpty()) return NAME_None;
    const auto& Targets=PhoneProjection->Targets;
    const int32 Current=Targets.IndexOfByPredicate([From](const auto& T){return T.Id==From;});
    if (Current==INDEX_NONE) return Targets[0].Id;
    if (Direction.IsZero()) return From;
    const auto& A=Targets[Current];
    FName Best=From;
    double Score=DBL_MAX;
    for (const auto& T : Targets)
    {
        const auto Delta=T.Position-A.Position+(T.Extent-A.Extent)*.5;
        const double Along=Delta|Direction;
        if (Along<1.) continue;
        const double Side=FMath::Abs(Delta^Direction);
        const double Cost=Along+Side+Side*Side/Along;
        if (Cost<Score) { Best=T.Id; Score=Cost; }
    }
    return Best;
}
