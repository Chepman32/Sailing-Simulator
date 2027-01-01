#if WITH_DEV_AUTOMATION_TESTS
#include "SailingSand.h"
#include "SailingSandSpray.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "EngineUtils.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "ProceduralMeshComponent.h"
#include "SailingArchipelago.h"
#include "SailingIslandCoast.h"
#include "SailingMooringComponent.h"
#include "SailingPortState.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingSandTest, "Sailing.Coast.Sand",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FSailingSandTest::RunTest(const FString&)
{
    auto* World=GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
    if (!TestNotNull(TEXT("Playable Coral Pass"),World)) return false;
    const auto Probe=[&](FVector Point, ECollisionChannel Channel=ECC_Visibility)
    {
        FHitResult Hit;
        World->LineTraceSingleByChannel(Hit,Point+FVector(0,0,180),Point-FVector(0,0,180),
            Channel,FCollisionQueryParams(SCENE_QUERY_STAT(ShovelTest),true));
        return Hit;
    };

    using namespace Sailing;
    const auto& Cay=Islands::Cays()[0];
    const FVector Pier=Meridian::At(Cay.Pier(),Meridian::VisitorDeckM);
    TestFalse(TEXT("Pier planks stop the shovel"),Sand::Dig(*World,Pier+FVector(0,0,150),-FVector::UpVector));
    const FVector2D Grove=Cay.Rim(.2,-36.);
    const auto Turf=Probe(Meridian::At(Grove,Cay.Height(Grove,-36.)));
    if (!TestTrue(TEXT("Upland and beach share the terrain material"),
        Turf.GetComponent() && Turf.GetComponent()->ComponentHasTag(TEXT("IslandTerrain")))) return false;
    TestFalse(TEXT("Painted turf remains solid"),Sand::Dig(*World,Turf.ImpactPoint+FVector(0,0,160),-FVector::UpVector));

    const auto CheckBeach=[&](const FHitResult& Ground)
    {
        auto* Original=Ground.GetComponent();
        if (!TestNotNull(TEXT("Beach under the shovel"),Original)) return false;
        auto* Editable=Cast<UProceduralMeshComponent>(Original);
        auto* ExistingSpray=Original->GetOwner()->FindComponentByClass<USailingSandSpray>();
        FProcMeshSection Saved;
        if (Editable) Saved=*Editable->GetProcMeshSection(0);
        const auto Collision=Original->GetCollisionEnabled();
        ON_SCOPE_EXIT
        {
            if (!ExistingSpray)
                if (auto* Spray=Original->GetOwner()->FindComponentByClass<USailingSandSpray>())
                    Spray->DestroyComponent();
            if (Editable) Editable->SetProcMeshSection(0,Saved);
            else
            {
                TInlineComponentArray<UProceduralMeshComponent*> Replacements(Original->GetOwner());
                for (auto* Section : Replacements)
                    if (Section->GetAttachParent()==Original && Section->ComponentHasTag(TEXT("IslandTerrain")))
                        Section->DestroyComponent();
                Original->SetVisibility(true);
                Original->SetCollisionEnabled(Collision);
            }
        };

        const FVector Centre=Ground.ImpactPoint, Eye=Centre+FVector(0,0,164), Heap=Centre+FVector(0,60,0);
        const double HeapZ=Probe(Heap).ImpactPoint.Z;
        TestFalse(TEXT("Cannot dig out of reach"),Sand::Dig(*World,Eye+FVector(0,0,300),-FVector::UpVector));
        const double Start=FPlatformTime::Seconds();
        auto* Profile=NewObject<USailingPortSave>();
        USailingSandSpray* Motion=nullptr;
        if (!TestTrue(TEXT("Free digging on the actual coast"),Sand::Dig(*World,Eye,-FVector::UpVector,Profile,&Motion))) return false;
        const double First=FPlatformTime::Seconds()-Start;
        if (!TestNotNull(TEXT("Live dig motion"),Motion)) return false;
        if (!TestEqual(TEXT("One durable beach at contact"),Profile->Beaches.Num(),1)) return false;
        const auto SavedAtContact=Profile->Beaches.CreateConstIterator().Value();
        const auto& Stroke=Motion->Stroke();
        TestTrue(TEXT("Stroke duration in range"),Stroke.Duration>=.8 && Stroke.Duration<=1.1);
        TestEqual(TEXT("Contact preserves the initial floor"),Probe(Centre).ImpactPoint.Z,Centre.Z,.15);
        const double Step=Stroke.Release()*.55;
        Motion->Advance(Step);
        const double Cutting=Probe(Centre).ImpactPoint.Z;
        TestTrue(TEXT("The cut starts before release"),Cutting<Centre.Z-1.);
        TestEqual(TEXT("Footing tracks the moving cut"),Probe(Centre,ECC_Pawn).ImpactPoint.Z,Cutting,.1);
        Motion->Advance(Stroke.Release()-Step+.2);
        TestTrue(TEXT("The blade removes another layer during the lift"),Probe(Centre).ImpactPoint.Z<Cutting-1.);
        TestEqual(TEXT("No heap before landing"),Probe(Heap).ImpactPoint.Z,HeapZ,.2);
        Motion->Advance(.19);
        const double Growing=Probe(Heap).ImpactPoint.Z;
        TestTrue(TEXT("The heap grows on impact"),Growing>HeapZ+.5);
        TestEqual(TEXT("Footing tracks the heap"),Probe(Heap,ECC_Pawn).ImpactPoint.Z,Growing,.1);
        Motion->Finish();
        TestTrue(TEXT("More grains arrive after first impact"),Probe(Heap).ImpactPoint.Z>Growing+.3);
        const auto After=Probe(Centre);
        auto* Surface=Cast<UProceduralMeshComponent>(After.GetComponent());
        if (!TestNotNull(TEXT("Deformation participates in visibility traces"),Surface)) return false;
        const auto& Settled=Surface->GetProcMeshSection(0)->ProcVertexBuffer;
        bool bSame=SavedAtContact.VertexCount==Settled.Num() && !SavedAtContact.Columns.IsEmpty();
        for (int32 J=0; bSame && J<SavedAtContact.Columns.Num(); ++J)
            bSame=Settled[SavedAtContact.Columns[J]].UV3.X==SavedAtContact.OffsetsCm[J];
        TestTrue(TEXT("Saving mid-stroke records the exact settled heights"),bSame);
        TestTrue(TEXT("A scoop lowers the centre and leaves a heap"),
            After.ImpactPoint.Z<Centre.Z-6. && Probe(Heap).ImpactPoint.Z>HeapZ+6.);
        const auto Count=Surface->GetProcMeshSection(0)->ProcVertexBuffer.Num();
        const double Repeat=FPlatformTime::Seconds();
        for (int32 I=0; I<5; ++I)
        {
            if (Sand::Dig(*World,Eye,-FVector::UpVector)) continue;
            const auto GroundHit=Probe(Centre);
            const auto Pawn=Probe(Centre,ECC_Pawn);
            AddError(FString::Printf(TEXT("Stroke %d failed at %s. Floor %s, normal %s, walk contact %s, component %s, material %s"),
                I+2,*Centre.ToString(),*GroundHit.ImpactPoint.ToString(),*GroundHit.ImpactNormal.ToString(),
                *Pawn.ImpactPoint.ToString(),*GetNameSafe(GroundHit.GetComponent()),*GetNameSafe(Surface->GetMaterial(0))));
            return false;
        }
        const double Average=(FPlatformTime::Seconds()-Repeat)/5.;
        const auto Bottom=Probe(Centre,ECC_Pawn);
        TestTrue(TEXT("Walking collision follows the deepening floor"),
            Bottom.GetComponent()==Surface && Bottom.ImpactPoint.Z<After.ImpactPoint.Z-4. &&
            FMath::IsNearlyEqual(Bottom.ImpactPoint.Z,Probe(Centre).ImpactPoint.Z,.1));
        TestTrue(TEXT("The actual floor triangle settles on narrow as well as broad faces"),Bottom.ImpactNormal.Z>.62);
        const auto& Section=*Surface->GetProcMeshSection(0);
        const auto& V=Section.ProcVertexBuffer;
        const auto& F=Section.ProcIndexBuffer;
        TestEqual(TEXT("Repeated strokes reuse refined triangles"),V.Num(),Count);
        double NetCm3=0., CutCm3=0.;
        for (int32 I=0; I<F.Num(); I+=3)
        {
            const auto& A=V[F[I]], &B=V[F[I+1]], &C=V[F[I+2]];
            const double Area=FMath::Abs(FVector::CrossProduct(B.Position-A.Position,C.Position-A.Position).Z)*.5;
            const double Volume=Area*(A.UV3.X+B.UV3.X+C.UV3.X)/3.;
            NetCm3+=Volume;
            CutCm3+=FMath::Max(0.,-Volume);
        }
        AddInfo(FString::Printf(TEXT("Dig at %s: %.1f cm deep, %.1f L displaced, %.4f cm3 imbalance, %.1f ms first / %.1f ms repeat"),
            *Centre.ToString(),Centre.Z-Bottom.ImpactPoint.Z,CutCm3/1000.,NetCm3,First*1000.,Average*1000.));
        TestTrue(TEXT("The slumped heap conserves the cut volume"),CutCm3>15000. && FMath::Abs(NetCm3)<.1);
        TestTrue(TEXT("Loose sand settles instead of stacking six perfectly rigid scoops"),
            Bottom.ImpactPoint.Z>Centre.Z-75.);
        return true;
    };
    if (!CheckBeach(Probe(Meridian::At(Cay.Rim(.2,-4.),.7)))) return false;
    if (!CheckBeach(Probe(Meridian::At(Cay.Rim(2.4,-1.),.2)))) return false;

    // On the six prebuilt islands, exercise conversion from an actual cooked
    // mesh and ensure every one retains the vertices required by the shovel.
    int32 Placed=0;
    bool bDugLongCay=false;
    for (TActorIterator<AStaticMeshActor> It(World); It; ++It)
    {
        UStaticMesh* Mesh=It->GetStaticMeshComponent()->GetStaticMesh();
        if (!Mesh || (!Mesh->GetName().EndsWith(TEXT("Cay")) && Mesh->GetFName()!=TEXT("SM_CloudHead"))) continue;
        ++Placed;
        TestTrue(*Mesh->GetName(),Mesh->bAllowCPUAccess);
        if (Mesh->GetFName()!=TEXT("SM_LongCay")) continue;
        for (int32 Offset=0; Offset<20; ++Offset)
        {
            const FVector Spot=It->GetActorLocation()+FVector(22500.-Offset*200.,0.,80.);
            const auto Ground=Probe(Spot);
            if (Ground.GetActor()!=*It || Ground.ImpactPoint.Z<25. || Ground.ImpactPoint.Z>120.) continue;
            if (!CheckBeach(Ground)) return false;
            bDugLongCay=true;
            break;
        }
    }
    TestEqual(TEXT("All six placed cays are loaded"),Placed,6);
    return TestTrue(TEXT("Long Cay can be dug"),bDugLongCay);
}
#endif
