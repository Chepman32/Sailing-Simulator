#include "SailingPlayerController.h"
#include "SailingPhoneFinance.h"
#include "SailingMissionGuide.h"
#include "SailingPortMissions.h"
#include "SailingPhonePhotos.h"
#include "SailingCollection.h"
#include "SailingMegaIsland.h"
#include "SailingPortState.h"
#include "SailingTrial.h"
#include "SailingLocalization.h"
#include "SailingWallet.h"
#include "Engine/GameInstance.h"

using namespace Sailing::Phone;

void ASailingPlayerController::SelectApp(Sailing::Phone::EApp App)
{
    if (App==Sailing::Phone::EApp::Map)
        if (auto* Yacht=GetPawn<ASailingYachtPawn>()) Chart.Open(*GetWorld(),*Yacht);
    Handset.Open(App);
}

void ASailingPlayerController::UsePhone(int32 Index)
{
    if (Panel!=ESailingPanel::Phone) return;
    using namespace Sailing::Phone;
    if (Handset.App==EApp::Guide)
    {
        if (Sailing::Collection::Sets().IsValidIndex(Index)) Handset.Habitat=Index;
        return;
    }
    if (Handset.App>EApp::Store && Handset.App!=EApp::Tasks) return;
    if (Handset.App==EApp::Collection)
    {
        if (Sailing::Collection::Sets().IsValidIndex(Index)) SelectedHabitat=Index;
        return;
    }
    auto* Yacht=GetPawn<ASailingYachtPawn>();
    auto* Purse=GetGameInstance()->GetSubsystem<USailingWallet>();
    if (!Yacht || !Yacht->Meridian() || !Purse) return;
    if (Handset.App==EApp::Tasks)
    {
        UseMission(Index,*Yacht,*Purse);
        return;
    }
    if (Handset.App==EApp::Messages && Index>=0 && Index<ContactCount)
    {
        if (const auto Site=Sailing::Missions::Target(*Yacht,ESailingMission::Order,Index))
        {
            Chart.SetMission(Site->PositionM,Site->Title,*Yacht,ESailingMission::Order,Index,Site->ElevationM);
            Notice(Sailing::Localization::Format(TEXT("Marked · {0} · I to follow"),{Chart.WaypointDistance(*Yacht)}));
            return;
        }
        if (Chart.MissionKind()==ESailingMission::Order && Chart.MissionIndex()==Index) Chart.ClearMission();
    }
    Notice(Sailing::Localization::String(Yacht->Meridian()->PhoneAction(GetPhonePage(),Index,*Purse)));
}

void ASailingPlayerController::PhoneBack()
{
    auto& S=Handset;
    if (S.bCalling) { S.bCalling=false; S.Number.Reset(); }
    else if (S.Pending!=EDeal::None) { S.Pending=EDeal::None; S.Focus=NAME_None; }
    else if (S.FinancePage!=EFinancePage::Overview) S.ResetPage();
    else if (S.Photo!=INDEX_NONE) { S.Photo=INDEX_NONE; S.Focus=NAME_None; }
    else if (S.App==EApp::Home) ClosePanel();
    else SelectApp(EApp::Home);
}

void ASailingPlayerController::TouchPhone(FName Name,FVector2D UV)
{
    if (!Touch.Pending.IsNone()) return;
    Touch.Begin(UV,Name);
}

