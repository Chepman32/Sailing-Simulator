#include "SailingDisplay.h"

#if PLATFORM_MAC
#include "PostProcess/PostProcessUpscale.h"
#include "SailingViewportClient.h"
#include "SceneViewExtension.h"
#include "UnrealClient.h"

namespace
{
class FSailingDisplayUpscaler final : public ISpatialUpscaler
{
public:
    const TCHAR* GetDebugName() const override { return TEXT("SailingDisplay"); }
    ISpatialUpscaler* Fork_GameThread(const FSceneViewFamily&) const override { return new FSailingDisplayUpscaler; }
    FScreenPassTexture AddPasses(FRDGBuilder& GraphBuilder,const FViewInfo& View,const FInputs& Inputs) const override
    {
        return AddDefaultUpscalePass(GraphBuilder,View,Inputs,EUpscaleMethod::CatmullRom);
    }
};

class FSailingDisplayExtension final : public FSceneViewExtensionBase
{
    TWeakObjectPtr<USailingViewportClient> Client;
public:
    FSailingDisplayExtension(const FAutoRegister& Registration,USailingViewportClient* Owner)
        : FSceneViewExtensionBase(Registration), Client(Owner) {}
    void SetupViewFamily(FSceneViewFamily&) override {}
    void SetupView(FSceneViewFamily&,FSceneView&) override {}
    void BeginRenderViewFamily(FSceneViewFamily& Family) override
    {
        if (Client.IsValid() && Client->ShouldUpscaleDisplay(Family) && !Family.GetSecondarySpatialUpscalerInterface())
            Family.SetSecondarySpatialUpscalerInterface(new FSailingDisplayUpscaler);
    }
};
}

void USailingViewportClient::RegisterDisplayUpscaler()
{
    DisplayExtension=FSceneViewExtensions::NewExtension<FSailingDisplayExtension>(this);
}

bool USailingViewportClient::ShouldUpscaleDisplay(const FSceneViewFamily& Family) const
{
    return bUltra && ShadingMode==Sailing::EShadingMode::Target60 && Family.RenderTarget==Viewport &&
        Family.SecondaryViewFraction<1.f && ShadingBudget.TemporalFraction()<1.f;
}
#endif
