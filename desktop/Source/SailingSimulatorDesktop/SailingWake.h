#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SailingFoamField.h"
#include "SailingWaterUpload.h"
#include "SailingWake.generated.h"

class ASailingSea;
class ASailingJetSki;
class UMaterialInstanceDynamic;
class UTexture2D;

UCLASS()
class ASailingWake : public AActor
{
    GENERATED_BODY()
public:
    ASailingWake();
    void BeginPlay() override;
    void Tick(float DeltaSeconds) override;
    void ReturnSpray(FVector2D PositionM,FVector2D VelocityMps,FVector2D DriftMps,float Energy,float Now)
    {
        Field.ReturnSpray(PositionM,VelocityMps,DriftMps,Energy,Now);
    }
private:
    Sailing::FFoamField Field;
    UPROPERTY() TObjectPtr<ASailingSea> Sea;
    UPROPERTY(Transient) TObjectPtr<UTexture2D> Maps[2];
    TWeakObjectPtr<UMaterialInstanceDynamic> BoundWater;
    TWeakObjectPtr<ASailingJetSki> LastRide;
    float LastRideTime = -10.f;
    uint32 TravelSerial = 0;
    Sailing::FFoamMapPair MapPair;
    Sailing::TWaterUpload<FColor>::FPool FoamUploads;
    float Published = -1;
    float LastBreak[2]{-10.f,-10.f};
};