void ASailingPlayerController::AdvancePhone(float Dt,ASailingYachtPawn& Yacht)
{
    if (FPhonePhotos::Submerged(*this,Yacht)) { ClosePanel(); return; }
    if (Handset.App==EApp::Map)
        Handset.MapZoom=FMath::FInterpConstantTo(Handset.MapZoom,Handset.bLocalMap ? 1.f : 0.f,Dt,1.9f);
    if (Touch.Age<FTouch::Release)
    {
        Touch.Age+=FMath::Min(Dt,.06f);
        if (!Touch.Pending.IsNone() && Touch.Age>=Touch.PressTime())
        {
            const FName Action=Touch.Pending;
            Touch.Pending=NAME_None;
            Touch.Age=Touch.PressTime();
            ActivatePhone(Action,Yacht);
            if (Panel!=ESailingPanel::Phone) return;
        }
    }
    if (Handset.App!=EApp::Camera && Handset.App!=EApp::Gallery)
    {
        if (PhonePhotos) PhonePhotos->Stop();
        return;
    }
    if (!PhonePhotos) PhonePhotos=MakeShared<FPhonePhotos>();
    if (Handset.App==EApp::Camera)
    {
        const double Step=Dt*75./Handset.Zoom;
        Handset.Aim.Yaw=FRotator::NormalizeAxis(Handset.Aim.Yaw+Step*(IsInputKeyDown(EKeys::D)-IsInputKeyDown(EKeys::A)));
        Handset.Aim.Pitch=FMath::Clamp(Handset.Aim.Pitch+Step*(IsInputKeyDown(EKeys::W)-IsInputKeyDown(EKeys::S)),-170.,170.);
    }
    PhonePhotos->Update(*this,Yacht,Handset);
}

