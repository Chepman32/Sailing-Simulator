#if WITH_DEV_AUTOMATION_TESTS
#include "Camera/PlayerCameraManager.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/Engine.h"
#include "GameFramework/HUDHitBox.h"
#include "InputKeyEventArgs.h"
#include "Slate/SceneViewport.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/ScopeExit.h"
#include "SailingArchipelago.h"
#include "SailingCollection.h"
#include "SailingPortBalance.h"
#include "SailingPhonePhotos.h"
#include "SailingExplorer.h"
#include "SailingFinds.h"
#include "SailingIslandCoast.h"
#include "SailingJetSki.h"
#include "SailingVoyageSound.h"
#include "Components/AudioComponent.h"
#include "Sound/SoundWave.h"
#include "SailingMegaIsland.h"
#include "SailingPlayerController.h"
#include "SailingPortState.h"
#include "SailingLocalization.h"
#include "Kismet/GameplayStatics.h"
#include "SailingTrial.h"
#include "SailingWallet.h"

namespace
{
void CaptureInteraction(ASailingPlayerController& Player,UWorld& World,const TCHAR* Name)
{
    FString Directory;
    if (!FParse::Value(FCommandLine::Get(),TEXT("SailingInteractionShots="),Directory)) return;
    if (Player.PlayerCameraManager) Player.PlayerCameraManager->UpdateCamera(1.f/60.f);
    FScreenshotRequest::RequestScreenshot(FPaths::Combine(Directory,Name),true,false);
    World.GetGameViewport()->GetGameViewport()->Draw(false);
}

bool CompareLaunchAtShipwright(FAutomationTestBase& Test, ASailingPlayerController& Player,
    ASailingYachtPawn& Yacht, ASailingJetSki& Launch)
{
    auto& Explorer=Yacht.Explorer();
    auto& World=*Yacht.GetWorld();
    const FVector2D Berth=FVector2D(Launch.GetActorLocation())*.01;
    const FVector2D OpenWater=Berth+FVector2D(-18.,-68.);
    const double Heading=FMath::RadiansToDegrees(Launch.Drive().YawRad);
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(ShipwrightRoute),true,&Yacht);
    const auto PierAt=[&](FVector Point, FHitResult& Hit)
    {
        return World.LineTraceSingleByChannel(Hit,Point+FVector(0,0,200),Point-FVector(0,0,160),ECC_Visibility,Query)
            && Hit.GetComponent() && Hit.GetComponent()->ComponentHasTag(TEXT("ClimbablePierDeck"));
    };
    FHitResult Pier;
    if (!Test.TestTrue(TEXT("The launch has a real pier edge alongside its berth"),
        PierAt(Launch.Seat()+FVector(244.,0.,0.),Pier))) return false;

    const auto Key=[&](const FKey& Input,bool bDown)
    {
        Player.InputKey(FInputKeyEventArgs::CreateSimulated(Input,bDown ? IE_Pressed : IE_Released,bDown ? 1.f : 0.f));
    };
    const auto Tap=[&](const FKey& Input){ Key(Input,true); Key(Input,false); };
    const auto Step=[&](ASailingJetSki& Boat, int32 Frames)
    {
        constexpr float Dt=1.f/60.f;
        for (int32 Frame=0; Frame<Frames; ++Frame)
        {
            Player.PlayerTick(Dt);
            Boat.Advance(Yacht,Dt);
            Explorer.Advance(Yacht,Dt);
        }
    };
    const auto Board=[&](ASailingJetSki& Boat)
    {
        const FString Prompt=Explorer.Prompt(Yacht);
        Tap(EKeys::E);
        return Test.TestTrue(FString::Printf(TEXT("E boards %s (prompt: %s)"),Boat.VesselName(),*Prompt),
            Explorer.MountedJetSki()==&Boat);
    };
    const auto BoardFromWater=[&](ASailingJetSki& Boat)
    {
        const double OffsetCm=Boat.IsHarbourLaunch() ? 280. : 360.;
        const FVector2D Swim=FVector2D(Boat.Seat()+Boat.GetActorRightVector().GetSafeNormal2D()*OffsetCm)*.01;
        Explorer.Arrive(Yacht,FVector(Swim,Yacht.RenderedSurfaceHeightM(Swim))*100.,false);
        return Board(Boat);
    };
    const auto Landing=[&]() -> const TCHAR*
    {
        if (Explorer.Mode()==ESkipperMode::Swim) return TEXT("swim");
        if (Explorer.Mode()!=ESkipperMode::Shore) return TEXT("still aboard");
        FHitResult Footing;
        return PierAt(Explorer.ShoreFooting(),Footing) ? TEXT("pier deck") : TEXT("standing in shallows");
    };

    const auto Ride=[&](ASailingJetSki& Boat)
    {
        Explorer.Arrive(Yacht,Pier.ImpactPoint,true);
        if (Boat.IsHarbourLaunch())
        {
            // On the pier E boards from the side. Aiming at the wheel is an
            // onboard interaction and the windscreen can occlude it from here.
            const FString BoardPrompt=FCString::Stricmp(Sailing::Localization::ActiveLanguage().Code,TEXT("ru"))==0 ?
                TEXT("E   Сесть в транспорт") : TEXT("E   Board vessel");
            Test.TestTrue(TEXT("The equipped launch is boardable beside its console"),
                Boat.HasNavigationDisplay() && Explorer.Prompt(Yacht)==BoardPrompt);
        }
        if (!Board(Boat)) return false;
        FString LaunchShot;
        if (Boat.IsHarbourLaunch() && FParse::Value(FCommandLine::Get(),TEXT("SailingLaunchShot="),LaunchShot))
        {
            Player.InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::MouseY,IE_Axis,-220.f));
            Step(Boat,1);
            if (Player.PlayerCameraManager) Player.PlayerCameraManager->UpdateCamera(1.f/60.f);
            FScreenshotRequest::RequestScreenshot(LaunchShot,false,false);
            World.GetGameViewport()->Viewport->Draw(false);
            Tap(EKeys::R);
        }
        Tap(EKeys::E);
        Step(Boat,12);
        const FString BerthLanding=Landing();
        Test.AddInfo(FString::Printf(TEXT("%s, E at berth: %s"),Boat.VesselName(),*BerthLanding));
        Test.TestEqual(FString::Printf(TEXT("%s dismount at the Shipwright pier"),Boat.VesselName()),
            BerthLanding,FString(TEXT("pier deck")));
        if (!Board(Boat)) return false;

        const FVector Start=Boat.GetActorLocation();
        Key(EKeys::W,true);
        Step(Boat,72);
        const double Speed=Boat.Drive().SpeedMps();
        Test.TestTrue(TEXT("The craft can accelerate past open-water dismount speed"),Speed>2.3);
        Step(Boat,144);
        Key(EKeys::W,false);
        const FVector Stop=Boat.GetActorLocation();
        const double Travel=FVector::DistXY(Start,Stop)*.01;
        Test.TestTrue(TEXT("W drives to the shallow limit with water still under the hull"),
            Travel>5. && Boat.Drive().SpeedMps()<.2 && Boat.HasWaterClearance() &&
            !Boat.CanArrive(Yacht,FVector2D(Stop)*.01+Boat.Drive().Bow()));

        Tap(EKeys::E);
        Step(Boat,12);
        Test.AddInfo(FString::Printf(TEXT("%s, %.2f m to hull stop, %.2f m/s after 1.2 s, E at shallows: %s"),
            Boat.VesselName(),Travel,Speed,Landing()));
        if (!Test.TestTrue(TEXT("E gets the rider out at the shallow stop"),!Explorer.MountedJetSki()) || !Board(Boat)) return false;

        Key(EKeys::S,true);
        Step(Boat,108);
        const double Backed=FVector::DistXY(Stop,Boat.GetActorLocation())*.01;
        const double BeforeTurn=Boat.Drive().YawRad;
        Key(EKeys::D,true);
        Step(Boat,30);
        Key(EKeys::D,false);
        Key(EKeys::S,false);
        const double Turn=FMath::RadiansToDegrees(FMath::UnwindRadians(Boat.Drive().YawRad-BeforeTurn));
        Test.TestTrue(TEXT("S backs the craft clear and D steers under reverse thrust"),Backed>1. && Turn < -15.);
        Test.AddInfo(FString::Printf(TEXT("%s, S backed %.2f m, S+D turned %.1f degrees"),Boat.VesselName(),Backed,Turn));
        Tap(EKeys::T);
        return true;
    };
    if (!Ride(Launch)) return false;
    Launch.Arrive(Yacht,OpenWater+FVector2D(-18.,0.));
    if (!BoardFromWater(Launch)) return false;
    Tap(EKeys::E);
    if (!Test.TestEqual(TEXT("E still lets the rider swim when the launch is in open water"),
        FString(Landing()),FString(TEXT("swim")))) return false;

    ASailingJetSki* Ski=nullptr;
    for (const auto& Boat : Yacht.JetSkis())
        if (Boat && Boat->BerthName()==TEXT("Volcano")) { Ski=Boat; break; }
    if (!Test.TestTrue(TEXT("The comparison ski can start in open water"),Ski && Ski->CanArrive(Yacht,OpenWater))) return false;
    Ski->Arrive(Yacht,OpenWater);
    if (!BoardFromWater(*Ski)) return false;
    Key(EKeys::W,true);
    Key(EKeys::A,true);
    const auto HeadingError=[&](){ return FRotator::NormalizeAxis(FMath::RadiansToDegrees(Ski->Drive().YawRad)-Heading); };
    for (int32 Frame=0; Frame<120 && FMath::Abs(HeadingError())>1.8; ++Frame) Step(*Ski,1);
    Key(EKeys::A,false);
    Key(EKeys::W,false);
    if (!Test.TestTrue(FString::Printf(TEXT("Ski heading is within 1.8 degrees of the launch (error %.2f)"),HeadingError()),
        FMath::Abs(HeadingError())<=1.8)) return false;
    Tap(EKeys::T);
    Ski->Arrive(Yacht,Berth);
    return Test.TestTrue(TEXT("The comparison ski has water clearance from the same berth"),Ski->HasWaterClearance()) && Ride(*Ski);
}
}

// Run each shore in a separate volatile Coral Pass process so both start at the helm.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingFieldWalk,"SailingProbe.FieldWalk",
    EAutomationTestFlags::ClientContext|EAutomationTestFlags::NonNullRHI|EAutomationTestFlags::PerfFilter)

