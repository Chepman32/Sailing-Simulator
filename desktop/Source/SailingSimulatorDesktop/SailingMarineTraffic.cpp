#include "SailingMarineTraffic.h"
#include "SailingTrial.h"
#include "SailingJetSki.h"
#include "SailingExplorer.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/Texture2D.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
struct FLane
{
    FVector2D Center;
    double Radius, Start, Speed, Length, Beam, DraftOffset;
};
// These deep-water loops clear the island shelves, berths and the volcano.
const FLane Lanes[]={
    {{-695,-770},805,.81,6.8,176,29,-.24},
    {{1020,1580},600,-1.82,-8.4,184,31,-.15}
};
FVector2D Position(const FLane& Lane,double T,FVector2D& Forward)
{
    const double Angle=Lane.Start+T*Lane.Speed/Lane.Radius;
    const FVector2D Arm(FMath::Cos(Angle),FMath::Sin(Angle));
    Forward=FVector2D(-Arm.Y,Arm.X)*FMath::Sign(Lane.Speed);
    return Lane.Center+Arm*Lane.Radius;
}
constexpr int32 TrailTextureWidth=Sailing::FTrafficTrail::Samples*2+2;
}

USailingMarineTraffic::USailingMarineTraffic()
{
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Tanker(TEXT("/Game/Coastal/Meshes/SM_ProductTanker"));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Carrier(TEXT("/Game/Coastal/Meshes/SM_GasCarrier"));
    Hulls[0]=Tanker.Object;
    Hulls[1]=Carrier.Object;
}
void USailingMarineTraffic::Launch(ASailingYachtPawn& Yacht)
{
    check(Yacht.JetSkis().Num()<=Sailing::FTrafficWater::JetSkiCount);
    constexpr int32 Height=Sailing::FTrafficWater::Capacity;
    TrackMap=UTexture2D::CreateTransient(TrailTextureWidth,Height,PF_A32B32G32R32F);
    TrackMap->SRGB=false;
    TrackMap->Filter=TF_Nearest;
    TrackMap->NeverStream=true;
    TrackMap->UpdateResource();
    for (int32 I=0; I<UE_ARRAY_COUNT(Lanes); ++I)
    {
        const FLane& L=Lanes[I];
        FVector2D Dir;
        const FVector2D P=Position(L,0,Dir);
        auto* Ship=GetWorld()->SpawnActor<AStaticMeshActor>(FVector(P*100.,L.DraftOffset*100.),FVector(Dir,0).Rotation());
        Ships.Add(Ship);
        if (!Ship) continue;
        auto* Body=Ship->GetStaticMeshComponent();
        Body->SetMobility(EComponentMobility::Movable);
        Body->SetStaticMesh(Hulls[I]);
        Body->SetCollisionProfileName(TEXT("BlockAllDynamic"));
        Ship->Tags.Add(TEXT("SailingUnderway"));
        // Traffic has been under way before the player arrives.
        auto& Trail=Wakes.Trails[I];
        Trail.LengthM=L.Length; Trail.BeamM=L.Beam;
        for (int32 T=-120; T<=0; ++T)
        {
            const FVector2D Center=Position(L,T,Dir);
            Trail.Record(Center-Dir*(L.Length*.47),Dir,FMath::Abs(L.Speed),.8f,T);
        }
    }
}

AStaticMeshActor* USailingMarineTraffic::FirstShip() const
{
    return Ships.Num() ? Ships[0].Get() : nullptr;
}

TOptional<FVector> USailingMarineTraffic::EnginePosition(int32 Index) const
{
    if (!Ships.IsValidIndex(Index) || !IsValid(Ships[Index])) return {};
    return Ships[Index]->GetActorTransform().TransformPosition(FVector(-32.*Lanes[Index].Length,0.,365.));
}