void ASailingPlayerController::ActivatePhone(FName Name,ASailingYachtPawn& Yacht)
{
    auto& S=Handset;
    const int32 I=Name.GetNumber()-1;
    const FString Button=Name.GetPlainNameString();
    if (Name==TEXT("PhoneBack") || Name==TEXT("PhotoClose") || Name==TEXT("HangUp") ||
        Name==TEXT("Cancel") || Name==TEXT("FinanceOverview")) PhoneBack();
    else if (Button==TEXT("PhonePage") && I>=0 && I<=int32(EApp::Recent)) SelectApp(EApp(I));
    else if (Name==TEXT("PhoneZoom")) S.bLocalMap=!S.bLocalMap;
    else if (Name==TEXT("ChartPage")) OpenPanel(ESailingPanel::Chart);
    else if (Button==TEXT("PhoneAction")) UsePhone(I);
    else if (S.App==EApp::Tasks && Yacht.Meridian())
    {
        const auto Completed=Yacht.Meridian()->PhoneAccount().LocalAwards;
        S.Feedback.Reset();
        if (Name==TEXT("NextTrial"))
        {
            S.Practice.Choice=S.Practice.Available(Completed);
            S.Practice.Choice=S.Practice.Available(Completed,true);
        }
        else if (Name==TEXT("NextRoute"))
        {
            auto* Purse=GetGameInstance()->GetSubsystem<USailingWallet>();
            S.Feedback=Sailing::Localization::String(Yacht.Meridian()->ServiceAction(
                EMeridianService::Port,Sailing::Missions::PhoneNext,Yacht,*Purse));
        }
    }
    else if (S.App==EApp::Dialler)
    {
        if (Button==TEXT("Dial")) S.Dial(I);
        else if (Button==TEXT("Contact") && I>=0 && I<ContactCount)
        {
            S.Number=FString::FromInt(FirstNumber+I);
            S.bCalling=true;
            S.Focus=NAME_None;
        }
    }
    else if (S.App==EApp::Camera && PhonePhotos)
    {
        if (Name==TEXT("Shutter"))
        {
            PhonePhotos->Shoot(*this,Yacht,S);
            if (PhonePhotos->Capturing()) InterfaceCue(TEXT("Gadget_CameraShutter"));
        }
        else if (Name==TEXT("LensZoom")) S.Zoom=S.Zoom<2.f ? 2.f : S.Zoom<4.f ? 4.f : 1.f;
    }
    else if (S.App==EApp::Gallery && PhonePhotos)
    {
        if (Button==TEXT("Photo") && I>=0 && I<PhonePhotos->Count()) S.Photo=I;
        else if (Name==TEXT("Previous") || Name==TEXT("Next"))
        {
            const int32 D=Name==TEXT("Next") ? 1 : -1;
            if (S.Photo!=INDEX_NONE)
            {
                S.Photo=FMath::Clamp(S.Photo+D,0,PhonePhotos->Count()-1);
                S.Page=S.Photo/FPhonePhotos::PageSize;
            }
            else S.Page=FMath::Clamp(S.Page+D,0,PhonePhotos->Pages()-1);
        }
        if (Button==TEXT("Photo")) S.Focus=NAME_None;
    }
    else if (S.App==EApp::Finance || S.App==EApp::Market || S.App==EApp::Transport)
    {
        S.Feedback.Reset();
        if (Button==TEXT("Deal") && I>=0 && I<int32(EDeal::None))
        {
            S.Pending=EDeal(I);
            S.Focus=TEXT("Confirm");
            if (S.App==EApp::Finance && Yacht.Meridian())
            {
                const auto Offer=Yacht.Meridian()->PhoneOffer(S.Pending);
                if (Yacht.Meridian()->PhoneAccount().Influence<Offer.Influence || Coins()<Offer.Price)
                    S.Focus=TEXT("Cancel");
            }
        }
        else if (Name==TEXT("Confirm") && S.Pending!=EDeal::None && Yacht.Meridian())
        {
            auto* Purse=GetGameInstance()->GetSubsystem<USailingWallet>();
            const auto Result=Yacht.Meridian()->PhoneTransaction(S,Yacht,*Purse);
            S.ResetPage();
            if (S.App==EApp::Finance) S.FinancePage=EFinancePage::Investments;
            S.Feedback=Result;
        }
        else if (S.App==EApp::Finance && Yacht.Meridian())
        {
            if (Name==TEXT("FinanceActivity") || Name==TEXT("Investments"))
            {
                S.FinancePage=Name==TEXT("FinanceActivity") ? EFinancePage::Activity : EFinancePage::Investments;
                S.Focus=NAME_None;
                return;
            }
            const FFinancePlan Plan(*Yacht.Meridian(),Wallet());
            if (Name==TEXT("PreviousGoal")) Yacht.Meridian()->TrackSavingsGoal(Plan.Previous);
            else if (Name==TEXT("NextGoal")) Yacht.Meridian()->TrackSavingsGoal(Plan.Next);
            else if (Name==TEXT("OpenGoal") && !Plan.Id.IsNone())
            {
                if (Plan.Destination==EApp::Map)
                {
                    SelectApp(EApp::Map);
                    const auto& Stop=Sailing::Islands::FirstStop(Plan.Service);
                    const auto Title=Sailing::Localization::String(Sailing::Islands::ServiceTitle(Plan.Service))+
                        TEXT(" · ")+Sailing::Localization::String(Stop.Name);
                    Chart.SetMission(Sailing::Meridian::OriginM+Stop.Pier(),Title,Yacht,ESailingMission::Service);
                    return;
                }
                if (Plan.Destination==EApp::Finance) S.FinancePage=EFinancePage::Investments;
                else SelectApp(Plan.Destination);
                S.Focus=Plan.Focus;
            }
            else if (Name==TEXT("OpenTrial") || Name==TEXT("ClaimDelivery") || Name==TEXT("ClaimReport"))
            {
                SelectApp(EApp::Tasks);
                S.Focus=FName(TEXT("PhoneAction"),Name==TEXT("OpenTrial") ? 1 : Name==TEXT("ClaimDelivery") ? 2 : 3);
            }
            else if (Name==TEXT("ReadyOrders"))
            {
                SelectApp(EApp::Messages);
                S.Focus=Plan.ReadyOrder;
            }
        }
    }
}

