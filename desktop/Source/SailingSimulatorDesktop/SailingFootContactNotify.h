#pragma once
#include "Animation/AnimNotifies/AnimNotify.h"
#include "SailingFootContactNotify.generated.h"

UCLASS(meta=(DisplayName="Meridian foot contact"))
class USailingFootContactNotify final : public UAnimNotify
{
    GENERATED_BODY()
public:
    void Notify(USkeletalMeshComponent* Mesh,UAnimSequenceBase* Animation,const FAnimNotifyEventReference& Event) override;
    UPROPERTY(EditAnywhere,Category="Foot") bool bRight=false;
};