bool FSailingFieldWalk::RunTest(const FString&)
{
    if (!FParse::Param(FCommandLine::Get(),TEXT("SailingMeridianVolatile")))
    {
        AddError(TEXT("Field walk requires an isolated -SailingMeridianVolatile session."));
        return false;
    }
    auto* World=GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
    auto* Player=World ? Cast<ASailingPlayerController>(World->GetFirstPlayerController()) : nullptr;
    auto* Yacht=Player ? Player->GetPawn<ASailingYachtPawn>() : nullptr;
    if (!Yacht || !Yacht->Meridian() || !World->GetMapName().EndsWith(TEXT("CoralPass"))) return false;
    auto& Diver=Yacht->Explorer();
    auto& Island=*Yacht->Meridian();
    auto& Wallet=*World->GetGameInstance()->GetSubsystem<USailingWallet>();
    if (!TestTrue(TEXT("Fresh helm and wallet"),!Diver.Away() && Wallet.Balance()==1000)) return false;
    const auto Tap=[&](FKey Key)
    {
        Player->InputKey(FInputKeyEventArgs::CreateSimulated(Key,IE_Pressed,1));
        Player->InputKey(FInputKeyEventArgs::CreateSimulated(Key,IE_Released,0));
    };
    if (FParse::Param(FCommandLine::Get(),TEXT("SailingFieldCompareLaunch")))
    {
        // The driving comparison starts after ownership and leaves the wallet alone.
        Island.InitFieldCollection(Wallet);
        Island.Economy->State.bWorkboat=true;
        Island.Advance(*Yacht,.1f);
        for (const auto& Boat : Yacht->JetSkis())
            if (Boat && Boat->IsHarbourLaunch())
            {
                if (!TestTrue(TEXT("Purchased launch starts in navigable water"),Boat->HasWaterClearance())) return false;
                Tap(EKeys::T);
                const bool bPassed=CompareLaunchAtShipwright(*this,*Player,*Yacht,*Boat);
                return TestEqual(TEXT("The driving comparison moves no credits"),Wallet.Balance(),int64(1000)) && bPassed;
            }
        AddError(TEXT("The owned launch did not appear at Shipwright Cay."));
        return false;
    }
    Tap(EKeys::T);
    constexpr float Dt=.04f;
    for (int32 I=0; I<100 && Diver.Mode()==ESkipperMode::Leap; ++I) Diver.Advance(*Yacht,Dt);
    const bool West=FParse::Param(FCommandLine::Get(),TEXT("SailingFieldWest"));
    const auto& Cay=Sailing::Islands::FirstStop(EMeridianService::Port);
    const double StartAngle=West ? -1.99 : -1.25;
    const double Turn=West ? -.2 : .2;
    uint32 Recorded=0, SampleMask=0;
    int32 SamplePay=0;
    int32 Collected=0,Missed=0,Steps=0;
    double WalkM=0.,SwimM=0.,Deepest=0.;
    TSet<FIntVector> Examined;
    bool Continuing=false,PhoneBought=false,ThreePaid=false,FourthPaid=false;
    const bool Phone=FParse::Param(FCommandLine::Get(),TEXT("SailingFieldPhone"));
    const bool Recover=FParse::Param(FCommandLine::Get(),TEXT("SailingFieldRecover"));
    const bool Tutorial=FParse::Param(FCommandLine::Get(),TEXT("SailingFieldTutorial"));
    const auto ReloadProgress=[&](USailingPortSave* Profile)
    {
        TArray<uint8> Bytes;
        if (!TestTrue(TEXT("Serialize the temporary profile"),UGameplayStatics::SaveGameToMemory(Profile,Bytes))) return false;
        auto* Saved=Cast<USailingPortSave>(UGameplayStatics::LoadGameFromMemory(Bytes));
        if (!TestTrue(TEXT("Reload valid progress and wallet"),Saved && Saved->State.Valid() &&
            Wallet.RestoreSnapshot(Saved->Balance,Saved->Cargo))) return false;
        Island.Economy=Saved;
        return true;
    };
    const FString OrderHint=Sailing::Localization::String(TEXT("Ready · Select to send"));
    const auto TeachesNacreOrder=[&] { return Island.PhoneRows(0,Wallet)[2].EndsWith(OrderHint); };
    const auto StoreKey=[&](FKey Key)
    {
        Tap(EKeys::I);
        Tap(EKeys::Three);
        Tap(Key);
        Tap(EKeys::I);
    };
    const auto SurfaceForPhone=[&]()
    {
        // The real handset stays pocketed at depth. Rise without moving
        // to a different patch before using the store or sending an order.
        for (int32 I=0; I<600 && FPhonePhotos::Submerged(*Player,*Yacht); ++I)
        {
            Diver.SetMovement(FVector2D::ZeroVector,false,true,false);
            Diver.Advance(*Yacht,Dt);
        }
        Diver.ClearInput();
        return TestFalse(TEXT("The swimmer surfaced before opening the phone"),FPhonePhotos::Submerged(*Player,*Yacht));
    };
    const auto CheckPurchases=[&]()
    {
        using namespace Sailing::Collection;
        using namespace Sailing::Balance;
        if (!Continuing || Yacht->Meridian()->HasSonar() || FPhonePhotos::Submerged(*Player,*Yacht)) return;
        if (Phone && !PhoneBought && Wallet.Balance()>=PhonePrice)
        {
            const int64 Before=Wallet.Balance();
            if (Tutorial)
                TestTrue(TEXT("The base phone points to Store when an upgrade is affordable"),
                    Island.PhoneRows(0,Wallet).Last()==Sailing::Localization::String(Before>=SonarPrice ?
                        TEXT("Sonar available · 3 Store") : TEXT("Survey Phone available · 3 Store")));
            StoreKey(EKeys::Four);
            PhoneBought=TestEqual(TEXT("Buy survey handset"),Wallet.Balance(),Before-PhonePrice);
        }
        if (PhoneBought && Wallet.Find(Sailing::Cargo::EItem::FullFlask)==INDEX_NONE && Wallet.Balance()>=Sailing::Cargo::Get(Sailing::Cargo::EItem::FullFlask).Buy)
        {
            StoreKey(EKeys::Seven);
            TestTrue(TEXT("Buy the optional reserve cylinder"),Wallet.Find(Sailing::Cargo::EItem::FullFlask)!=INDEX_NONE);
        }
        if (PhoneBought && SurveyPairs(Recorded)>=3 && (!ThreePaid || (!FourthPaid && SurveyPairs(Recorded)>=4 && Wallet.Balance()<SonarPrice)))
        {
            const int64 Before=Wallet.Balance();
            Tap(EKeys::I);
            Tap(EKeys::One);
            Tap(EKeys::Seven);
            const int64 After=Wallet.Balance();
            AddInfo(FString::Printf(TEXT("Report pairs %d, wallet %lld -> %lld"),SurveyPairs(Recorded),Before,After));
            TestEqual(TEXT("Earn only the newly matched field reports"),After-Before,int64((SurveyPairs(Recorded)-(ThreePaid ? 3 : 0))*SurveyPairCredit));
            ThreePaid=true;
            FourthPaid=SurveyPairs(Recorded)>=4;
            Tap(EKeys::Seven);
            TestEqual(TEXT("Report cannot pay twice"),Wallet.Balance(),After);
            Tap(EKeys::I);
        }
        if ((!Phone || (ThreePaid && Wallet.Find(Sailing::Cargo::EItem::FullFlask)!=INDEX_NONE)) && Wallet.Balance()>=SonarPrice)
        {
            const int64 Before=Wallet.Balance();
            if (Recover)
            {
                Tap(EKeys::Q);
                TestTrue(TEXT("Q opens the chart before fitting sonar"),Player->GetPanel()==ESailingPanel::Chart);
                for (int32 I=0; I<UE_ARRAY_COUNT(Sailing::Meridian::Outposts); ++I)
                    TestFalse(TEXT("Unfitted sonar reveals no signal"),Yacht->Meridian()->SurveyLocation(I).IsSet());
                Tap(EKeys::Q);
            }
            if (Recover)
            {
                Tap(EKeys::I);
                Tap(EKeys::Three);
                Tap(EKeys::Five);
                Tap(EKeys::Q);
                auto* View=World->GetGameViewport()->GetGameViewport();
                Yacht->Meridian()->Advance(*Yacht,.1f);
                FString Screenshot;
                if (FParse::Value(FCommandLine::Get(),TEXT("SailingSonarChartShot="),Screenshot))
                    FScreenshotRequest::RequestScreenshot(Screenshot,false,false);
                View->Draw(false);
                if (TestTrue(TEXT("The key on the sonar receipt opens the chart directly from the store"),
                    Player->GetPanel()==ESailingPanel::Chart))
                {
                    const auto& Chart=Player->ChartView();
                    const auto* HUD=CastChecked<ASailingTrialHUD>(Player->GetHUD());
                    const double Scale=HUD->InputScale();
                    const FVector2D Size(View->GetSizeXY());
                    const auto Plot=FSailingChart::Plot(Size/Scale);
                    const auto Contact=Yacht->Meridian()->SurveyLocation(0);
                    if (TestTrue(TEXT("Long Cay has a chart contact"),Contact.IsSet()))
                    {
                        const FVector2D Delta=FVector2D(*Contact)*.01-Chart.Center;
                        const FVector2D Point=Plot.GetCenter()+FVector2D(Delta.Y,-Delta.X)/Chart.MetersPerPixel;
                        if (TestTrue(TEXT("Long Cay signal is on the first map at normal zoom"),Plot.IsInside(Point)))
                        {
                            const FGeometry Geometry=FGeometry::MakeRoot(Size,FSlateLayoutTransform());
                            const FPointerEvent Click(0,Point*Scale,Point*Scale,{EKeys::LeftMouseButton},EKeys::LeftMouseButton,0,{});
                            View->OnMouseButtonDown(Geometry,Click);
                            View->OnMouseButtonUp(Geometry,Click);
                            TestEqual(TEXT("One click on the contact sets the sonar course"),Chart.WaypointLabel(),FString(TEXT("Sonar contact")));
                        }
                    }
                }
                Tap(EKeys::Escape);
            }
            else StoreKey(EKeys::Five);
            TestTrue(TEXT("Fit sonar through the normal store"),Yacht->Meridian()->HasSonar());
            TestEqual(TEXT("Pay for sonar"),Wallet.Balance(),Before-SonarPrice);
            AddInfo(FString::Printf(TEXT("Sonar bought at coast %d, reef %d; wallet %lld -> %lld"),
                Count(Recorded,EHabitat::Coast),Count(Recorded,EHabitat::Reef),Before,Wallet.Balance()));
        }
    };
    const auto Move=[&](double Bearing,double Pitch,double LookYaw,double Forward,bool Down)
    {
        const FRotator View=Diver.GetComponentRotation();
        Diver.Look(FMath::FindDeltaAngleDegrees(View.Yaw,LookYaw)/.13,(Pitch-View.Pitch)/.13);
        const double Local=FMath::DegreesToRadians(Bearing-LookYaw);
        const bool Rise=Diver.AirFraction()<.32f;
        Diver.SetMovement(Forward*FVector2D(FMath::Cos(Local),FMath::Sin(Local)),false,Rise,Down && !Rise);
        const auto Prev=Diver.GetComponentLocation();
        Diver.Advance(*Yacht,Dt);
        Yacht->Finds().Update(*Yacht);
        const double Metres=FVector::Dist2D(Prev,Diver.GetComponentLocation())*.01;
        if (Diver.Mode()==ESkipperMode::Shore) WalkM+=Metres;
        if (Diver.Mode()==ESkipperMode::Swim) SwimM+=Metres;
        Deepest=FMath::Max(Deepest,double(Diver.DepthM()));
        ++Steps;
    };
    // A short-range visibility proxy. Select by distance, sight line and camera cone only.
    // The controller never steers toward a hidden mesh or chooses a missing journal type.
    const auto InspectView=[&]()
    {
        UStaticMeshComponent* Best=nullptr;
        double Range=500.;
        const auto Eye=Diver.GetComponentLocation();
        TInlineComponentArray<UStaticMeshComponent*> Meshes(Yacht);
        for (auto* Mesh : Meshes)
        {
            if (!Mesh->IsVisible() || !Mesh->GetName().StartsWith(TEXT("CoastalFind"))) continue;
            const auto Site=Mesh->Bounds.Origin;
            const auto Ray=Site-Eye;
            const double D=Ray.Size();
            if (D>Range || D<1. || FVector::DotProduct(Diver.GetForwardVector(),Ray/D)<.78 ||
                Mesh->Bounds.SphereRadius/D<.01 || Examined.Contains(FIntVector(Site))) continue;
            if (World->LineTraceTestByChannel(Eye,Site,ECC_Visibility,FCollisionQueryParams(SCENE_QUERY_STAT(FieldWalkSight),true))) continue;
            Best=Mesh;
            Range=D;
        }
        if (!Best) return;
        const auto Site=Best->Bounds.Origin;
        Examined.Add(FIntVector(Site));
        const UStaticMesh* Model=Best->GetStaticMesh();
        for (int32 Attempt=0; Attempt<100; ++Attempt)
        {
            const auto Ray=Site-Diver.GetComponentLocation();
            const auto Aim=Ray.Rotation();
            const bool Near=Ray.Size2D()<95.;
            Move(Aim.Yaw,FMath::Clamp(Aim.Pitch,-84.,84.),Aim.Yaw,Near ? 0. : .55,
                Diver.Mode()==ESkipperMode::Swim && Ray.Z < -90.);
            if (!Best->IsVisible() || Best->GetStaticMesh()!=Model || !Best->Bounds.Origin.Equals(Site,1.)) break;
            if (Diver.Prompt(*Yacht).IsEmpty()) continue;
            Tap(EKeys::E);
            if (!Best->IsVisible())
            {
                ++Collected;
                for (const auto& Entry : Sailing::Collection::Catalog())
                    if (Yacht->Finds().ModelFor(Entry.Item)==Model)
                    {
                        const auto Bit=Sailing::Collection::ItemBit(Entry.Item);
                        if (!(Recorded&Bit)) AddInfo(FString::Printf(TEXT("%s new type %s; wallet %lld"),
                            Continuing ? TEXT("Continuation") : TEXT("Start"),Sailing::Cargo::Get(Entry.Item).Name,Wallet.Balance()));
                        if (Tutorial && !Recorded)
                        {
                            Tap(EKeys::I);
                            TestEqual(TEXT("The first actual beach pickup explains the collection"),
                                Island.PhoneRows(0,Wallet).Last(),
                                Sailing::Localization::String(TEXT("First find logged · New types earn credits · Choose 2 Collection")));
                            Tap(EKeys::Two);
                            TestTrue(TEXT("2 opens Collection with the beach pickup"),
                                Player->GetPanel()==ESailingPanel::Phone && Player->GetPhonePage()==1 &&
                                Island.PhoneRows(1,Wallet)[0].Contains(TEXT("1/8")));
                            Tap(EKeys::I);
                        }
                        Recorded|=Bit;
                        SamplePay+=Sailing::Collection::RecordSample(Entry.Item,Recorded,SampleMask);
                    }
                CheckPurchases();
                return;
            }
        }
        ++Missed;
        AddInfo(FString::Printf(TEXT("Uncollected sighting at %s, eye %s, mode %d"),*Site.ToCompactString(),
            *Diver.GetComponentLocation().ToCompactString(),int32(Diver.Mode())));
    };
    const auto Go=[&](FVector Dest,bool Search,bool Dive)
    {
        for (int32 I=0; I<3000; ++I)
        {
            const FVector Ray=Dest-Diver.GetComponentLocation();
            if (Ray.Size2D()<130.) return true;
            const double Heading=Ray.Rotation().Yaw;
            const double Scan=Search ? 26.*FMath::Sin(Steps*.05) : 0.;
            const bool Submerge=Dive && Diver.Mode()==ESkipperMode::Swim;
            Move(Heading,Submerge ? -32. : Search ? -24. : 0.,Heading+Scan,1.,Submerge);
            if (Search && I%5==0) InspectView();
        }
        AddError(FString::Printf(TEXT("Stopped before %s at %s, mode %d"),*Dest.ToCompactString(),
            *Diver.GetComponentLocation().ToCompactString(),int32(Diver.Mode())));
        return false;
    };
    const auto Rim=[&](double Angle,double Offshore){ return Sailing::Meridian::At(Cay.Rim(Angle,Offshore)); };
    if (!West && !Go(Sailing::Meridian::At(Cay.Pier()+FVector2D(18.,-18.)),false,false)) return false;
    if (!Go(Rim(StartAngle,-4.),false,false)) return false;
    if (!TestTrue(TEXT("Reach the beach on foot after swimming from the yacht"),Diver.Mode()==ESkipperMode::Shore)) return false;
    for (int32 Leg=1; Leg<=8; ++Leg)
        if (!Go(Rim(StartAngle+Turn*Leg,-4.),true,false)) return false;
    using namespace Sailing::Collection;
    AddInfo(FString::Printf(TEXT("Beach: %.0f m walked, %d finds, %d coast types"),WalkM,Collected,Count(Recorded,EHabitat::Coast)));
    for (int32 Leg=8; Leg>=0; --Leg)
        if (!Go(Rim(StartAngle+Turn*Leg,West ? 14. : 10.),true,true)) return false;
    Diver.ClearInput();
    AddInfo(FString::Printf(TEXT("%s: walked %.0f m, swam %.0f m (including landing), depth %.1f m, sightings %d, pickups %d, missed %d, coast %d, reef %d, wallet %lld"),
        West ? TEXT("West") : TEXT("East"),WalkM,SwimM,Deepest,Examined.Num(),Collected,Missed,
        Count(Recorded,EHabitat::Coast),Count(Recorded,EHabitat::Reef),Wallet.Balance()));
    FString Branch;
    if (West && FParse::Value(FCommandLine::Get(),TEXT("SailingFieldContinue="),Branch))
    {
        TArray<int32> Cargo;
        Wallet.ReadSnapshot(Cargo);
        AddInfo(FString::Printf(TEXT("Checkpoint: journal %u, cargo CRC %u, wallet %lld"),Recorded,
            FCrc::MemCrc32(Cargo.GetData(),Cargo.Num()*sizeof(int32)),Wallet.Balance()));
        if (!TestTrue(TEXT("Matched western checkpoint"),Count(Recorded,EHabitat::Coast)==3 &&
            Count(Recorded,EHabitat::Reef)==2 && SamplePay>=CoastBatch && Wallet.Balance()==2020+SamplePay)) return false;
        if (Tutorial)
        {
            if (!TestTrue(TEXT("The western shore left real nacre in the hold"),
                Wallet.Find(Sailing::Cargo::EItem::Nacre)!=INDEX_NONE)) return false;
            if (!TestTrue(TEXT("Save the current hold to the temporary checkpoint"),Island.SaveFieldInventory(Wallet))) return false;
            USailingPortSave* Checkpoint=Island.Economy;
            auto* Legacy=DuplicateObject(Checkpoint,&Island);
            Legacy->Schema=1;
            Legacy->State.FieldJournal=0;
            Legacy->State.SampleBatch=0;
            if (!ReloadProgress(Legacy)) return false;
            TestTrue(TEXT("A schema 1 profile with untracked cargo sees its ready order"),
                Island.Economy->State.FieldJournal==0 && TeachesNacreOrder());
            Island.Economy->State.FieldJournal=ItemBit(Sailing::Cargo::EItem::Nacre);
            TestTrue(TEXT("An order can be ready after only one recorded find type"),TeachesNacreOrder());

            if (!ReloadProgress(Checkpoint) || !SurfaceForPhone()) return false;
            Tap(EKeys::I);
            Tap(EKeys::One);
            TestTrue(TEXT("Reopening the actual checkpoint shows the ready order"),TeachesNacreOrder());
            const int64 BeforeOrder=Wallet.Balance();
            Tap(EKeys::Six);
            TestEqual(TEXT("6 ships the naturally collected nacre and pays the usual reward"),Wallet.Balance(),BeforeOrder+900);
            TestEqual(TEXT("After payment the first upgrade is within reach"),
                Island.PhoneRows(0,Wallet).Last(),
                Sailing::Localization::String(TEXT("Survey Phone available · 3 Store")));
            TestFalse(TEXT("The submission tip is gone after payment"),TeachesNacreOrder());
            AddInfo(FString::Printf(TEXT("Tutorial order: natural nacre, wallet %lld -> %lld"),BeforeOrder,Wallet.Balance()));
            Tap(EKeys::I);
        }
        Continuing=true;
        CheckPurchases();
        if (Branch==TEXT("Pier"))
        {
            // Cross offshore of the pier, then walk the beach on its far side.
            if (!Go(Sailing::Meridian::At(Cay.Pier()+FVector2D(15.,-16.)),false,false) ||
                !Go(Rim(-1.25,-5.),true,false)) return false;
            for (int32 I=1; I<=10; ++I) if (!Go(Rim(-1.25+.2*I,-5.),true,false)) return false;
            for (int32 I=10; I>=0; --I) if (!Go(Rim(-1.25+.2*I,10.),true,true)) return false;
        }
        else if (Branch==TEXT("Headland"))
        {
            // Follow the outer shallows around the western headland, land beyond the first beach.
            for (int32 I=0; I<=12; ++I) if (!Go(Rim(StartAngle-.2*I,21.),true,true)) return false;
            for (int32 I=12; I<=22; ++I) if (!Go(Rim(StartAngle-.2*I,-7.),true,false)) return false;
        }
        else return false;
        if (!SurfaceForPhone()) return false;
        CheckPurchases();
        AddInfo(FString::Printf(TEXT("End %s: coast %d, reef %d, wallet %lld, sonar %d, misses %d"),
            *Branch,Count(Recorded,EHabitat::Coast),Count(Recorded,EHabitat::Reef),Wallet.Balance(),Yacht->Meridian()->HasSonar(),Missed));
        TestTrue(TEXT("Two field sets and sonar reached by normal play"),Count(Recorded,EHabitat::Coast)>=4 &&
            Count(Recorded,EHabitat::Reef)>=3 && Yacht->Meridian()->HasSonar());
    }
    if (Recover)
    {
        if (!TestTrue(TEXT("Recover after buying sonar on the field route"),Island.HasSonar())) return false;
        if (Tutorial)
            TestEqual(TEXT("The Store still tells owners how to open the sonar chart"),
                Island.PhoneRows(2,Wallet)[1],Sailing::Localization::String(TEXT("Sonar · Owned · Q Chart")));
        Island.Advance(*Yacht,.1f);
        FVector Target;
        int32 Nearest=INDEX_NONE;
        double Distance=MAX_dbl;
        int32 Charted=0;
        for (int32 I=0; I<UE_ARRAY_COUNT(Sailing::Meridian::Outposts); ++I)
        {
            if (const auto Site=Island.SurveyLocation(I))
            {
                ++Charted;
                FVector Ground,Normal;
                TestTrue(TEXT("Each contact is on open submerged terrain"),
                    SailingCoastalGround(*Yacht,FVector2D(*Site),Ground,Normal,30000.) &&
                    Ground.Z < -200. && FMath::IsNearlyEqual(Ground.Z+23.,Site->Z,1.));
                const double D=FVector::Dist2D(Diver.GetComponentLocation(),*Site);
                AddInfo(FString::Printf(TEXT("Sonar contact %d at %s m, distance %.0f m"),
                    I,*(*Site*.01).ToCompactString(),D*.01));
                if (D<Distance) { Target=*Site; Distance=D; Nearest=I; }
            }
        }
        if (!TestEqual(TEXT("All four cache identities have open-water contacts"),Charted,int32(UE_ARRAY_COUNT(Sailing::Meridian::Outposts)))) return false;
        const int64 Before=Wallet.Balance();
        const auto SwimTo=[&](FVector End)
        {
            const FVector From=Diver.GetComponentLocation();
            const int32 Legs=FMath::Max(1,FMath::CeilToInt(FVector::Dist2D(From,End)/8000.));
            for (int32 I=1; I<=Legs; ++I)
                if (!Go(FMath::Lerp(From,End,double(I)/Legs),false,false)) return false;
            return true;
        };
        // A surface approach west of Long Cay, then follow its southern shelf.
        const double SwimBeforeLongCay=SwimM;
        if (!SwimTo({6500.,35000.,0.}) || !SwimTo({9500.,4800.,0.}) || !SwimTo(Target)) return false;
        if (Tutorial)
            AddInfo(FString::Printf(TEXT("Skipper Cay to Long Cay: %.0f m swimming on the surface approach"),
                SwimM-SwimBeforeLongCay));
        TestTrue(TEXT("The selected signal remains the waypoint on approach"),Player->ChartView().HasWaypoint());
        const auto SeekCrate=[&]()
        {
            for (int32 I=0; I<300; ++I)
            {
                const auto Ray=Target-Diver.GetComponentLocation();
                Move(Ray.Rotation().Yaw,-55.,Ray.Rotation().Yaw,Ray.Size2D()>70. ? .35 : 0.,true);
                if (Diver.Prompt(*Yacht)==TEXT("E   Recover survey cache")) return true;
            }
            return false;
        };
        if (!SeekCrate())
        {
            FHitResult Cover;
            const bool Hit=World->LineTraceSingleByChannel(Cover,Target+FVector(0,0,30000.),Target-FVector(0,0,500.),
                ECC_Visibility,FCollisionQueryParams(SCENE_QUERY_STAT(FieldWalkCrateCover),true,Yacht));
            AddError(FString::Printf(TEXT("No recovery prompt: diver %s, mode %d, air %.2f, prompt '%s', first surface at signal %s (%s)"),
                *Diver.GetComponentLocation().ToCompactString(),int32(Diver.Mode()),Diver.AirFraction(),*Diver.Prompt(*Yacht),
                *Cover.ImpactPoint.ToCompactString(),Hit ? *GetNameSafe(Cover.GetComponent()) : TEXT("none")));
            return false;
        }
        Tap(EKeys::E);
        const int32 Reward=Sailing::Balance::CacheRewards[Nearest];
        TestEqual(TEXT("Recover through E into the active wallet"),Wallet.Balance(),Before+Reward);
        TestEqual(TEXT("The receipt names the credited amount"),Player->NoticeText(),
            Sailing::Localization::Format(TEXT("Survey cache recovered · +{0} credits · +3 influence"),{Reward}));
        AddInfo(FString::Printf(TEXT("Recovery at site %d, wallet %lld -> %lld"),Nearest,Before,Wallet.Balance()));
        TestFalse(TEXT("Recovered signal disappears"),Island.SurveyLocation(Nearest).IsSet());
        Tap(EKeys::Q);
        TestFalse(TEXT("The pin to the recovered signal clears"),Player->ChartView().HasWaypoint());
        Tap(EKeys::Q);
        for (int32 I=0; I<60; ++I) Move(180.,0.,180.,1.,false);
        if (!Go(Target,false,false)) return false;
        Tap(EKeys::E);
        TestEqual(TEXT("Return to the site cannot pay twice"),Wallet.Balance(),Before+Reward);
        if (!ReloadProgress(Island.Economy)) return false;
        if (Tutorial)
        {
            Tap(EKeys::I);
            Tap(EKeys::One);
            TestTrue(TEXT("A loaded advanced profile still shows the order as sent"),Island.PhoneRows(0,Wallet)[2].EndsWith(TEXT("Sent")));
            TestFalse(TEXT("Reloading after an upgrade does not restart the order tip"),TeachesNacreOrder());
            Tap(EKeys::Six);
            TestEqual(TEXT("The same order cannot pay on reload"),Wallet.Balance(),Before+Reward);
            TestEqual(TEXT("The saved completion is recognized on the normal send key"),Player->NoticeText(),
                FString(TEXT("This order has already been paid.")));
            Tap(EKeys::I);
        }
        // Recreate the sonar sites as a new level does, from saved recovery bits.
        for (auto& Cache : Island.SurveyCaches) if (Cache) Cache->DestroyComponent();
        Island.SurveyCaches.Reset();
        Island.SurveyPoints.Reset();
        Island.Advance(*Yacht,.1f);
        TestTrue(TEXT("The recovered crate stays hidden after loading"),Island.SurveyCaches.IsValidIndex(Nearest) &&
            !Island.SurveyCaches[Nearest]);
        TestFalse(TEXT("The saved contract has no active contact"),Island.SurveyLocation(Nearest).IsSet());
        Tap(EKeys::E);
        TestEqual(TEXT("Persisted recovery pays once"),Wallet.Balance(),Before+Reward);

        constexpr int32 Second=2;
        if (!TestTrue(TEXT("East Cay is a distinct second contact"),Second!=Nearest)) return false;
        const auto SecondSite=Island.SurveyLocation(Second);
        if (!TestTrue(TEXT("East Cay remains available after loading"),SecondSite.IsSet())) return false;
        Target=*SecondSite;
        const auto StageDive=[&]()
        {
            TOptional<FVector> Entry;
            for (int32 I=0; I<8 && !Entry.IsSet(); ++I)
            {
                const double A=I*UE_PI/4.;
                FVector Candidate=Target+FVector(800.*FMath::Cos(A),800.*FMath::Sin(A),0.);
                Candidate.Z=100.*Yacht->SurfaceHeightM(FVector2D(Candidate)*.01);
                FVector Ground,Normal;
                if (SailingCoastalGround(*Yacht,FVector2D(Candidate),Ground,Normal,30000.) && Ground.Z<Candidate.Z-200.)
                    Entry=Candidate;
            }
            if (!TestTrue(TEXT("Open water entry near the next crate"),Entry.IsSet())) return false;
            Diver.Arrive(*Yacht,*Entry,false);
            return true;
        };
        if (Tutorial)
        {
            const FVector From=Diver.GetComponentLocation();
            const double ChannelY=FMath::Min(From.Y,Target.Y)-4500.;
            const double SwimBefore=SwimM;
            if (!SwimTo({From.X,ChannelY,0.}) || !SwimTo({Target.X,ChannelY,0.}) || !SwimTo(Target)) return false;
            const double Crossed=SwimM-SwimBefore;
            if (!TestTrue(TEXT("The Long Cay to East Cay leg crosses open water by swimming"),Crossed>400.)) return false;
            AddInfo(FString::Printf(TEXT("Long Cay to East Cay: %.0f m of continuous swimming"),Crossed));
        }
        else if (!StageDive()) return false;
        if (!TestTrue(TEXT("Dive to the East Cay recovery prompt"),SeekCrate())) return false;
        const int64 SecondBefore=Wallet.Balance();
        constexpr int32 SecondReward=Sailing::Balance::CacheRewards[Second];
        Tap(EKeys::E);
        TestEqual(TEXT("East Cay pays its distinct recovery reward"),Wallet.Balance(),SecondBefore+SecondReward);
        TestFalse(TEXT("East Cay signal disappears"),Island.SurveyLocation(Second).IsSet());
        TestEqual(TEXT("Both distinct recovery bits are set"),Island.Economy->State.Recovered,(1<<Nearest)|(1<<Second));
        Tap(EKeys::E);
        TestEqual(TEXT("East Cay pays only once"),Wallet.Balance(),SecondBefore+SecondReward);
        AddInfo(FString::Printf(TEXT("East Cay recovery: wallet %lld -> %lld"),SecondBefore,Wallet.Balance()));

        if (FParse::Param(FCommandLine::Get(),TEXT("SailingFieldLaunch")))
        {
            if (!TestTrue(TEXT("Launch probe has the field phone and naturally collected nacre"),
                PhoneBought && Wallet.Find(Sailing::Cargo::EItem::Nacre)!=INDEX_NONE)) return false;
            // The optional launch run budgets for the remaining contacts too.
            // As with the second probe, stage the surface entry only and dive for each reward.
            for (int32 I=0; I<UE_ARRAY_COUNT(Sailing::Balance::CacheRewards); ++I)
            {
                const auto Site=Island.SurveyLocation(I);
                if (!Site) continue;
                Target=*Site;
                if (!StageDive() || !TestTrue(TEXT("Additional dive reaches its recovery prompt"),SeekCrate())) return false;
                const int64 Funds=Wallet.Balance();
                Tap(EKeys::E);
                TestEqual(TEXT("Each additional crate pays its rate"),Wallet.Balance(),Funds+Sailing::Balance::CacheRewards[I]);
            }
            if (!SurfaceForPhone()) return false;
            const int64 BeforeOrders=Wallet.Balance();
            const int32 Unpaid=SurveyPairs(Recorded)-Island.PhoneAccount().PaidSurveyPairs;
            const int64 Report=Unpaid*SurveyPairCredit;
            Tap(EKeys::I);
            Tap(EKeys::One);
            Tap(EKeys::Seven);
            TestEqual(TEXT("Only outstanding field reports pay"),Wallet.Balance(),BeforeOrders+Report);
            Tap(EKeys::Six);
            TestEqual(TEXT("Complete the nacre order using the actual field inventory"),
                Wallet.Balance(),BeforeOrders+Report+900);
            Tap(EKeys::Three);
            Tap(EKeys::Six);
            TestEqual(TEXT("Buy the launch using only field-route earnings"),
                Wallet.Balance(),BeforeOrders+Report+900-Sailing::Balance::LaunchPrice);
            Tap(EKeys::I);
            Island.Advance(*Yacht,.1f);
            ASailingJetSki* Launch=nullptr;
            for (const auto& Boat : Yacht->JetSkis())
                if (Boat && Boat->IsHarbourLaunch()) { Launch=Boat; break; }
            if (!TestTrue(TEXT("Launch spawns in navigable water at its berth"),
                Launch && Launch->HasWaterClearance())) return false;
            AddInfo(FString::Printf(TEXT("Field orders and launch purchase: wallet %lld -> %lld"),
                BeforeOrders,Wallet.Balance()));
        }
    }
    return TestTrue(TEXT("The route includes a dive and a natural pickup"),Deepest>1. && Collected>0);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingFieldPickupInput,"SailingProbe.FieldPickupInput",
    EAutomationTestFlags::ClientContext|EAutomationTestFlags::NonNullRHI|EAutomationTestFlags::EngineFilter)

