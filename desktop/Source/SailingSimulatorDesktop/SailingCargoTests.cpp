#if WITH_DEV_AUTOMATION_TESTS
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Components/BoxComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "UnrealClient.h"
#include "SailingFinds.h"
#include "SailingExplorer.h"
#include "SailingDiveBuoy.h"
#include "SailingPlayerController.h"
#include "SailingTrial.h"
#include "Engine/GameInstance.h"
#include "Misc/AutomationTest.h"
#include "SailingWallet.h"

using namespace Sailing::Cargo;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingCargoEconomy, "Sailing.Cargo.Economy",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)
bool FSailingCargoEconomy::RunTest(const FString&)
{
    constexpr int32 Prices[][2] = {{65,40},{65,35},{90,50},{85,50},{120,75},{110,65},{110,65},{155,105},{160,110},
        {140,85},{190,130},{0,380},{0,800},{135,95},{295,215},{320,245},{235,150},{0,415},{540,425},{90,30}};
    static_assert(UE_ARRAY_COUNT(Prices) == ItemCount - int32(EItem::Driftwood));
    for (int32 I = 0; I < UE_ARRAY_COUNT(Prices); ++I)
    {
        const auto& Item = Get(EItem(I + int32(EItem::Driftwood)));
        TestEqual(Item.Name, Item.Buy, Prices[I][0]);
        TestEqual(Item.Name, Item.Sell, Prices[I][1]);
    }
    int32 Recipes = 0;
    for (int32 I = 0; I < ItemCount; ++I)
    {
        const auto* Recipe = RecipeFor(EItem(I));
        if (!Recipe) continue;
        ++Recipes;
        int32 MaterialValue = 0;
        for (const auto& Part : Recipe->Ingredients)
        {
            if (Part.Item == EItem::None) continue;
            int32 Value = Get(Part.Item).Sell * Part.Units;
            if (Part.Alternative != EItem::None) Value = FMath::Max(Value, Get(Part.Alternative).Sell * Part.AlternativeUnits);
            MaterialValue += Value;
        }
        TestTrue(TEXT("Finished piece pays for the gathered ingredients"), Get(Recipe->Output).Sell > MaterialValue);
    }
    TestEqual(TEXT("Five documented workshop recipes"), Recipes, 5);
    TestEqual(TEXT("Standard passage"), TravelFare, 100);
    TestEqual(TEXT("Refill service"), RefillPrice, 70);
    auto* Bag = NewObject<USailingWallet>(NewObject<UGameInstance>(GEngine));
    TestFalse(TEXT("Empty purse cannot buy"), Bag->Buy(EItem::Wire));
    Bag->Add(EItem::Pearl);
    TestEqual(TEXT("Selling one pearl funds a voyage"), Bag->Sell(Bag->Find(EItem::Pearl), false), 800);
    TestFalse(TEXT("Sale-only goods cannot be bought"), Bag->Buy(EItem::Pearl));
    TestTrue(TEXT("Buy a wire"), Bag->Buy(EItem::Wire));
    TestEqual(TEXT("Reselling loses the port spread"), Bag->Sell(Bag->Find(EItem::Wire), false), 105);
    TestTrue(TEXT("Buy an empty reserve"), Bag->Buy(EItem::EmptyFlask));
    TestTrue(TEXT("Pay once to refill"), Bag->SwapCylinder(Bag->Find(EItem::EmptyFlask)));
    TestEqual(TEXT("Refill deducted"), Bag->Balance(), int64(520));
    TestTrue(TEXT("Breathing returns the empty cylinder"), Bag->SwapCylinder(Bag->Find(EItem::FullFlask)));
    TestTrue(TEXT("Buy a passage ticket"), Bag->Buy(EItem::Ticket));
    Bag->PayFare();
    TestEqual(TEXT("Ticket covers one crossing"), Bag->Balance(), int64(430));
    TestEqual(TEXT("Ticket used once"), Bag->Find(EItem::Ticket), INDEX_NONE);
    Bag->PayFare();
    TestEqual(TEXT("Next crossing uses cash"), Bag->Balance(), int64(330));
    TestTrue(TEXT("Spend to just below the next fare"), Bag->Spend(231));
    TestFalse(TEXT("Insufficient balance cannot travel"), Bag->CanTravel());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingCargoCapacity, "Sailing.Cargo.Capacity",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)