void USailingMarineTraffic::Advance(const ASailingYachtPawn& Yacht,float Time)
{
    if (!TrackMap) return;
    const auto Frame=Yacht.SeaFrame();
    const double Dt=Time-LastSeaTime;
    const bool bReset=LastSeaTime<0.f || Dt<0. || Dt>1.;
    LastSeaTime=Time;
    for (int32 I=0; I<Ships.Num(); ++I)
    {
        if (!IsValid(Ships[I])) continue;
        const FLane& L=Lanes[I];
        FVector2D Dir;
        const FVector2D P=Position(L,Time,Dir);
        const FVector2D Across(-Dir.Y,Dir.X);
        // A long hull rides on both sides at the shoulders, midships and
        // quarters. The fuller middle section carries half the displacement.
        const FVector2D Span(.70*L.Length,.78*L.Beam);
        const auto Pair=[&](double X)
        {
            const FVector2D At=P+Dir*X, Offset=Across*(.5*Span.Y);
            return FVector2D(Sailing::SeaHeight(At-Offset,Frame,true),Sailing::SeaHeight(At+Offset,Frame,true));
        };
        auto& Motion=ShipMotion[I];
        if (bReset || Dt>0.)
        {
            const FVector2D Middle=Pair(0.);
            FVector Target=Sailing::FWaterplaneMotion::Fit(Pair(.5*Span.X),Pair(-.5*Span.X),Span);
            Target.X=.5*Target.X+.25*(Middle.X+Middle.Y);
            Target.Z=FMath::Clamp(.5*(Target.Z+FMath::RadiansToDegrees(FMath::Atan2(Middle.X-Middle.Y,Span.Y))),-3.,3.);
            Motion.Advance(Target,{1.50,1.16,.83},bReset ? 0. : Dt);
        }
        const FRotator Rot(Motion.Pose.Y,FVector(Dir,0).Rotation().Yaw,Motion.Pose.Z);
        Ships[I]->SetActorLocationAndRotation(FVector(P*100.,100*(L.DraftOffset+Motion.Pose.X)),Rot);
        Wakes.Trails[I].Record(P-Dir*(L.Length*.47),Dir,FMath::Abs(L.Speed),.8f,Time);
    }
    auto& Cat=Wakes.Trails[2];
    Cat.bTwinHull=true;
    Cat.LengthM=11.2f; Cat.BeamM=4.65f;
    const auto Boat=Yacht.BoatWake();
    Cat.Record(Boat.SternM,Boat.Forward,Boat.SpeedMps,0.f,Time);
    // The fixed-size water texture reserves the last small-craft row for the occupied auxiliary boat.
    const auto* Active=Yacht.Explorer().MountedJetSki();
    const int32 Count=FMath::Min(Yacht.JetSkis().Num(),Sailing::FTrafficWater::JetSkiCount);
    const int32 ActiveSlot=Yacht.JetSkis().IndexOfByPredicate([Active](const auto& Craft){ return Craft==Active; });
    for (int32 I=0; I<Count; ++I)
    {
        const auto* Ski=I==Count-1 && ActiveSlot>=Count ? Active : Yacht.JetSkis()[I].Get();
        if (!IsValid(Ski)) continue;
        auto& Trail=Wakes.Trails[3+I];
        const auto& Drive=Ski->Drive();
        const auto Dir=Drive.SurgeMps()<0 ? -Drive.Bow() : Drive.Bow();
        const FVector2D Waterline=Ski->WaterlineSizeM();
        const float LengthM=float(Waterline.X), BeamM=float(Waterline.Y);
        // The last row may switch to the occupied craft. Do not reinterpret
        // another hull's already emitted samples using the new hull's size.
        if (Trail.LengthM!=LengthM || Trail.BeamM!=BeamM) Trail={};
        Trail.LengthM=LengthM;
        Trail.BeamM=BeamM;
        const FVector2D Stern=FVector2D(Ski->GetActorLocation())*.01-Dir*(.47*LengthM);
        Trail.Record(Stern,Dir,Drive.SpeedMps(),FMath::Abs(Drive.Jet)*Drive.IntakeWet,Time,Drive.HullWet);
    }
}
void USailingMarineTraffic::Publish(UMaterialInstanceDynamic& Water,float Time)
{
    if (!TrackMap) return;
    const bool New=BoundWater.Get()!=&Water;
    if (!New && Time>=LastUpload && Time-LastUpload<1.f/20.f) return;
    LastUpload=Time;
    using FUpload=Sailing::TWaterUpload<FLinearColor>;
    auto Upload=FUpload::Acquire(TrailUploads,TrailTextureWidth*Sailing::FTrafficWater::Capacity);
    auto& Data=Upload->Pixels;
    static const FName Names[]={TEXT("TrainBox0"),TEXT("TrainBox1"),TEXT("TrainBox2"),TEXT("TrainBox3")};
    FBox2D Skis(ForceInit);
    // Keep the merchant and yacht rows fixed. Compact only the upload,
    // never the per-vessel history used by physics or the foam solver.
    int32 ActiveCraft=0;
    for (int32 I=0; I<Sailing::FTrafficWater::Capacity; ++I)
    {
        const auto& Trail=Wakes.Trails[I];
        const auto& Box=Trail.Bounds;
        if (I>=3 && !Box.bIsValid) continue;
        const FLinearColor Bounds=Box.bIsValid ? FLinearColor(Box.Min.X,Box.Min.Y,Box.Max.X,Box.Max.Y)
                : FLinearColor(1,1,-1,-1);
        if (I<3) Water.SetVectorParameterValue(Names[I],Bounds);
        else Skis+=Box;
        const int32 Row=(I<3 ? I : 3+ActiveCraft++)*TrailTextureWidth;
        Data[Row+TrailTextureWidth-1]=Bounds;
        Data[Row]={Trail.LengthM,Trail.BeamM,Trail.bTwinHull ? 1.f : 0.f,0};
        for (int32 J=0; J<Sailing::FTrafficTrail::Samples; ++J)
        {
            Data[Row+1+2*J]=Trail.Mark[J];
            Data[Row+2+2*J]=Trail.Axis[J];
        }
    }
    Water.SetVectorParameterValue(Names[3],Skis.bIsValid ? FLinearColor(Skis.Min.X,Skis.Min.Y,Skis.Max.X,Skis.Max.Y) : FLinearColor(1,1,-1,-1));
    Water.SetScalarParameterValue(TEXT("ActiveWakeRows"),float(ActiveCraft));
    // The shader cannot read rows beyond ActiveWakeRows. The three fixed
    // rows are fully written even when their bounds reject all samples.
    Upload->Regions.Emplace(0,0,TrailTextureWidth,3+ActiveCraft);
    FUpload::Submit(*TrackMap,MoveTemp(Upload));
    if (New) { Water.SetTextureParameterValue(TEXT("TrainTracks"),TrackMap); BoundWater=&Water; }
}
void USailingMarineTraffic::EndPlay(const EEndPlayReason::Type Reason)
{
    for (AStaticMeshActor* Ship : Ships) if (IsValid(Ship)) Ship->Destroy();
    Super::EndPlay(Reason);
}