bool FSailingFieldPickupInput::RunTest(const FString&)
{
    if (!TestTrue(TEXT("Use -SailingMeridianVolatile to isolate pickup transactions"),
        FParse::Param(FCommandLine::Get(),TEXT("SailingMeridianVolatile")))) return false;
    auto* World=GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
    auto* Player=World ? Cast<ASailingPlayerController>(World->GetFirstPlayerController()) : nullptr;
    auto* Yacht=Player ? Player->GetPawn<ASailingYachtPawn>() : nullptr;
    if (!TestNotNull(TEXT("Live Coral Pass yacht and collection"),Yacht ? Yacht->Meridian() : nullptr)) return false;
    auto& Explorer=Yacht->Explorer();
    auto& Wallet=*World->GetGameInstance()->GetSubsystem<USailingWallet>();
    auto* View=World->GetGameViewport()->GetGameViewport();
    auto* HUD=Cast<ASailingTrialHUD>(Player->GetHUD());
    if (!TestNotNull(TEXT("The game viewport accepts mouse input"),View) ||
        !TestNotNull(TEXT("Inventory HUD"),HUD)) return false;

    const auto Tap=[&](FKey Key)
    {
        Player->InputKey(FInputKeyEventArgs::CreateSimulated(Key,IE_Pressed,1.f));
        Player->InputKey(FInputKeyEventArgs::CreateSimulated(Key,IE_Released,0.f));
    };
    if (!Explorer.Away()) Tap(EKeys::T);
    ON_SCOPE_EXIT
    {
        if (Player->GetPanel()!=ESailingPanel::None) Tap(EKeys::Escape);
        if (Explorer.Away()) Tap(EKeys::T);
    };

    const auto& Cay=Sailing::Islands::FirstStop(EMeridianService::Port);
    const auto AimAtBeachFind=[&]() -> UStaticMeshComponent*
    {
        for (double Angle : {-2.1,-1.85,-1.6,-1.35,-1.1,-.86})
        {
            const FVector2D Sample=Cay.Rim(Angle,-8.);
            FVector Ground,Normal;
            if (!SailingCoastalGround(*Yacht,(Sailing::Meridian::OriginM+Sample)*100.,Ground,Normal,1200.)) continue;
            Explorer.Arrive(*Yacht,Ground,true);
            Yacht->Finds().Update(*Yacht);
            TInlineComponentArray<UStaticMeshComponent*> Meshes(Yacht);
            for (auto* Mesh : Meshes)
            {
                if (!Mesh->IsVisible() || !Mesh->GetName().StartsWith(TEXT("CoastalFind"))) continue;
                const FVector Site=Mesh->Bounds.Origin;
                if (Site.Z<0. || Site.Z>350.) continue;
                for (FVector2D Offset : {FVector2D(105,0),FVector2D(-105,0),FVector2D(0,105),FVector2D(0,-105)})
                {
                    if (!SailingCoastalGround(*Yacht,FVector2D(Site)+Offset,Ground,Normal,650.) ||
                        Normal.Z<.78 || FMath::Abs(Ground.Z-Site.Z)>32.) continue;
                    Explorer.Arrive(*Yacht,Ground,true);
                    const auto Target=(Site-Explorer.GetComponentLocation()).Rotation();
                    const auto ViewRotation=Explorer.GetComponentRotation();
                    Explorer.Look(FMath::FindDeltaAngleDegrees(ViewRotation.Yaw,Target.Yaw)/.13,
                        (Target.Pitch-ViewRotation.Pitch)/.13);
                    const Sailing::FPickupAim Aim{Explorer.GetComponentLocation(),Explorer.GetForwardVector(),Ground};
                    if (Aim.AlignmentTo(*World,Site,185.)>.99 && Yacht->Finds().Target(Aim,true).Index!=INDEX_NONE)
                        return Mesh;
                }
            }
        }
        return nullptr;
    };
    auto* First=AimAtBeachFind();
    if (!TestNotNull(TEXT("A naturally spawned Skipper Cay beach pickup can be aimed at"),First)) return false;

    const FVector2D Size(View->GetSizeXY());
    const FGeometry Geometry=FGeometry::MakeRoot(Size,FSlateLayoutTransform());
    const auto Click=[&](FVector2D Point,bool bDouble=false)
    {
        const FPointerEvent Button(0,Point,Point,{EKeys::LeftMouseButton},EKeys::LeftMouseButton,0,{});
        if (bDouble) View->OnMouseButtonDoubleClick(Geometry,Button);
        else View->OnMouseButtonDown(Geometry,Button);
        View->OnMouseButtonUp(Geometry,Button);
    };
    const FVector2D Crosshair=Size*.5;
    TArray<int32> Before,After;
    Wallet.ReadSnapshot(Before);
    Tap(EKeys::Tab);
    if (!TestTrue(TEXT("Tab opens the inventory while the find is in reach"),Player->GetPanel()==ESailingPanel::Gear))
        return false;
    View->Draw(false);
    Tap(EKeys::E);
    Click(Crosshair);
    Wallet.ReadSnapshot(After);
    TestTrue(TEXT("E and a menu click leave the aimed world pickup untouched"),
        Player->GetPanel()==ESailingPanel::Gear && Before==After && First->IsVisible());

    const double Scale=HUD->InputScale();
    const double Width=Size.X/Scale;
    const double Margin=FMath::Max(32.,(Width-1320.)*.5);
    const FVector2D CloseButton=FVector2D(Width-Margin-80.,42.)*Scale;
    const auto* CloseBox=HUD->GetHitBoxAtCoordinates(CloseButton);
    if (!TestTrue(TEXT("The inventory Close control is under the pointer"),CloseBox && CloseBox->GetName()==TEXT("Close")))
        return false;
    Click(CloseButton);
    if (!TestTrue(TEXT("A click closes the inventory"),Player->GetPanel()==ESailingPanel::None)) return false;
    Click(CloseButton,true);
    Wallet.ReadSnapshot(After);
    TestTrue(TEXT("A double click on Close cannot also collect from the world"),Before==After && First->IsVisible());
    const FVector Eye=Explorer.GetComponentLocation();
    const FVector Site=First->Bounds.Origin;
    const FVector Sight=Site-Eye;
    const FVector Right=FVector::CrossProduct(FVector::UpVector,Sight).GetSafeNormal();
    const FVector BarrierCentre=Eye+Sight*.5;
    const FVector Feet=Explorer.ShoreFooting();
    const auto LookAt=[&](FVector Point,double YawOffset=0.)
    {
        const FRotator Want=(Point-Eye).Rotation();
        const FRotator Current=Explorer.GetComponentRotation();
        Explorer.Look(FMath::FindDeltaAngleDegrees(Current.Yaw,Want.Yaw+YawOffset)/.13,
            (Want.Pitch-Current.Pitch)/.13);
    };

    Player->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::LeftMouseButton,IE_Pressed,1));
    for (const float Delta : {18.f,-18.f})
        Player->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::MouseX,IE_Axis,Delta));
    Player->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::LeftMouseButton,IE_Released,0));
    Wallet.ReadSnapshot(After);
    TestTrue(TEXT("Looking away and back with LMB held cannot collect"),Before==After && First->IsVisible());
    const FTransform FirstOriginal=First->GetComponentTransform();
    const FVector Direction=Sight.GetSafeNormal2D();
    const FVector OutOfReach=Feet+Direction*(314.+First->Bounds.SphereRadius)+FVector(0.,0.,35.);
    First->AddWorldOffset(OutOfReach-First->Bounds.Origin);
    LookAt(OutOfReach);
    Tap(EKeys::E);
    Click(Crosshair);
    Wallet.ReadSnapshot(After);
    TestTrue(TEXT("A directly aimed find past three metres stays put"),Before==After && First->IsVisible());
    First->SetWorldTransform(FirstOriginal);
    LookAt(Site);
    auto* Barrier=World->SpawnActor<AActor>();
    ON_SCOPE_EXIT { Barrier->Destroy(); };
    auto* PanelBlocker=NewObject<UBoxComponent>(Barrier);
    Barrier->SetRootComponent(PanelBlocker);
    PanelBlocker->InitBoxExtent({3.,55.,55.});
    PanelBlocker->SetCollisionProfileName(TEXT("BlockAll"));
    PanelBlocker->RegisterComponent();
    Barrier->SetActorLocationAndRotation(BarrierCentre,Sight.Rotation());
    Tap(EKeys::E);
    Click(Crosshair);
    Wallet.ReadSnapshot(After);
    TestTrue(TEXT("A solid wall blocks both E and left click"),Before==After && First->IsVisible());
    PanelBlocker->SetCollisionResponseToChannel(ECC_Visibility,ECR_Ignore);
    Tap(EKeys::E);
    Click(Crosshair);
    Wallet.ReadSnapshot(After);
    TestTrue(TEXT("A Pawn-only barrier still blocks the pickup"),Before==After && First->IsVisible());
    PanelBlocker->SetCollisionResponseToChannel(ECC_Visibility,ECR_Block);

    // Occlude one side of the find while leaving the path to its centre free.
    const double HalfWidth=FVector::DotProduct(Right.GetAbs(),First->Bounds.BoxExtent);
    PanelBlocker->SetBoxExtent({1.,HalfWidth*.18,35.});
    Barrier->SetActorLocation(BarrierCentre+Right*(HalfWidth*.38));
    const FCollisionQueryParams SightQuery(SCENE_QUERY_STAT(FieldPickupSight),true);
    TestTrue(TEXT("Only the side of the find is screened"),!World->LineTraceTestByChannel(Eye,Site,ECC_Visibility,SightQuery) &&
        World->LineTraceTestByChannel(Eye,Site+Right*(HalfWidth*.76),ECC_Visibility,SightQuery));

    TInlineComponentArray<UStaticMeshComponent*> Meshes(Yacht);
    auto** FoundNeighbour=Meshes.FindByPredicate([First](const auto* Mesh)
    {
        return Mesh!=First && Mesh->IsVisible() && Mesh->GetName().StartsWith(TEXT("CoastalFind")) &&
            Mesh->Bounds.Origin.Z>=0. && Mesh->Bounds.Origin.Z<315.;
    });
    auto* Neighbour=FoundNeighbour ? *FoundNeighbour : nullptr;
    if (!TestNotNull(TEXT("A second real beach find can be placed alongside the first"),Neighbour)) return false;
    const FTransform NeighbourOriginal=Neighbour->GetComponentTransform();
    ON_SCOPE_EXIT { Neighbour->SetWorldTransform(NeighbourOriginal); };
    Neighbour->AddWorldOffset(Site+Right*37.-Neighbour->Bounds.Origin);
    Explorer.Look(-7./.13,0.);
    Tap(EKeys::E);
    Wallet.ReadSnapshot(After);
    if (!TestTrue(TEXT("E chooses the offset visible find beside its neighbour"),Before!=After &&
        !First->IsVisible() && Neighbour->IsVisible())) return false;

    // Stage the adjacent find at hand height and outside the old foot-based
    // reach. It remains the same live pickup entry and uses the regular wallet.
    PanelBlocker->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    const FVector HighFind=Feet+Sight.GetSafeNormal2D()*125.+FVector(0,0,152.);
    Neighbour->AddWorldOffset(HighFind-Neighbour->Bounds.Origin);
    const FRotator HighAim=(HighFind-Eye).Rotation();
    const FRotator CurrentAim=Explorer.GetComponentRotation();
    Explorer.Look(FMath::FindDeltaAngleDegrees(CurrentAim.Yaw,HighAim.Yaw)/.13,(HighAim.Pitch-CurrentAim.Pitch)/.13);
    Before=MoveTemp(After);
    const FVector Reach=Feet+FVector(0,0,94.);
    PanelBlocker->SetBoxExtent({3.,34.,10.});
    Barrier->SetActorLocationAndRotation(FMath::Lerp(Reach,HighFind,.5),(HighFind-Reach).Rotation());
    PanelBlocker->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
    TestTrue(TEXT("The raised find is visible above a barrier in its reach path"),
        !World->LineTraceTestByChannel(Eye,HighFind,ECC_Visibility,SightQuery) &&
        World->LineTraceTestByChannel(Reach,HighFind,ECC_Pawn,SightQuery));
    Tap(EKeys::E);
    Click(Crosshair);
    Wallet.ReadSnapshot(After);
    TestTrue(TEXT("A clear view alone cannot pick up an elevated find across the barrier"),
        Before==After && Neighbour->IsVisible());
    PanelBlocker->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    const auto Raised=Yacht->Finds().Target({Eye,Explorer.GetForwardVector(),Feet},true);
    TestTrue(TEXT("The raised neighbour is reachable once its path is clear"),Raised.Index!=INDEX_NONE);

    const FVector NearLimit=Feet+Direction*284.+FVector(0.,0.,26.);
    Neighbour->AddWorldOffset(NearLimit-Neighbour->Bounds.Origin);
    LookAt(NearLimit,24.);
    const double Aspect=Size.Y>0 ? Size.X/Size.Y : 16./9.;
    const Sailing::FPickupAim NearAim{Eye,Explorer.GetForwardVector(),Feet,
        FMath::Tan(FMath::DegreesToRadians(Explorer.FieldOfView*.5)),Aspect};
    const auto Assisted=Yacht->Finds().Target(NearAim,true);
    if (!TestTrue(TEXT("An off-centre surface is selected just inside three metres"),
        Assisted.Index!=INDEX_NONE && Assisted.Alignment<1.)) return false;
    const FString Item=Sailing::Localization::String(Sailing::Cargo::Get(Yacht->Finds().ItemAt(Assisted.Index)).Name);
    TestTrue(TEXT("The prompt names the same item chosen at the edge of aim"),Explorer.Prompt(*Yacht).Contains(Item));
    CaptureInteraction(*Player,*World,TEXT("pickup-off-centre.png"));
    Explorer.SetMovement({1.,0.},true,false,false);
    Explorer.Advance(*Yacht,1.f/60.f);
    Click(Crosshair,true);
    Explorer.ClearInput();
    CaptureInteraction(*Player,*World,TEXT("pickup-collected.png"));
    Wallet.ReadSnapshot(After);
    TestTrue(TEXT("Left click collects the prompted find while running towards it"),
        Before!=After && !Neighbour->IsVisible());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingVesselSideBoarding,"SailingProbe.VesselSideBoarding",
    EAutomationTestFlags::ClientContext|EAutomationTestFlags::NonNullRHI|EAutomationTestFlags::EngineFilter)

