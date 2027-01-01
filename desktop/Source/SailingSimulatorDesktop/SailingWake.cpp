#include "SailingWake.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/Texture2D.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "SailingExplorer.h"
#include "SailingJetSki.h"
#include "SailingSpray.h"
#include "SailingTrial.h"

ASailingWake::ASailingWake()
{
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.TickGroup = TG_PostPhysics;
}

void ASailingWake::BeginPlay()
{
    Super::BeginPlay();
    Sea = Cast<ASailingSea>(UGameplayStatics::GetActorOfClass(this,ASailingSea::StaticClass()));
    constexpr auto Size = Sailing::FFoamField::Size;
    TArray64<uint8> Empty;
    Empty.SetNumZeroed(Size*Size*4);
    for (auto& Map : Maps)
    {
        Map = UTexture2D::CreateTransient(Size,Size,PF_B8G8R8A8,NAME_None,Empty);
        Map->SRGB=false;
        Map->Filter=TF_Bilinear;
        Map->AddressX=Map->AddressY=TA_Wrap;
        Map->NeverStream=true;
        Map->UpdateResource();
    }
}

void ASailingWake::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    const auto* Yacht = Cast<ASailingYachtPawn>(UGameplayStatics::GetPlayerPawn(this,0));
    UMaterialInstanceDynamic* Water = Sea ? Sea->SurfaceMaterial() : nullptr;
    if (!Water || !Yacht) return;
    if (BoundWater.Get()!=Water)
    {
        Water->SetTextureParameterValue(TEXT("WakeFieldA"),Maps[0]);
        Water->SetTextureParameterValue(TEXT("WakeFieldB"),Maps[1]);
        BoundWater=Water;
    }
    ASailingJetSki* Ski = Yacht->Explorer().MountedJetSki();
    const bool bMounted=Ski!=nullptr;
    const auto Frame=Yacht->SeaFrame();
    const float Now = Frame.TimeS;
    const FVector2D Drift=.018*FVector2D(Sailing::TrueWind(Now,Frame.Scale));
    const bool bTravel = TravelSerial != Yacht->TravelSequence();
    if (bTravel) { Field = {}; LastRide.Reset(); TravelSerial = Yacht->TravelSequence(); }
    // Let the last wash drain beside a dismounted swimmer or deck observer.
    // Returning to the yacht helm or travelling resets the field immediately.
    if (bMounted)
    {
        if (LastRide.Get()!=Ski) Field={};
        LastRide=Ski;
        LastRideTime=Now;
    }
    else if (Yacht->Explorer().Away() && Now>=LastRideTime && Now-LastRideTime<Sailing::FFoamField::PoweredLifetime)
        Ski=LastRide.Get();
    else LastRide.Reset();
    TOptional<FVector2D> ObserverM;
    if (!bMounted && Yacht->Explorer().Away())
        ObserverM=FVector2D(Yacht->Explorer().GetComponentLocation())*.01;
    bool Reset;
    if (Ski)
    {
        const auto& Drive = Ski->Drive();
        const float Speed = Drive.SurgeMps();
        const auto Sheet=bMounted ? Sailing::ChineSpray(Drive) : FVector2f::ZeroVector;
        const float Wet=Drive.IntakeWet;
        Reset = Field.Record({FVector2D(Ski->GetActorLocation())*.01,Drive.Bow(),Speed,Speed,float(Drive.Jet),true,
            Sheet.X,Sheet.Y,{Wet,Wet},Sailing::JetDeflection(Drive),Ski->WaterlineSizeM(),Drift,float(Drive.HullWet)},Now,ObserverM);
    }
    else
    {
        const FVector2D Bow(Yacht->GetActorForwardVector().GetSafeNormal2D());
        const UPrimitiveComponent* Hull = CastChecked<UPrimitiveComponent>(Yacht->GetRootComponent());
        const FVector Heading(Bow,0);
        const auto Surge = [&](double Side)
        {
            const FVector Point = Yacht->GetActorTransform().TransformPositionNoScale({-470,Side*193,-28});
            return float(FVector::DotProduct(Hull->GetPhysicsLinearVelocityAtPoint(Point),Heading)*.01);
        };
        const auto& Helm = Yacht->ReadHelm();
        const auto Contacts = Yacht->BowContacts();
        Reset = Field.Record({FVector2D(Yacht->GetActorLocation())*.01,Bow,Surge(-1),Surge(1),
            float(Helm.bEngineOn ? Helm.Throttle : 0),false,Contacts[0].Sheet,Contacts[1].Sheet,
            Yacht->PropImmersion(),float(Helm.Rudder),{10.,5.},Drift},Now,ObserverM);
        for (int32 Side=0; Side<Contacts.Num(); ++Side)
        {
            const auto& Contact = Contacts[Side];
            if (Reset) LastBreak[Side] = -10.f;
            const float Age = Now-Contact.LastStrikeS;
            if (Age < 0 || Age > .24f || Contact.LastStrikeS == LastBreak[Side]) continue;
            LastBreak[Side] = Contact.LastStrikeS;
            Field.BreakAtBow(FVector2D(Contact.StrikeM), Bow, Side, Contact.StrikeMps, Contact.FoamDriftMps, Contact.LastStrikeS);
        }
    }
    constexpr int32 Size = Sailing::FFoamField::Size;
    // Interpolating two world-space maps delays the live end by one update.
    // Keep that gap below a hull length for fast planing craft.
    const float Interval = Sailing::FFoamField::Interval*(bMounted ? 1.f/3.f : 1.f);
    Reset |= bTravel;
    if (Reset || Now-Published>=Interval)
    {
        using FUpload=Sailing::TWaterUpload<FColor>;
        auto FrameData=FUpload::Acquire(FoamUploads,Size*Size);
        FIntRect Occupied;
        if (MapPair.Publish(Field.Rasterize(FrameData->Pixels,&Occupied),Reset))
        {
            MapPair.UpdateRegions(Occupied,FrameData->Regions);
            FUpload::Submit(*Maps[MapPair.Latest],MoveTemp(FrameData));
        }
        Published=Now;
    }
    Water->SetVectorParameterValue(TEXT("WakeFieldView"), MapPair.View(Field.Center(),(Now-Published)/Interval));
}