bool ASailingPlayerController::PhoneKey(FKey Key)
{
    auto& S=Handset;
    auto* HUD=Cast<ASailingTrialHUD>(GetHUD());
    auto* Yacht=GetPawn<ASailingYachtPawn>();
    if (!HUD || !Yacht) return true;
    const FVector2D Dir(int32(Key==EKeys::Right)-int32(Key==EKeys::Left),int32(Key==EKeys::Down)-int32(Key==EKeys::Up));
    if (!Dir.IsZero())
    {
        S.Focus=HUD->NavigatePhone(S.Focus,Dir);
        return true;
    }
    const FKey KeysByDigit[]={EKeys::Zero,EKeys::One,EKeys::Two,EKeys::Three,EKeys::Four,
        EKeys::Five,EKeys::Six,EKeys::Seven,EKeys::Eight,EKeys::Nine};
    const FKey NumPad[]={EKeys::NumPadZero,EKeys::NumPadOne,EKeys::NumPadTwo,EKeys::NumPadThree,
        EKeys::NumPadFour,EKeys::NumPadFive,EKeys::NumPadSix,EKeys::NumPadSeven,EKeys::NumPadEight,EKeys::NumPadNine};
    int32 Digit=INDEX_NONE;
    for (int32 I=0; I<10; ++I) if (Key==KeysByDigit[I] || Key==NumPad[I]) Digit=I;

    FName Action;
    const bool bEnter=Key==EKeys::Enter || Key==EKeys::SpaceBar;
    if ((S.App==EApp::Map || S.App==EApp::Camera) && (Key==EKeys::Equals || Key==EKeys::Add || Key==EKeys::Hyphen || Key==EKeys::Subtract))
    {
        const bool bIn=Key==EKeys::Equals || Key==EKeys::Add;
        if (S.App==EApp::Map) S.bLocalMap=bIn;
        else S.Zoom=FMath::Clamp(S.Zoom*(bIn ? 2.f : .5f),1.f,4.f);
        return true;
    }
    if (Key==EKeys::Home) Action=AppButton(EApp::Home);
    else if (Key==EKeys::End) Action=AppButton(EApp::Recent);
    else if (Key==EKeys::BackSpace)
    {
        if (S.App==EApp::Dialler && !S.Number.IsEmpty() && !S.bCalling) Action=FName(TEXT("Dial"),13);
        else Action=TEXT("PhoneBack");
    }
    else if (bEnter && (S.App!=EApp::Dialler || !S.Focus.IsNone()))
    {
        Action=HUD->NavigatePhone(S.Focus,FVector2D::ZeroVector);
        if (S.App==EApp::Camera && (Key==EKeys::SpaceBar || S.Focus.IsNone())) Action=TEXT("Shutter");
        FVector2D UV;
        if (S.App==EApp::Camera) ActivatePhone(Action,*Yacht);
        else if (HUD->PhoneTarget(Action,UV)) TouchPhone(Action,UV);
        return true;
    }
    else if (S.App==EApp::Dialler)
    {
        if (bEnter && S.bCalling) Action=TEXT("HangUp");
        else if (Digit>=0 || bEnter) Action=FName(TEXT("Dial"),bEnter ? 14 : Digit+1);
    }
    else if (S.Pending!=EDeal::None) return true;
    else if (Digit>=1 && Digit<=(S.App==EApp::Home ? 9 : 3)) Action=AppButton(EApp(Digit-1));
    else if (Digit==0 && S.App==EApp::Home) Action=AppButton(EApp::Gallery);
    else if (S.App==EApp::Tasks && Digit==8) Action=TEXT("NextTrial");
    else if (S.App==EApp::Tasks && Digit==9) Action=TEXT("NextRoute");
    else if (Digit>=4 && Digit<=7) Action=FName(TEXT("PhoneAction"),Digit-3);
    if (!Action.IsNone())
    {
        // Keep the existing immediate shortcuts, including number sequences.
        FVector2D UV;
        Touch.Pending=NAME_None;
        if (S.App!=EApp::Camera && HUD->PhoneTarget(Action,UV)) TouchPhone(NAME_None,UV);
        ActivatePhone(Action,*Yacht);
    }
    return true;
}