bool FSailingVesselSideBoarding::RunTest(const FString&)
{
    if (!FParse::Param(FCommandLine::Get(),TEXT("SailingMeridianVolatile"))) return false;
    auto* World=GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
    auto* Player=World ? Cast<ASailingPlayerController>(World->GetFirstPlayerController()) : nullptr;
    auto* Home=Player ? Player->GetPawn<ASailingYachtPawn>() : nullptr;
    if (!TestNotNull(TEXT("Playable Coral Pass"),Home ? Home->Meridian() : nullptr)) return false;
    const FVector2D Yard=Sailing::Meridian::OriginM+Sailing::Islands::FirstStop(EMeridianService::Yard).Pier();
    ASailingJetSki* Yacht=nullptr;
    for (ASailingJetSki* Craft : Home->JetSkis())
        if (IsValid(Craft) && Craft->IsMotoryacht() && FVector2D::DistSquared(Yard,FVector2D(Craft->GetActorLocation())*.01)<324.)
        { Yacht=Craft; break; }
    auto* LaunchMesh=LoadObject<UStaticMesh>(nullptr,TEXT("/Game/MegaIsland/Meshes/SM_Launch.SM_Launch"));
    if (!TestNotNull(TEXT("Real Shipwright motoryacht"),Yacht) ||
        !TestNotNull(TEXT("Shipwright launch mesh"),LaunchMesh)) return false;
    const FVector2D Berth=Yard+FVector2D(-3.5,9.);
    auto* Launch=Home->RegisterHarbourLaunch(LaunchMesh,Berth);
    if (!TestNotNull(TEXT("Real harbour launch in its berth"),Launch)) return false;
    const FVector2D YachtBerth=FVector2D(Yacht->GetActorLocation())*.01;
    auto& Explorer=Home->Explorer();
    const auto Tap=[&](FKey Key)
    {
        Player->InputKey(FInputKeyEventArgs::CreateSimulated(Key,IE_Pressed,1.f));
        Player->InputKey(FInputKeyEventArgs::CreateSimulated(Key,IE_Released,0.f));
    };
    const FString BoardPrompt=FCString::Stricmp(Sailing::Localization::ActiveLanguage().Code,TEXT("ru"))==0 ?
        TEXT("E   Сесть в транспорт") : TEXT("E   Board vessel");
    if (!Explorer.Away()) Tap(EKeys::T);
    ON_SCOPE_EXIT
    {
        if (Explorer.Away()) Home->ToggleExplorer();
        Yacht->Arrive(*Home,YachtBerth);
        Launch->Destroy();
    };
    const auto LookAlong=[&](const ASailingJetSki& Craft)
    {
        const FRotator View=Explorer.GetComponentRotation();
        Explorer.Look(FMath::FindDeltaAngleDegrees(View.Yaw,Craft.GetActorRotation().Yaw)/.13,-View.Pitch/.13);
    };
    FCollisionQueryParams Query(SCENE_QUERY_STAT(SideBoardingTest),true,Home);
    FHitResult Pier;
    const FVector2D StartPier=(Sailing::Meridian::OriginM+Sailing::Islands::Cays()[0].Pier())*100.;
    ASailingJetSki* Tender=nullptr;
    for (ASailingJetSki* Craft : Home->JetSkis())
        if (IsValid(Craft) && Craft->IsTender() && FVector2D::Distance(StartPier,FVector2D(Craft->GetActorLocation()))<1200.)
        { Tender=Craft; break; }
    if (!TestNotNull(TEXT("Skipper Cay motorboat is playable"),Tender)) return false;
    const FVector2D Walk=StartPier+FVector2D(-700.,115.);
    if (!TestTrue(TEXT("Starting pier beside the motorboat"),World->LineTraceSingleByChannel(Pier,
        FVector(Walk,400.),FVector(Walk,-100.),ECC_Visibility,Query))) return false;
    Explorer.Arrive(*Home,Pier.ImpactPoint,true);
    LookAlong(*Tender);
    CaptureInteraction(*Player,*World,TEXT("motorboat-prompt.png"));
    TestEqual(TEXT("Motorboat offers boarding from the pier"),Explorer.Prompt(*Home),FString(TEXT("E   Take the helm")));
    Tap(EKeys::E);
    TestTrue(TEXT("Motorboat helm is active"),Explorer.MountedJetSki()==Tender);
    TestTrue(TEXT("Motorboat has water under its hull"),Tender->HasWaterClearance());
    CaptureInteraction(*Player,*World,TEXT("motorboat-helm.png"));
    const FVector Start=Tender->GetActorLocation();
    Player->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::W,IE_Pressed,1.f));
    for (int32 Step=0;Step<100;++Step)
    {
        Player->PlayerTick(1.f/60.f);
        Tender->Advance(*Home,1.f/60.f);
        Explorer.Advance(*Home,1.f/60.f);
    }
    Player->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::W,IE_Released,0.f));
    if (World->AllowAudioPlayback() && Player->Sound().ReadyToPlay())
    {
        auto& Audio=Player->Sound();
        Audio.TickComponent(.5f,LEVELTICK_All,nullptr);
        UAudioComponent* Motor=nullptr;
        for (auto* C : TInlineComponentArray<UAudioComponent*>(Player))
            if (C->GetFName()==TEXT("JetSkiEngineVoice")) Motor=C;
        const auto* Recording=Motor ? Cast<USoundWave>(Motor->GetSound()) : nullptr;
        AddInfo(FString::Printf(TEXT("Helm motor %s, gain %.3f, pitch %.3f"),*GetNameSafe(Recording),
            Motor ? Motor->VolumeMultiplier : 0.f,Motor ? Motor->PitchMultiplier : 0.f));
        TestTrue(TEXT("Under power the mounted vessel has an audible looping Outboard"),
            Recording && Recording->GetFName()==TEXT("Outboard") && Recording->bLooping &&
            Motor->IsPlaying() && Motor->VolumeMultiplier>.52f*Audio.Volume(ESailingAudioBus::Engine));
    }
    TestTrue(TEXT("W drives the motorboat clear of the pier"),
        Tender->HasLeftBerth() && FVector::DistXY(Start,Tender->GetActorLocation())>330.);
    Tap(EKeys::E);
    TestTrue(TEXT("E lands from a moving tender near the pier"),Explorer.Mode()==ESkipperMode::Shore &&
        Explorer.ClearPierFooting(*Home,Explorer.ShoreFooting()).IsSet());
    Tender->Arrive(*Home,FVector2D(Start)*.01);
    if (Explorer.MountedJetSki()) { Tap(EKeys::T); Tap(EKeys::T); }

    // Land on the actual aft deck, facing away from the wheel.
    const FVector Aft=Start-Tender->GetActorForwardVector().GetSafeNormal2D()*190.;
    FHitResult DeckHit;
    if (!TestTrue(TEXT("Aft deck supports the player"),World->LineTraceSingleByChannel(DeckHit,
        Aft+FVector(0,0,250.),Aft-FVector(0,0,80.),ECC_Pawn,Query) && DeckHit.GetActor()==Tender)) return false;
    Explorer.Arrive(*Home,DeckHit.ImpactPoint,true);
    LookAlong(*Tender);
    Explorer.Look(180./.13,0.);
    TestEqual(TEXT("Landing aboard offers helm without precise aim"),Explorer.Prompt(*Home),FString(TEXT("E   Take the helm")));
    Tap(EKeys::E);
    TestTrue(TEXT("E takes control from the aft deck"),Explorer.MountedJetSki()==Tender);
    if (Explorer.MountedJetSki()) { Tap(EKeys::T); Tap(EKeys::T); }

    const FVector Ashore=Launch->Seat()+FVector(244.,0.,0.);
    for (double Along : {0.,-70.,70.,-140.,140.})
    {
        const FVector Probe=Ashore+Launch->GetActorForwardVector().GetSafeNormal2D()*Along;
        if (World->LineTraceSingleByChannel(Pier,Probe+FVector(0,0,200.),Probe-FVector(0,0,160.),ECC_Visibility,Query) &&
            Pier.GetComponent() && Pier.GetComponent()->ComponentHasTag(TEXT("ClimbablePierDeck")))
        {
            Explorer.Arrive(*Home,Pier.ImpactPoint,true);
            LookAlong(*Launch);
            if (Explorer.Prompt(*Home)==BoardPrompt) break;
        }
    }
    TestEqual(TEXT("A dry pier alongside the launch offers E while looking down the berth"),Explorer.Prompt(*Home),BoardPrompt);
    AddInfo(FString::Printf(TEXT("Shipwright dry approach %s"),*Explorer.ShoreFooting().ToString()));
    CaptureInteraction(*Player,*World,TEXT("launch-pier-prompt.png"));
    Tap(EKeys::E);
    CaptureInteraction(*Player,*World,TEXT("launch-pier-helm.png"));
    TestTrue(TEXT("E at the pier transfers control to the launch"),Explorer.MountedJetSki()==Launch);
    Tap(EKeys::E);
    TestTrue(TEXT("The launch disembarks directly onto timber"),Explorer.Mode()==ESkipperMode::Shore &&
        Explorer.ClearPierFooting(*Home,Explorer.ShoreFooting()).IsSet());
    if (Explorer.MountedJetSki()) { Tap(EKeys::T); Tap(EKeys::T); }

    const FVector2D OpenWater=Berth+FVector2D(-18.,-68.);
    Yacht->Arrive(*Home,OpenWater);
    const FVector Away=Yacht->GetActorRightVector().GetSafeNormal2D();
    const FVector Along=Yacht->GetActorForwardVector().GetSafeNormal2D();
    const FVector YachtPosition=Yacht->GetActorLocation();
    const auto Swim=[&](FVector At)
    {
        At.Z=Home->RenderedSurfaceHeightM(FVector2D(At)*.01)*100.;
        Explorer.Arrive(*Home,At,false);
        LookAlong(*Yacht);
    };

    const double BaseRange=290.;
    TOptional<FVector> SwimPosition;
    for (double Station : {-150.,-215.,-280.,-340.,-80.,0.,65.})
    {
        for (double Side : {1.,-1.})
        {
            const FVector Point=YachtPosition+Along*Station+Away*(Side*BaseRange);
            Swim(Point);
            if (Explorer.Prompt(*Home)==BoardPrompt) { SwimPosition=Point; break; }
        }
        if (SwimPosition) break;
    }
    if (!TestTrue(TEXT("A surface swimmer can reach the motoryacht next to its cockpit without looking at the wheel"),SwimPosition.IsSet()))
        return false;
    AddInfo(FString::Printf(TEXT("Motoryacht swim approach %s, hull %s"),*SwimPosition->ToString(),*YachtPosition.ToString()));
    const FVector Side=(FVector::DotProduct(*SwimPosition-YachtPosition,Away)>0. ? Away : -Away);
    Swim(*SwimPosition+Side*180.);
    TestTrue(TEXT("The same approach farther than two metres from the hull has no boarding prompt"),
        Explorer.Prompt(*Home)!=BoardPrompt);

    auto* Barrier=World->SpawnActor<AActor>();
    ON_SCOPE_EXIT { Barrier->Destroy(); };
    auto* Rail=NewObject<UBoxComponent>(Barrier);
    Barrier->SetRootComponent(Rail);
    Rail->InitBoxExtent({240.,7.,115.});
    Rail->SetCollisionProfileName(TEXT("BlockAll"));
    Rail->SetCollisionResponseToChannel(ECC_Visibility,ECR_Ignore);
    Rail->RegisterComponent();
    Barrier->SetActorLocationAndRotation(*SwimPosition-Side*57.+FVector(0.,0.,65.),Along.Rotation());
    Swim(*SwimPosition);
    TestTrue(TEXT("A Pawn-only rail between the swimmer and the boat removes the prompt"),
        Explorer.Prompt(*Home)!=BoardPrompt);
    Tap(EKeys::E);
    TestNull(TEXT("E cannot enter the hull through the rail"),Explorer.MountedJetSki());
    Rail->SetCollisionEnabled(ECollisionEnabled::NoCollision);

    // Put the second live hull on the other side of the swimmer.
    Launch->Arrive(*Home,FVector2D(*SwimPosition+Side*303.)*.01);
    Launch->SetActorRotation(Yacht->GetActorRotation());
    Swim(*SwimPosition);
    TestEqual(TEXT("The clear hull remains boardable with two craft nearby"),Explorer.Prompt(*Home),BoardPrompt);
    CaptureInteraction(*Player,*World,TEXT("motoryacht-swim-prompt.png"));
    Tap(EKeys::E);
    CaptureInteraction(*Player,*World,TEXT("motoryacht-swim-helm.png"));
    TestTrue(TEXT("E takes the nearer accessible motoryacht and leaves the catamaran hove to"),
        Explorer.MountedJetSki()==Yacht && Home->ReadHelm().bHoveTo);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingGlassCayWalk,"SailingProbe.GlassCayWalk",
    EAutomationTestFlags::ClientContext|EAutomationTestFlags::NonNullRHI|EAutomationTestFlags::EngineFilter)

