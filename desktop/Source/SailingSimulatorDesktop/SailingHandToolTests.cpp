#if WITH_DEV_AUTOMATION_TESTS

#include "SailingHandTools.h"
#include "SailingHands.h"
#include "Camera/CameraTypes.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInterface.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "ProceduralMeshComponent.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingHandToolsTest,"Sailing.Controls.HandTools",
    EAutomationTestFlags::ClientContext|EAutomationTestFlags::EngineFilter)

bool FSailingHandToolsTest::RunTest(const FString&)
{
    auto* World=GEngine->GetCurrentPlayWorld();
    if (!TestNotNull(TEXT("Game world"),World)) return false;
    auto* Owner=World->SpawnActor<AActor>();
    if (!TestNotNull(TEXT("Test camera owner"),Owner)) return false;
    auto* Kit=NewObject<USailingHandTools>(Owner);
    Kit->RegisterComponent();
    const FVector Eye(721.,-120.,264.);
    const FRotator Rotation(26.,102.,-3.);
    TArray<UProceduralMeshComponent*> Pieces;
    Sailing::Sand::FStroke Scoop;
    const auto Show=[&](ESailingTool Tool,float Lift,float Stroke,int32 Expected)
    {
        FMinimalViewInfo View;
        View.Location=Eye;
        View.Rotation=Rotation;
        Kit->Pose(View,Tool,Lift,Stroke,Scoop);
        Owner->GetComponents(Pieces);
        int32 Visible=0;
        UProceduralMeshComponent* Model=nullptr;
        for (auto* Part : Pieces)
        {
            if (!Part->GetVisibleFlag()) continue;
            ++Visible;
            Model=Part;
            TestTrue(TEXT("View models stay out of collision and other cameras"),
                !Part->IsCollisionEnabled() && Part->bOnlyOwnerSee && Part->bHiddenInSceneCapture &&
                Part->FirstPersonPrimitiveType==EFirstPersonPrimitiveType::FirstPerson);
        }
        TestEqual(TEXT("Only the selected tool's parts are visible"),Visible,Expected);
        TestTrue(TEXT("Depth compression is confined to the hand model"),bool(View.bUseFirstPersonParameters)==(Expected>0));
        return Model;
    };
    for (float Progress : {0.f,.3f,.6f})
    {
        Show(ESailingTool::Binoculars,Progress,0.f,2);
        const FVector Hinge(5.,0.,1.1);
        if (Pieces.Num()==2)
            TestTrue(TEXT("The twin barrels share a rigid bridge while folding"),
                Pieces[0]->GetComponentTransform().TransformPosition(Hinge).Equals(
                Pieces[1]->GetComponentTransform().TransformPosition(Hinge),.001));
    }
    Show(ESailingTool::Binoculars,1.f,0.f,0);
    if (auto* Flare=Show(ESailingTool::Flare,0.f,0.f,1))
    {
        const auto Muzzle=USailingHandTools::Muzzle(Eye,Rotation);
        TestTrue(TEXT("The signal originates on the displayed barrel axis"),
            (Flare->GetComponentTransform().TransformPosition({18.,0.,8.2})-Muzzle.GetLocation()).Size()<.001 &&
            Flare->GetForwardVector().Equals(Muzzle.GetUnitAxis(EAxis::X),.0001));
    }
    if (auto* Spade=Show(ESailingTool::Shovel,0.f,0.f,1))
    {
        const auto Start=Spade->GetComponentTransform();
        Show(ESailingTool::Shovel,0.f,.4f,1);
        const auto Contact=Spade->GetComponentTransform().TransformPosition({80.,0.,.88});
        const auto Tip=Rotation.UnrotateVector(Contact-Eye);
        TestTrue(TEXT("The stroke passes through the aim point at contact"),
            Tip.X>115. && FMath::Abs(Tip.Y)<2. && FMath::Abs(Tip.Z)<2.);
        const int32 LoadSection=Spade->GetNumSections();
        Scoop.Load=1.;
        Scoop.Duration=1.1;
        Scoop.Damp=1.;
        Show(ESailingTool::Shovel,0.f,.594f,1);
        auto* Sand=Spade->GetMaterial(LoadSection);
        TestTrue(TEXT("Sand rests on the blade using its own grain material"),Spade->IsMeshSectionVisible(LoadSection) &&
            Sand && Sand->GetFName()==TEXT("M_LooseSand"));
        Show(ESailingTool::Shovel,0.f,.83f,1);
        TestFalse(TEXT("Blade empties on the return"),Spade->IsMeshSectionVisible(LoadSection));
        for (const double Side : {-1.,1.})
        {
            Scoop.Side=Side;
            const auto Pose=USailingHandTools::SpadePose(.72,Scoop);
            TestTrue(TEXT("Flick follows available side"),Pose.TransformPosition({75.,0.,0.}).Y*Side>10.);
            Show(ESailingTool::Shovel,0.f,.762f,1);
            const auto& Sleeves=Spade->GetProcMeshSection(LoadSection-1)->ProcVertexBuffer;
            const FVector Shoulder=(Sleeves[0].Position+Sleeves[Sailing::Hands::FSurface::SleeveSides/2].Position)*.5;
            TestTrue(TEXT("The supporting sleeve stays at the shoulder through a wrist roll"),
                Rotation.UnrotateVector(Spade->GetComponentTransform().TransformPosition(Shoulder)-Eye)
                    .Equals(FVector(-9.,-19.,-34.),.01));
        }
        Show(ESailingTool::Shovel,0.f,1.f,1);
        TestTrue(TEXT("Repeated digs have a continuous pose"),Start.Equals(Spade->GetComponentTransform(),.001));
    }
    Show(ESailingTool::None,0.f,0.f,0);
    TestEqual(TEXT("Reusing the same four tool meshes"),Pieces.Num(),4);
    for (auto* Part : Pieces)
    {
        const auto* Skin=Part->GetMaterial(0);
        TestTrue(TEXT("Skipper's grip shader is bound and ready on first use"),
            Skin && Skin->GetFName()==TEXT("M_ClimbHands") && (!FApp::CanEverRender() || Skin->IsComplete()));
        int32 Triangles=0;
        bool bValid=true;
        for (int32 I=0; I<Part->GetNumSections(); ++I)
        {
            const auto* Section=Part->GetProcMeshSection(I);
            if (!Section || Section->ProcIndexBuffer.IsEmpty()) continue;
            Triangles+=Section->ProcIndexBuffer.Num()/3;
            bValid&=Part->GetMaterial(I)!=nullptr && !Section->bEnableCollision;
            for (const auto& Vertex : Section->ProcVertexBuffer)
                bValid&=!Vertex.Position.ContainsNaN() && Vertex.Normal.IsNormalized() &&
                    Vertex.Tangent.TangentX.IsNormalized() &&
                    FMath::Abs(FVector::DotProduct(Vertex.Normal,Vertex.Tangent.TangentX))<.001;
            for (uint32 Index : Section->ProcIndexBuffer)
                bValid&=Section->ProcVertexBuffer.IsValidIndex(Index);
        }
        TestTrue(TEXT("Drawable geometry, normals and material bindings"),bValid && Triangles>0);
    }
    Owner->Destroy();
    return true;
}

#endif
