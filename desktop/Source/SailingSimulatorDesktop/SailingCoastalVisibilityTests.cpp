#if WITH_DEV_AUTOMATION_TESTS
#include "Camera/CameraActor.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/StaticMesh.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Misc/AutomationTest.h"
#include "SailingCoastalVisibility.h"
#include "SailingCrabs.h"
#include "SailingFinds.h"
#include "SailingSeabed.h"
#include "SailingTrial.h"
#include "UnrealClient.h"
#if WITH_EDITOR
#include "AssetCompilingManager.h"
#include "MaterialShared.h"
#include "MaterialShaderPrecompileMode.h"
#include "Materials/MaterialInterface.h"
#endif

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingCoastalVisibility, "Sailing.Voyage.CoastalVisibility",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::NonNullRHI | EAutomationTestFlags::EngineFilter)

bool FSailingCoastalVisibility::RunTest(const FString&)
{
    auto* World = GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
    auto* Player = World ? World->GetFirstPlayerController() : nullptr;
    auto* Yacht = Player ? Player->GetPawn<ASailingYachtPawn>() : nullptr;
    if (!TestTrue(TEXT("Coral Pass is running"), Yacht && Yacht->HasCoralCoast())) return false;

    TInlineComponentArray<UInstancedStaticMeshComponent*> Batches(Yacht);
#if WITH_EDITOR
    // The shoreline batch may be hidden at startup. Precompile both shell materials
    // before moving the camera so the editor cannot substitute its opaque grid.
    FAssetCompilingManager::Get().FinishAllCompilation();
    {
        FMaterialUpdateContext Update;
        for (const auto* Batch : Batches)
        {
            if (!Batch->GetStaticMesh() || !Batch->GetStaticMesh()->GetName().StartsWith(TEXT("SM_Crab"))) continue;
            if (auto* Material = Batch->GetMaterial(0))
            {
                Update.AddMaterialInterface(Material);
                Material->CacheShaders(EMaterialShaderPrecompileMode::Synchronous);
            }
        }
    }
    FAssetCompilingManager::Get().FinishAllCompilation();
    FlushRenderingCommands();
#endif
    AActor* PreviousView = Player->GetViewTarget();
    auto* Camera = World->SpawnActor<ACameraActor>();
    Player->SetViewTarget(Camera);
    auto* Capture = NewObject<USceneCaptureComponent2D>(Camera);
    Capture->SetupAttachment(Camera->GetRootComponent());
    Capture->bCaptureEveryFrame = Capture->bCaptureOnMovement = false;
    Capture->PrimitiveRenderMode = ESceneCapturePrimitiveRenderMode::PRM_UseShowOnlyList;
    Capture->CaptureSource = ESceneCaptureSource::SCS_SceneDepth;
    auto* Target = NewObject<UTextureRenderTarget2D>(Capture);
    Target->RenderTargetFormat = RTF_RGBA16f;
    Target->InitAutoFormat(128, 128);
    Capture->TextureTarget = Target;
    Capture->RegisterComponent();
    auto& Crabs = Yacht->Crabs();
    const auto LookDown = [&](FVector Eye)
    {
        Camera->SetActorLocationAndRotation(Eye, FRotator(-90., 0., 0.));
        Player->PlayerCameraManager->UpdateCamera(0.f);
        Crabs.Advance(*Yacht, .06f);
        Yacht->Finds().Update(*Yacht);
    };
    // A constant footprint isolates fading from perspective, lighting and water fog.
    const auto CoveredPixels = [&](FVector Subject, double Height, double HalfWidth)
    {
        LookDown(Subject + FVector(0, 0, Height));
        Capture->FOVAngle = FMath::RadiansToDegrees(2. * FMath::Atan(HalfWidth / Height));
        World->SendAllEndOfFrameUpdates();
        Capture->CaptureScene();
        TArray<FFloat16Color> Pixels;
        Target->GameThread_GetRenderTargetResource()->ReadFloat16Pixels(Pixels, FReadSurfaceDataFlags(RCM_MinMax));
        int32 Count = 0;
        for (const auto& Pixel : Pixels)
            if (FMath::Abs(Pixel.R.GetFloat() - Height) < HalfWidth * 2.) ++Count;
        return Count;
    };
    for (bool bSeabed : {false, true})
    {
        const TCHAR* MeshName = bSeabed ? TEXT("SM_CrabBlue") : TEXT("SM_CrabRed");
        auto** Batch = Batches.FindByPredicate([&](const auto* Component) {
            return Component->GetStaticMesh() && Component->GetStaticMesh()->GetName() == MeshName;
        });
        if (!TestNotNull(MeshName, Batch)) continue;
        const auto& CustomData = (*Batch)->GetCustomPrimitiveData().Data;
        TestTrue(TEXT("The material uses this population's draw range"),
            CustomData.IsValidIndex(12) && CustomData[12] == Sailing::CoastalVisibility::FadeEndCm);
        const FVector Bank = bSeabed ? FVector(-5000., -4800., -2200.) : FVector(32000., 8200., 220.);
        LookDown(Bank);
        FVector Animal;
        if (!TestTrue(TEXT("The habitat contains a crab"), Crabs.Nearest(bSeabed, Bank, Animal))) continue;
        LookDown(Animal + FVector(0, 0, 600));
        int32 Slot = INDEX_NONE;
        FTransform NearPose;
        for (int32 I = 0; I < (*Batch)->GetInstanceCount(); ++I)
        {
            (*Batch)->GetInstanceTransform(I, NearPose, true);
            if (!NearPose.GetScale3D().IsNearlyZero() && FVector::DistSquared(NearPose.GetLocation(), Animal) < 25.)
            { Slot = I; break; }
        }
        if (!TestTrue(TEXT("The actual instanced mesh is present close to the camera"), Slot != INDEX_NONE)) continue;
        Crabs.Advance(*Yacht,1.f/60.f);
        FTransform Prior;
        TestTrue(TEXT("Motion vectors use the actual preceding pose at render cadence"),
            (*Batch)->GetInstancePrevTransform(Slot,Prior,true) && Prior.Equals(NearPose,.001));
        TestEqual(TEXT("Both gait phases and weights reach the material"),(*Batch)->NumCustomDataFloats,4);
        for (const FVector Offset : {FVector(0,0,1330), FVector(0,0,1370), FVector(0,0,1490),
                 FVector(0,0,2200), FVector(2250,0,100), FVector(-1900,1200,300), FVector(0,0,3200), FVector(0,0,600)})
        {
            LookDown(Animal + Offset);
            FTransform Pose;
            (*Batch)->GetInstanceTransform(Slot, Pose, true);
            TestTrue(FString::Printf(TEXT("%s stays in its slot at full physical size, offset %s"), MeshName, *Offset.ToCompactString()),
                (*Batch)->IsVisible() && Pose.GetScale3D().Equals(NearPose.GetScale3D(), .001) &&
                FVector::DistSquared(Pose.GetLocation(), Animal) < 100.);
        }
        UE_LOG(LogTemp, Display, TEXT("Coastal visibility capture %s"), MeshName);
        Capture->ShowOnlyComponent(*Batch);
        const int32 Near = CoveredPixels(Animal, 1200., 42.);
        const int32 Clear = CoveredPixels(Animal, 2000., 42.);
        const int32 Middle = CoveredPixels(Animal, 3200., 42.);
        const int32 Faint = CoveredPixels(Animal, 3750., 42.);
        const int32 Gone = CoveredPixels(Animal, 4000., 42.);
        AddInfo(FString::Printf(TEXT("%s depth pixels at 12, 20, 32, 37.5 and 40 m: %d, %d, %d, %d, %d"),
            MeshName, Near, Clear, Middle, Faint, Gone));
        TestTrue(TEXT("The silhouette survives ascent through the former height limit"), Near > 20 && Clear > Near * .8);
        TestTrue(TEXT("Distant shell coverage fades over multiple distances"),
            Middle > Clear * .25 && Middle < Clear * .75 && Faint > 0 && Faint < Middle * .35 && Gone < Clear * .02);
        Capture->RemoveShowOnlyComponent(*Batch);
    }
    LookDown(FVector(1400., 1500., 100.));
    TInlineComponentArray<UStaticMeshComponent*> Props(Yacht);
    auto** Find = Props.FindByPredicate([](const auto* Prop) {
        return Prop->IsVisible() && Prop->GetStaticMesh() &&
            Prop->GetStaticMesh()->GetName().StartsWith(TEXT("SM_Find")) &&
            FVector::DistSquared2D(Prop->GetComponentLocation(), FVector(1400.,1500.,0.)) < FMath::Square(2400.);
    });
    if (TestNotNull(TEXT("Coastal finds are visible from the yacht and an external camera"), Find))
    {
        const FVector Site = (*Find)->GetComponentLocation();
        LookDown(Site + FVector(-2300, 0, 200));
        LookDown(Site + FVector(2300, 0, 200));
        TestTrue(TEXT("Crossing patch boundaries keeps the same visible find at the same site"),
            (*Find)->IsVisible() && (*Find)->GetComponentLocation().Equals(Site, .01));
        UE_LOG(LogTemp, Display, TEXT("Coastal visibility capture find"));
        Capture->ShowOnlyComponent(*Find);
        const FVector Centre = (*Find)->Bounds.Origin;
        const double Width = (*Find)->Bounds.SphereRadius;
        const int32 Near = CoveredPixels(Centre, 2000., Width);
        const int32 Middle = CoveredPixels(Centre, 3200., Width);
        TestTrue(TEXT("The find fades in the same distance band as the crabs"), Near > 20 &&
            Middle > Near * .25 && Middle < Near * .75 && CoveredPixels(Centre, 4100., Width) == 0);
        Capture->RemoveShowOnlyComponent(*Find);
    }
    // The painted rows are deliberately hidden. Capture the live streamed reef
    // and use its own draw range, including the renderer's view-distance scaling.
    auto* Bed=Yacht->FindComponentByClass<USailingSeabed>();
    if (Bed) Bed->Advance(FVector(-15470.,53050.,-2160.));
    TMap<FName,UInstancedStaticMeshComponent*> Colonies;
    for (TActorIterator<AActor> It(World); It; ++It)
        for (auto* Mesh : TInlineComponentArray<UInstancedStaticMeshComponent*>(*It))
            if (Mesh->ComponentHasTag(TEXT("SailingSeabedGrowth")) && Mesh->GetStaticMesh() && Mesh->GetInstanceCount()>0)
                Colonies.Add(Mesh->GetStaticMesh()->GetFName(),Mesh);
    for (const TCHAR* Name : {TEXT("SM_ReefCoral"),TEXT("SM_ReefHead")})
    {
        auto* Reef=Colonies.FindRef(FName(Name));
        if (!TestNotNull(Name,Reef)) continue;
        FTransform Pose;
        Reef->GetInstanceTransform(0, Pose, true);
        const auto Bounds=Reef->GetStaticMesh()->GetBounds().TransformBy(Pose);
        const auto* Scale=IConsoleManager::Get().FindConsoleVariable(TEXT("r.ViewDistanceScale"));
        const double End=Reef->InstanceEndCullDistance*FMath::Min(1.f,Scale->GetFloat());
        Capture->ShowOnlyComponent(Reef);
        const int32 Near=CoveredPixels(Bounds.Origin, End*.40, Bounds.SphereRadius);
        const int32 Middle=CoveredPixels(Bounds.Origin, End*.75, Bounds.SphereRadius);
        const int32 Faint=CoveredPixels(Bounds.Origin, End*.90, Bounds.SphereRadius);
        const int32 Far=CoveredPixels(Bounds.Origin, End*1.06, Bounds.SphereRadius);
        AddInfo(FString::Printf(TEXT("%s depth pixels at 40, 75, 90 and 106 percent of draw range: %d, %d, %d, %d"),
            Name, Near, Middle, Faint, Far));
        TestTrue(TEXT("Reef coverage fades before the renderer removes the instance"),
            Near>20 && Middle>Near*.18 && Middle<Near*.85 && Faint<Middle*.55 && Faint>0 && Far<Near*.02);
        Capture->RemoveShowOnlyComponent(Reef);
    }
    Player->SetViewTarget(PreviousView);
    Player->PlayerCameraManager->UpdateCamera(0.f);
    if (Bed) Bed->Advance(Yacht->CoastalViewLocation());
    Crabs.Advance(*Yacht, .06f);
    Yacht->Finds().Update(*Yacht);
    Camera->Destroy();
    return true;
}
#endif