bool FSailingGlassCayWalk::RunTest(const FString&)
{
    using namespace Sailing::Meridian;
    if (!TestTrue(TEXT("Glass Cay walk uses a volatile profile"),
        FParse::Param(FCommandLine::Get(),TEXT("SailingMeridianVolatile")))) return false;
    auto* World=GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
    auto* Player=World ? Cast<ASailingPlayerController>(World->GetFirstPlayerController()) : nullptr;
    auto* Yacht=Player ? Player->GetPawn<ASailingYachtPawn>() : nullptr;
    auto* City=Yacht ? Yacht->Meridian() : nullptr;
    if (!TestNotNull(TEXT("Playable Coral Pass"),City)) return false;
    auto& Explorer=Yacht->Explorer();

    TInlineComponentArray<USceneComponent*> Components(City);
    auto** CabinComponent=Components.FindByPredicate([](const USceneComponent* Component)
    {
        return Component->GetFName()==TEXT("GlassCayLiftCabin");
    });
    auto* Cabin=CabinComponent ? *CabinComponent : nullptr;
    if (!TestNotNull(TEXT("The existing Glass Cay lift cabin"),Cabin)) return false;
    const FVector Lower=Cabin->GetComponentLocation();
    const auto& Cay=Sailing::Islands::FirstStop(EMeridianService::Gallery);
    const double East=Cay.Centre.X+Cay.TowerSize.X*.5;
    const double ApproachY=Cay.Centre.Y+4.55, PlinthZ=Cay.TowerHeights().Y+.16;
    if (!TestTrue(TEXT("The cabin starts at ground level"),
        FMath::IsNearlyEqual(Lower.Z,PlinthZ*100.,1.))) return false;
    const FVector Upper=Lower+FVector(0.,0.,(Cay.TowerSize.Z+.36)*100.);
    const FVector HillApproach=At({East+14.,ApproachY});
    const FVector Landing=At({East+8.25,ApproachY});
    const FVector Crest=At({East-.48,ApproachY},PlinthZ);
    const FVector Turn=At({East-2.65,Cay.Centre.Y+2.},PlinthZ);
    const FVector Doorway(Turn.X,Lower.Y,Lower.Z);
    const FVector Beach=At({Cay.Rim(0.,-7.).X,ApproachY});
    constexpr float Frame=1.f/60.f;
    FCollisionQueryParams Query(SCENE_QUERY_STAT(GlassCayWalk),true,Yacht);
    FHitResult Ground;
    if (!TestTrue(TEXT("Starting position is on the eastern beach"),
        World->LineTraceSingleByChannel(Ground,Beach+FVector(0.,0.,250.),Beach-FVector(0.,0.,30.),
            ECC_Visibility,Query) && Ground.GetComponent() && Ground.GetComponent()->ComponentHasTag(TEXT("IslandTerrain"))))
        return false;
    const FVector BeachFoot=Ground.ImpactPoint;

    const auto Tap=[&](FKey Key)
    {
        Player->InputKey(FInputKeyEventArgs::CreateSimulated(Key,IE_Pressed,1.f));
        Player->InputKey(FInputKeyEventArgs::CreateSimulated(Key,IE_Released,0.f));
    };
    if (!Explorer.Away()) Tap(EKeys::T);
    ON_SCOPE_EXIT { Explorer.ClearInput(); if (Explorer.Away()) Yacht->ToggleExplorer(); };
    // Seed the player only at the beach. All later position changes come
    // from walking, a jump inside the cabin, or the working lift.
    Explorer.Arrive(*Yacht,BeachFoot,true);

    const auto Step=[&](float Dt=1.f/60.f)
    {
        City->Advance(*Yacht,Dt);
        Explorer.Advance(*Yacht,Dt);
    };
    const auto LookAt=[&](FVector Target)
    {
        const auto View=Explorer.GetComponentRotation();
        const auto Aim=(Target-Explorer.GetComponentLocation()).Rotation();
        Explorer.Look(FMath::FindDeltaAngleDegrees(View.Yaw,Aim.Yaw)/.13,(Aim.Pitch-View.Pitch)/.13);
    };
    const auto Walk=[&](FVector Target,const TCHAR* Milestone)
    {
        // The uphill leg alone is 71.6 m. Allow for the incline and the
        // deliberate deceleration near each stop while keeping a finite budget.
        const double Distance=FVector::Dist2D(Target,Explorer.ShoreFooting());
        const int32 MaxFrames=FMath::CeilToInt((3.+Distance/240.)/Frame);
        for (int32 Tick=0;Tick<MaxFrames && Explorer.Mode()==ESkipperMode::Shore;++Tick)
        {
            const double Left=FVector::Dist2D(Target,Explorer.ShoreFooting());
            if (Left<8.) break;
            LookAt({Target.X,Target.Y,Explorer.GetComponentLocation().Z});
            Explorer.SetMovement({FMath::Clamp(Left/230.,.11,1.),0.},false,false,false);
            Step();
        }
        Explorer.ClearInput();
        for (int32 Tick=0;Tick<12;++Tick) Step();
        const FVector Foot=Explorer.ShoreFooting();
        return TestTrue(FString::Printf(TEXT("%s (feet %s)"),Milestone,*Foot.ToCompactString()),
            Explorer.Mode()==ESkipperMode::Shore && FVector::DistSquaredXY(Foot,Target)<FMath::Square(22.));
    };
    const auto DoorClosed=[&](FVector AtStop)
    {
        FHitResult Barrier;
        return World->SweepSingleByChannel(Barrier,AtStop+FVector(-222.,0.,105.),AtStop+FVector(-48.,0.,105.),
            FQuat::Identity,ECC_Pawn,FCollisionShape::MakeCapsule(23.,48.),Query);
    };

    if (!Walk(HillApproach,TEXT("Walking up from the beach reaches the ramp approach"))) return false;
    LookAt(Landing+FVector(0.,0.,1000.));
    CaptureInteraction(*Player,*World,TEXT("glass-cay-east-approach.png"));
    if (!Walk(Landing,TEXT("The low platform can be entered on foot"))) return false;
    FHitResult RampContact;
    if (!TestTrue(TEXT("The new approach supports the player on the low platform"),
        World->LineTraceSingleByChannel(RampContact,Explorer.ShoreFooting()+FVector(0.,0.,22.),
            Explorer.ShoreFooting()-FVector(0.,0.,22.),ECC_Pawn,Query) &&
        RampContact.GetComponent() && RampContact.GetComponent()->ComponentHasTag(TEXT("GlassLiftApproach")))) return false;
    if (!Walk(Crest,TEXT("The solid ramp meets the plinth without jumping")) ||
        !TestTrue(TEXT("Crest height is the real plinth height"),
            FMath::IsNearlyEqual(Explorer.ShoreFooting().Z,Crest.Z,4.)) ||
        !Walk(Turn,TEXT("The existing plinth leads around the shaft")) ||
        !Walk(Doorway,TEXT("The lower landing is reachable"))) return false;

    LookAt(Lower+FVector(0.,0.,112.));
    CaptureInteraction(*Player,*World,TEXT("glass-cay-lower-open.png"));
    if (!Walk(Lower-FVector(58.,0.,0.),TEXT("Walk through both open gates and stand in the cabin"))) return false;
    FHitResult CabinContact;
    if (!TestTrue(TEXT("The player stands on the moving cabin floor"),
        World->LineTraceSingleByChannel(CabinContact,Lower+FVector(0.,0.,30.),Lower-FVector(0.,0.,18.),
            ECC_Pawn,Query) && CabinContact.GetComponent() &&
        CabinContact.GetComponent()->GetAttachParent()==Cabin && Explorer.StandingOn(*CabinContact.GetComponent())))
        return false;
    const UPrimitiveComponent* CabinFloor=CabinContact.GetComponent();

    Tap(EKeys::SpaceBar);
    double HighestFoot=Explorer.ShoreFooting().Z;
    for (int32 Tick=0;Tick<75;++Tick)
    {
        Step();
        if (Explorer.ShoreFooting().Z<=HighestFoot) continue;
        HighestFoot=Explorer.ShoreFooting().Z;
    }
    TestTrue(TEXT("The cabin ceiling stops the jump and the player lands on the moving floor"),
        HighestFoot-Lower.Z>25. && HighestFoot-Lower.Z<68. && Explorer.StandingOn(*CabinFloor));
    LookAt(Lower+FVector(48.,0.,227.));
    CaptureInteraction(*Player,*World,TEXT("glass-cay-cabin-ceiling.png"));

    const auto Control=[&]{ return Cabin->GetComponentLocation()+FVector(112.,49.,135.); };
    LookAt(Control());
    if (!TestEqual(TEXT("The interior button offers the roof trip"),Explorer.Prompt(*Yacht),FString(TEXT("E   Lift to roof"))))
        return false;
    Tap(EKeys::E);
    if (!Walk(Lower-FVector(118.,0.,0.),TEXT("Step back into the closing doorway"))) return false;
    for (int32 Tick=0;Tick<16;++Tick) Step(.10f);
    TestTrue(TEXT("Doors reopen at the same stop with a player in the threshold"),
        FMath::IsNearlyEqual(Cabin->GetComponentLocation().Z,Lower.Z,1.) && !DoorClosed(Lower));
    if (!Walk(Lower,TEXT("The reopened doorway allows the player back inside"))) return false;

    const auto Ride=[&](FVector Destination,FVector From,const TCHAR* Prompt,const TCHAR* DoorShot)
    {
        LookAt(Control());
        if (!TestEqual(TEXT("The physical cabin button offers the requested stop"),Explorer.Prompt(*Yacht),FString(Prompt)))
            return false;
        Tap(EKeys::E);
        bool bGuarded=false,bHeld=true;
        for (int32 Tick=0;Tick<490;++Tick)
        {
            Step(.10f);
            const double Z=Cabin->GetComponentLocation().Z;
            bHeld &= Explorer.StandingOn(*CabinFloor) && FMath::IsNearlyEqual(Explorer.ShoreFooting().Z,Z,4.);
            if (!bGuarded && FMath::Abs(Z-From.Z)>100.)
            {
                bGuarded=DoorClosed(From) && DoorClosed(Destination);
                if (bGuarded && DoorShot)
                {
                    LookAt(Cabin->GetComponentLocation()+FVector(-145.,0.,106.));
                    CaptureInteraction(*Player,*World,DoorShot);
                }
            }
            if (FMath::IsNearlyEqual(Z,Destination.Z,1.) && !DoorClosed(Destination)) break;
        }
        return TestTrue(TEXT("The doors guard both landings in motion and the cabin carries the player to the open stop"),
            bGuarded && bHeld && FMath::IsNearlyEqual(Cabin->GetComponentLocation().Z,Destination.Z,1.) &&
            !DoorClosed(Destination));
    };
    if (!Ride(Upper,Lower,TEXT("E   Lift to roof"),TEXT("glass-cay-doors-in-motion.png"))) return false;
    if (!Walk(Upper-FVector(1020.,0.,0.),TEXT("The open upper doors lead across the bridge onto the roof landing")) ||
        !TestTrue(TEXT("The roof platform supports the player outside the lift"),
            !Explorer.StandingOn(*CabinFloor) && FMath::IsNearlyEqual(Explorer.ShoreFooting().Z,Upper.Z,4.))) return false;
    LookAt(Upper+FVector(0.,0.,110.));
    CaptureInteraction(*Player,*World,TEXT("glass-cay-roof-landing.png"));

    if (!Walk(Upper,TEXT("The roof bridge leads back into the cabin")) ||
        !Ride(Lower,Upper,TEXT("E   Lift to plinth"),nullptr) ||
        !Walk(Doorway,TEXT("Exit the open lower doors")) ||
        !Walk(Turn,TEXT("Round the plinth again")) ||
        !Walk(Crest,TEXT("Re-enter the ramp from above")) ||
        !Walk(Landing,TEXT("Walk down to the low platform")) ||
        !Walk(HillApproach,TEXT("The lower seam returns to the hillside")) ||
        !Walk(BeachFoot,TEXT("Walk back to the eastern beach"))) return false;
    LookAt(HillApproach+FVector(0.,0.,1000.));
    CaptureInteraction(*Player,*World,TEXT("glass-cay-beach-return.png"));
    return TestTrue(TEXT("The same beach is reachable on the way back"),
        FMath::IsNearlyEqual(Explorer.ShoreFooting().Z,BeachFoot.Z,8.));
}
#endif
