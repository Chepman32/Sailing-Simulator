#include "SailingDisplay.h"

#if PLATFORM_MAC
#include "PostProcess/PostProcessUpscale.h"
#include "SailingViewportClient.h"
#include "SceneViewExtension.h"
#if RHI_RAYTRACING
#include "ScenePrivate.h"
#endif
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
        return AddDefaultUpscalePass(GraphBuilder,View,Inputs,EUpscaleMethod::Bilinear);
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

#if RHI_RAYTRACING
struct USailingViewportClient::FMetalWarmup
{
    // Only the render thread accesses the signature. The game thread
    // consumes one counter without a GPU readback or render-thread flush.
    FRayTracingPipelineStateSignature Previous;
    TAtomic<int32> StableFrames{0};
};
#endif

bool USailingViewportClient::MetalLightingReady(const FSceneViewFamily& Family)
{
#if RHI_RAYTRACING
    if (!GRHISupportsRayTracingShaders || !GRHISupportsRayTracingDispatchIndirect) return true;
    FScene* Scene=Family.Scene ? Family.Scene->GetRenderScene() : nullptr;
    if (!Scene) return true;
    if (!MetalWarmup) MetalWarmup=MakeShared<FMetalWarmup,ESPMode::ThreadSafe>();
    // The previous submitted view has completed its pipeline selection
    // before this command. Capture no viewport or game UObject here.
    ENQUEUE_RENDER_COMMAND(SailingCheckRayPipeline)(
        [State=MetalWarmup,Scene](FRHICommandListImmediate&)
        {
            const auto& Pipeline=Scene->LastRayTracingMaterialPipelineSignature;
            const bool Ready=Pipeline.GetRayGenHash()!=0 && Pipeline.GetHitGroupHash()!=0 &&
                !Scene->bLastFrameUsedFallback;
            const bool Same=State->Previous==Pipeline;
            State->Previous=Pipeline;
            State->StableFrames.Store(Ready ? (Same ? State->StableFrames.Load()+1 : 1) : 0);
        });
    return MetalWarmup->StableFrames.Load()>=4;
#else
    return true;
#endif
}

bool USailingViewportClient::ShouldUpscaleDisplay(const FSceneViewFamily& Family) const
{
    return Family.RenderTarget==Viewport && Family.SecondaryViewFraction>0.f && Family.SecondaryViewFraction<1.f;
}
#endif