bool FSailingCargoCapacity::RunTest(const FString&)
{
    auto* Bag = NewObject<USailingWallet>(NewObject<UGameInstance>(GEngine));
    Bag->Add(EItem::Token);
    Bag->Sell(GearCount, false);
    Bag->Add(EItem::FullFlask);
    Bag->Add(EItem::FullFlask);
    for (int32 I = 0; I < (SlotCount - GearCount - 1) * StackLimit; ++I) Bag->Add(EItem::Fibre);
    TestEqual(TEXT("100 cells filled"), Bag->Occupied(), SlotCount);
    TestFalse(TEXT("Full hold cannot collect a crab"), Bag->AddCrab(ESailingCrab::Shore));
    TestFalse(TEXT("No space for purchase"), Bag->Buy(EItem::Wire));
    TestEqual(TEXT("Failed purchase preserves coins"), Bag->Balance(), int64(380));
    TestFalse(TEXT("Cannot lose an empty flask when there is no slot for it"), Bag->SwapCylinder(GearCount));
    TestEqual(TEXT("Failed exchange keeps the whole stack"), Bag->Slot(GearCount).Count, 2);
    Bag->Take(GearCount);
    TestTrue(TEXT("Last item can exchange in its own cell"), Bag->SwapCylinder(GearCount));
    TestEqual(TEXT("Occupied count remains stable"), Bag->Occupied(), SlotCount);
    TestFalse(TEXT("Equipment stays in the hold"), Bag->Take(0));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingCargoHabitats, "Sailing.Cargo.Habitats",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)
bool FSailingCargoHabitats::RunTest(const FString&)
{
    int32 Shallow[ItemCount]{}, Shore[ItemCount]{};
    for (int32 Seed = 0; Seed < 16000; ++Seed)
    {
        FRandomStream R(Seed), Repeat(Seed);
        const EItem Item = RollFind(ESource::Reef, R);
        if (Item != RollFind(ESource::Reef, Repeat)) { AddError(TEXT("Salvage rerolled")); break; }
        ++Shallow[int32(Item)];
        ++Shore[int32(RollFind(ESource::Beach, R))];
    }
    TestTrue(TEXT("Every shallow wreck can yield ordinary wire or a lost cylinder"),
        Shallow[int32(EItem::Wire)] > 0 && Shallow[int32(EItem::EmptyFlask)] > 0);
    TestEqual(TEXT("Rare tokens need a deep dive"), Shallow[int32(EItem::Token)], 0);
    TestEqual(TEXT("Wire is recovered underwater"), Shore[int32(EItem::Wire)], 0);
    TestEqual(TEXT("No paid tickets wash ashore"), Shore[int32(EItem::Ticket)], 0);
    using namespace Sailing::Seabed;
    int32 Counts[int32(EKind::Count)]{};
    int32 Loot[ItemCount]{};
    for (int32 Y = -Extent; Y < Extent; ++Y)
    for (int32 X = -Extent; X < Extent; ++X)
    {
        const FIntPoint Tile(X,Y);
        const EKind Type = Kind(Tile);
        ++Counts[int32(Type)];
        for (int32 Slot = 0; Slot < FindSlots; ++Slot)
        {
            const FDeposit Find = Deposit(Tile, Type, Slot);
            if (Find.Item == EItem::None) continue;
            ++Loot[int32(Find.Item)];
            const int32 Price = Get(Find.Item).Sell;
            if (Type == EKind::Plain && Price > Get(EItem::Kelp).Sell) AddError(TEXT("High-value loot appeared on exposed flats"));
            if (Type == EKind::Trench && Price < Get(EItem::Token).Sell) AddError(TEXT("Trench reward is beneath its depth tier"));
            if (Type != EKind::Cave && Find.Item == EItem::Pearl) AddError(TEXT("A pearl appeared outside a cave"));
        }
    }
    TestTrue(TEXT("Hollows are more common than trenches"), Counts[int32(EKind::Hollow)] > 4*Counts[int32(EKind::Trench)]);
    TestEqual(TEXT("There are four caves in the playable sea"), Counts[int32(EKind::Cave)], 4);
    TestEqual(TEXT("One black pearl in each cave"), Loot[int32(EItem::Pearl)], 4);
    TSet<const UStaticMesh*> Models;
    for (int32 Index = 0; Index < ItemCount; ++Index)
    {
        if (!Loot[Index] && !Shallow[Index] && !Shore[Index]) continue;
        if (const auto* Model = GetDefault<USailingFinds>()->ModelFor(EItem(Index));
            TestNotNull(Get(EItem(Index)).Name, Model))
        {
            Models.Add(Model);
            TestTrue(TEXT("The find has a solid shape and a material"),
                Model->GetBoundingBox().GetVolume() > 1. && !Model->GetStaticMaterials().IsEmpty());
        }
    }
    TestEqual(TEXT("Every natural and salvaged item has its own mesh"), Models.Num(), 14);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingSeabedTransitions, "Sailing.Cargo.SeabedTransitions",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::NonNullRHI | EAutomationTestFlags::EngineFilter)
bool FSailingSeabedTransitions::RunTest(const FString&)
{
    UWorld* World = GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
    const auto* Player = World ? World->GetFirstPlayerController() : nullptr;
    const auto* Yacht = Player ? Player->GetPawn<ASailingYachtPawn>() : nullptr;
    if (!TestTrue(TEXT("Coral Pass is running"), Yacht && Yacht->HasCoralCoast())) return false;
    auto* Probe = World->SpawnActor<AActor>();
    auto* Capture = NewObject<USceneCaptureComponent2D>(Probe);
    Probe->SetRootComponent(Capture);
    Capture->bCaptureEveryFrame = Capture->bCaptureOnMovement = false;
    Capture->CaptureSource = ESceneCaptureSource::SCS_SceneDepth;
    Capture->PrimitiveRenderMode = ESceneCapturePrimitiveRenderMode::PRM_UseShowOnlyList;
    Capture->FOVAngle = 60.f;
    for (TActorIterator<AActor> It(World); It; ++It)
    {
        TInlineComponentArray<UStaticMeshComponent*> Meshes(*It);
        for (auto* Mesh : Meshes)
        {
            if (!Mesh->GetStaticMesh()) continue;
            const FString Name = Mesh->GetStaticMesh()->GetName();
            if (Name.StartsWith(TEXT("SM_Seabed")) || Name.EndsWith(TEXT("Cay")) || Name == TEXT("SM_CloudHead") ||
                Name == TEXT("SM_ReefShelf") || Name == TEXT("SM_Volcano") || Mesh->ComponentHasTag(TEXT("MeridianEarth")))
                Capture->ShowOnlyComponent(Mesh);
        }
    }
    constexpr int32 Size = 128;
    auto* Target = NewObject<UTextureRenderTarget2D>(Capture);
    Target->RenderTargetFormat = RTF_RGBA16f;
    Target->InitAutoFormat(Size,Size);
    Capture->TextureTarget = Target;
    Capture->RegisterComponent();
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(SeabedTransitions), true, Yacht);
    const auto Transect = [&](const TCHAR* Name, FVector2D Start, FVector2D Finish, double MaxGrade, double MaxBend)
    {
        const int32 Steps = FMath::CeilToInt(FVector2D::Distance(Start,Finish)/.5);
        const double Stride = FVector2D::Distance(Start,Finish)/Steps;
        double LastZ = 0., LastGrade = 0., Peak = 0., Bend = 0.;
        for (int32 I = 0; I <= Steps; ++I)
        {
            const FVector2D XY = FMath::Lerp(Start,Finish,double(I)/Steps)*100.;
            FHitResult Hit;
            if (!World->LineTraceSingleByObjectType(Hit, FVector(XY,0.), FVector(XY,Sailing::Seabed::TraceFloorCm),
                FCollisionObjectQueryParams(ECC_WorldStatic), Query))
            {
                AddError(FString::Printf(TEXT("%s has a hole at %s"), Name, *XY.ToString()));
                return;
            }
            const double Z = Hit.ImpactPoint.Z*.01;
            const double Grade = (Z-LastZ)/Stride;
            if (I > 0) Peak = FMath::Max(Peak,FMath::Abs(Grade));
            if (I > 1) Bend = FMath::Max(Bend,FMath::Abs(Grade-LastGrade));
            LastGrade = Grade;
            LastZ = Z;
        }
        AddInfo(FString::Printf(TEXT("%s: max grade %.3f, max grade change over %.2f m %.3f"), Name, Peak, Stride, Bend));
        TestTrue(FString(Name)+TEXT(" joins without a step or a hard crease"), Peak <= MaxGrade && Bend <= MaxBend);

        // Unproject the actual Metal depth image and compare it to the collision
        // surface the diver and collectibles use, on both sides of the join.
        const FVector Eye((Start+Finish)*50.,100.);
        Capture->SetWorldLocationAndRotation(Eye,FRotator(-90.,0.,0.));
        World->SendAllEndOfFrameUpdates();
        Capture->CaptureScene();
        TArray<FFloat16Color> Pixels;
        Target->GameThread_GetRenderTargetResource()->ReadFloat16Pixels(Pixels,FReadSurfaceDataFlags(RCM_MinMax));
        if (!TestEqual(TEXT("Depth target was read"),Pixels.Num(),Size*Size)) return;
        double Gap = 0.;
        const double HalfView = FMath::Tan(FMath::DegreesToRadians(Capture->FOVAngle*.5));
        for (int32 Y=40; Y<90; Y+=8)
        for (int32 X=40; X<90; X+=8)
        {
            const double D=Pixels[Y*Size+X].R.GetFloat();
            const FVector Point=Eye+D*(Capture->GetForwardVector() +
                Capture->GetRightVector()*((2.*(X+.5)/Size-1.)*HalfView) +
                Capture->GetUpVector()*((1.-2.*(Y+.5)/Size)*HalfView));
            FHitResult Hit;
            if (D > 6000. || !World->LineTraceSingleByObjectType(Hit,FVector(Point.X,Point.Y,0.),
                FVector(Point.X,Point.Y,Sailing::Seabed::TraceFloorCm),FCollisionObjectQueryParams(ECC_WorldStatic),Query))
            { AddError(FString(Name)+TEXT(" has a gap in the rendered floor")); return; }
            Gap=FMath::Max(Gap,FMath::Abs(Point.Z-Hit.ImpactPoint.Z));
        }
        AddInfo(FString::Printf(TEXT("%s: maximum rendered depth error %.1f cm"),Name,Gap));
        TestTrue(FString(Name)+TEXT(" rendered floor matches the collision surface"),Gap < 25.);
    };
    Transect(TEXT("Opening reef to shelf"), {20.,54.}, {20.,83.}, .92, .32);
    Transect(TEXT("Western foot of South Cay above the trench"), {-535.,246.}, {-565.,246.}, .78, .30);
    Transect(TEXT("Outer Cay to the deep floor"), {1193.,-540.}, {1190.,-560.}, .83, .32);
    Transect(TEXT("Rotated offshore tiles"), {-495.,-510.}, {-465.,-510.}, .40, .14);
    Transect(TEXT("Volcanic apron"), {1753.38,-1872.86}, {1776.86,-1867.87}, .55, .25);
    Transect(TEXT("Meridian outer shelf"), {-711.,1521.}, {-695.,1521.}, .55, .25);
    const FTransform Cave = Sailing::Seabed::TilePose({1,-2});
    Transect(TEXT("Cave outcrop to sand"), FVector2D(Cave.TransformPosition({1600.,25.,0.}))*.01,
        FVector2D(Cave.TransformPosition({2800.,25.,0.}))*.01, 1., .42);
    Probe->Destroy();
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingCargoSeabed, "Sailing.Cargo.Seabed",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::NonNullRHI | EAutomationTestFlags::EngineFilter)
bool FSailingCargoSeabed::RunTest(const FString&)
{
    using namespace Sailing::Seabed;
    auto* World = GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
    const auto* Player = World ? World->GetFirstPlayerController() : nullptr;
    auto* Yacht = Player ? Player->GetPawn<ASailingYachtPawn>() : nullptr;
    if (!TestNotNull(TEXT("The Coral Pass world is running"), Yacht)) return false;

    FVector Ground, Up;
    auto DepthOf = [&](FIntPoint Tile, FVector2D Offset, double Top = 420.)
    {
        const FVector2D XY(TilePose(Tile).TransformPosition(FVector(Offset,0.)));
        FName Bed;
        TestTrue(TEXT("The rendered surface has solid collision"), SailingCoastalGround(*Yacht,XY,Ground,Up,Top,&Bed));
        TestEqual(TEXT("The trace hit the intended terrain tile"), Bed, MeshName(Kind(Tile)));
        return -Ground.Z;
    };
    const double Flat = DepthOf({0,-2}, {0.,0.});
    const double Hollow = DepthOf({0,-1}, {0.,0.});
    const double Trench = DepthOf({-1,-1}, {0.,0.});
    TestTrue(TEXT("Plains, hollows and trenches occupy distinct playable depths"),
        Flat >= 2400 && Hollow > Flat+370 && Trench > Hollow+680 && Trench <= 4500);
    const FIntPoint Cave(1,-2);
    const FTransform Pose = TilePose(Cave);
    const FDeposit Pearl = Deposit(Cave, EKind::Cave, 0);
    const FVector2D PearlXY(Pose.TransformPosition(FVector(Pearl.Offset,0.)));
    if (!TestTrue(TEXT("The pearl rests on an upward-facing cave floor"),
        SailingCaveFloor(*Yacht,PearlXY,Ground,Up) && Up.Z > .75)) return false;
    const double InsideDepth = -Ground.Z;
    const FVector Inside = Ground + FVector(0,0,100);
    FHitResult Roof;
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(SailingCaveTest),true,Yacht);
    TestTrue(TEXT("The cave has a solid overhead ceiling"), World->SweepSingleByChannel(Roof,Inside,Inside+FVector(0,0,800),
        FQuat::Identity,ECC_Camera,FCollisionShape::MakeSphere(23.f),Query) && Roof.Normal.Z < -.45 &&
        Roof.ImpactPoint.Z > Ground.Z+250.);

    auto& Diver = Yacht->Explorer();
    Yacht->ToggleExplorer();
    const double MouthDepth = DepthOf(Cave,{-930.,0.});
    const FVector Entry = Pose.TransformPosition({-930.,0.,-MouthDepth+135.});
    Diver.Arrive(*Yacht, Entry, false);
    Diver.SetMovement(FVector2D::ZeroVector,false,false,true);
    Diver.Advance(*Yacht,1.f/60.f);
    Diver.Look(0.,0.);
    const float AimYaw = Pose.Rotator().Yaw;
    Diver.Look(FMath::FindDeltaAngleDegrees(Diver.GetComponentRotation().Yaw,double(AimYaw))/.13,
        -Diver.GetComponentRotation().Pitch/.13);
    for (int32 Step = 0; Step < 150; ++Step)
    {
        Diver.SetMovement({1.,0.},false,false,false);
        Diver.Advance(*Yacht,1.f/60.f);
    }
    Diver.ClearInput();
    const FVector Entered = Pose.InverseTransformPosition(Diver.GetComponentLocation());
    TestTrue(FString::Printf(TEXT("The diver can swim through the mouth under the rock (%s)"), *Entered.ToCompactString()),
        Entered.X > -580. && Entered.Z < -2700.);

    Diver.Arrive(*Yacht, Inside, false);
    Diver.SetMovement(FVector2D::ZeroVector,false,false,true);
    Diver.Advance(*Yacht,1.f/60.f);
    for (int32 Step = 0; Step < 225; ++Step)
    {
        Diver.SetMovement(FVector2D::ZeroVector,false,true,false);
        Diver.Advance(*Yacht,1.f/60.f);
    }
    Diver.ClearInput();
    const FVector Ascent = Diver.GetComponentLocation();
    TestTrue(FString::Printf(TEXT("Swimming up inside the cave stays below the roof (%s)"), *Ascent.ToCompactString()),
        Ascent.Z > Inside.Z + 120. && World->LineTraceTestByChannel(Ascent,Ascent+FVector(0,0,700),ECC_Camera,Query));

    auto* Bag = NewObject<USailingWallet>(NewObject<UGameInstance>(GEngine));
    const FVector LookFrom = Pose.TransformPosition(FVector(Pearl.Offset+FVector2D(-49.,0.),-InsideDepth+68.));
    Diver.Arrive(*Yacht, LookFrom, false);
    Yacht->Finds().Update(*Yacht);
    const FRotator LookAt = (Inside - FVector(0,0,95.) - Diver.GetComponentLocation()).Rotation();
    Diver.SetWorldRotation(LookAt);
    TestFalse(TEXT("The cave pearl is visible and within reach"), Diver.Prompt(*Yacht).IsEmpty());
    Diver.Interact(*Yacht,*Bag);
    TestTrue(TEXT("Aimed pickup takes the cave's pearl"), Bag->Find(EItem::Pearl) != INDEX_NONE);
    Diver.Arrive(*Yacht, LookFrom+FVector(TileCm*3,0,0), false);
    Yacht->Finds().Update(*Yacht);
    Diver.Arrive(*Yacht, LookFrom, false);
    Yacht->Finds().Update(*Yacht);
    Diver.SetWorldRotation(LookAt);
    TestTrue(TEXT("Returning to the cave cannot farm the same pearl"), Diver.Prompt(*Yacht).IsEmpty());
    Yacht->ToggleExplorer();
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingCargoDive, "Sailing.Cargo.Dive",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::NonNullRHI | EAutomationTestFlags::EngineFilter)
bool FSailingCargoDive::RunTest(const FString&)
{
    auto* World = GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
    auto* Player = World ? Cast<ASailingPlayerController>(World->GetFirstPlayerController()) : nullptr;
    auto* Yacht = Player ? Player->GetPawn<ASailingYachtPawn>() : nullptr;
    if (!TestNotNull(TEXT("A yacht on the Coral Pass map"), Yacht)) return false;
    auto* Bag = NewObject<USailingWallet>(NewObject<UGameInstance>(GEngine));
    auto& Diver = Yacht->Explorer();
    Yacht->ToggleExplorer();
    Diver.Arrive(*Yacht, FVector(46200., -15400., 288.), true);
    TestTrue(TEXT("Skipper reaches the quay shop on foot"), Player->AtHarbour(*Yacht));
    UStaticMeshComponent* Wire = nullptr;
    for (int32 Block = 0; Block < 12 && !Wire; ++Block)
    {
        Diver.Arrive(*Yacht, FVector(1400. + Block * 3600., 1500., -160.), false);
        Yacht->Finds().Update(*Yacht);
        TArray<UStaticMeshComponent*> Meshes;
        Yacht->GetComponents(Meshes);
        for (auto* Mesh : Meshes)
        {
            if (Mesh->IsVisible() && Mesh->GetStaticMesh() == Yacht->Finds().ModelFor(EItem::Wire))
            {
                Wire = Mesh;
                break;
            }
        }
    }
    if (TestNotNull(TEXT("Copper wire is a visible mesh on the sea floor"), Wire))
    {
        const FVector Site = Wire->Bounds.Origin;
        const FVector Approach = Site + FVector(-66, 0, 45);
        Diver.Arrive(*Yacht, Approach, false);
        Yacht->Finds().Update(*Yacht);
        const FVector Eye = Diver.GetComponentLocation();
        const FRotator TowardWire = (Site - Eye).Rotation();
        for (const FRotator& Miss : {FRotator(66, TowardWire.Yaw, 0), FRotator(-38, TowardWire.Yaw + 150., 0)})
        {
            Diver.SetWorldRotation(Miss);
            TestTrue(TEXT("Looking up or away hides the salvage prompt"), Diver.Prompt(*Yacht).IsEmpty());
            Diver.Interact(*Yacht, *Bag);
            TestEqual(TEXT("Looking up or away cannot add the wire"), Bag->Find(EItem::Wire), INDEX_NONE);
        }
        Diver.SetWorldRotation(TowardWire);

        auto* Cover = World->SpawnActor<AActor>();
        auto* Wall = NewObject<UBoxComponent>(Cover);
        Cover->SetRootComponent(Wall);
        Wall->InitBoxExtent(FVector(8));
        Wall->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
        Wall->SetCollisionResponseToAllChannels(ECR_Ignore);
        Wall->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
        Wall->RegisterComponent();
        Wall->SetWorldLocation(FMath::Lerp(Eye, Site, .5));
        TestTrue(TEXT("An obstacle hides the salvage prompt"), Diver.Prompt(*Yacht).IsEmpty());
        Diver.Interact(*Yacht, *Bag);
        TestEqual(TEXT("A blocked ray cannot add the wire"), Bag->Find(EItem::Wire), INDEX_NONE);
        Cover->Destroy();

        const FVector Centre=TowardWire.Vector();
        const FVector Right=FRotationMatrix(TowardWire).GetScaledAxis(EAxis::Y);
        const double Lens=FMath::Tan(FMath::DegreesToRadians(83.*.5));
        Diver.SetWorldRotation((Centre+Right*(.44*Lens)).Rotation());
        Diver.Interact(*Yacht,*Bag);
        TestEqual(TEXT("Outside the central pickup ellipse the wire remains in place"),Bag->Find(EItem::Wire),INDEX_NONE);
        Diver.SetWorldRotation((Centre+Right*(.26*Lens)).Rotation());
        TestFalse(TEXT("Underwater salvage within the central ellipse prompts an interaction"),Diver.Prompt(*Yacht).IsEmpty());
        Diver.Interact(*Yacht, *Bag);
        TestTrue(TEXT("Interaction moves the wire into a normal cargo slot"), Bag->Find(EItem::Wire) >= GearCount);
        TestFalse(TEXT("Collected mesh immediately disappears"), Wire->IsVisible());
        Diver.Arrive(*Yacht, Site + FVector(6000, 0, 35), false);
        Yacht->Finds().Update(*Yacht);
        Diver.Arrive(*Yacht, Approach, false);
        Yacht->Finds().Update(*Yacht);
        Diver.SetWorldRotation(TowardWire);
        TestTrue(TEXT("Collected wreckage stays gone on returning"), Diver.Prompt(*Yacht).IsEmpty());
    }
    Diver.EatRation();
    Diver.Arrive(*Yacht, FVector(1400., 1500., -400.), false);
    Diver.Advance(*Yacht, .1f);
    TestTrue(TEXT("Ration timer counts down in water"), Diver.RationRemaining() < RationSeconds);
    const float Remaining = Diver.RationRemaining();
    Diver.Arrive(*Yacht, FVector(46200., -15400., 288.), true);
    Diver.Advance(*Yacht, .1f);
    TestEqual(TEXT("Ration time is preserved ashore"), Diver.RationRemaining(), Remaining);
    Diver.Arrive(*Yacht, FVector(1400., 1500., -400.), false);
    for (int32 Step = 0; Step < 610 && Diver.RationRemaining() > 0.f; ++Step) Diver.Advance(*Yacht, .1f);
    TestEqual(TEXT("The ration expires after its swimming time"), Diver.RationRemaining(), 0.f);
    Yacht->ToggleExplorer();
    FSailingChart Chart;
    Chart.SetWaypoint(FVector2D(100., 100.), *Yacht);
    TestTrue(TEXT("A named personal buoy can be deployed"), Chart.DeployBuoy(*Yacht, TEXT("Copper reef")));
    if (auto* Buoy = Chart.NearbyBuoy(*Yacht))
    {
        TestEqual(TEXT("Marker retains its own name"), Buoy->SiteName, FString(TEXT("Copper reef")));
        Chart.RecoverBuoy(*Buoy);
        TestNull(TEXT("Recovered marker is removed"), Chart.NearbyBuoy(*Yacht));
    }
    else AddError(TEXT("Deployed buoy was not alongside the yacht"));
    TestTrue(TEXT("Recovering a buoy preserves the separate navigation waypoint"), Chart.HasWaypoint());
    return true;
}
#endif
