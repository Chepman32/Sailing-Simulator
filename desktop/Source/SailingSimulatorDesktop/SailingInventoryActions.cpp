#include "SailingPlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Framework/Application/SlateApplication.h"
#include "SailingDiveBuoy.h"
#include "SailingExplorer.h"
#include "SailingMegaIsland.h"
#include "SailingLocalization.h"
#include "SailingPickup.h"
#include "SailingTrial.h"
#include "SailingWallet.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

using namespace Sailing::Cargo;
namespace InventoryLoc = Sailing::Localization;

int32 ASailingPlayerController::InventoryLength() const { return bCatalogue ? ItemCount - GearCount : SlotCount; }
ESailingGear ASailingPlayerController::InventoryItem(int32 I) const
{
    if (I < 0 || I >= InventoryLength()) return EItem::None;
    return bCatalogue ? EItem(GearCount + I) : Wallet().Slot(I).Item;
}
ESailingGear ASailingPlayerController::SelectedGear() const { return InventoryItem(InventorySelection()); }
void ASailingPlayerController::SelectInventorySlot(int32 I)
{
    if (I >= 0 && I < InventoryLength()) (bCatalogue ? CatalogueSelection : HoldSelection) = I;
}
bool ASailingPlayerController::AtHarbour(const ASailingYachtPawn& Yacht) const
{
    return Yacht.HasCoralCoast() && (AtQuay(Yacht.WorldFocus()) ||
        (Yacht.Meridian() && Yacht.Meridian()->AtService(Yacht.WorldFocus())));
}
bool ASailingPlayerController::CanActivateInventory(const ASailingYachtPawn& Yacht) const
{
    const EItem Item = SelectedGear();
    if (Item == EItem::None) return false;
    const auto& Bag = Wallet();
    if (bCatalogue) return AtHarbour(Yacht) && Bag.CanBuy(Item);
    if (IsGear(Item)) return CanUseGear(Item);
    const auto& Diver = Yacht.Explorer();
    if (Item == EItem::EmptyFlask)
        return AtHarbour(Yacht) && Bag.CanSwapCylinder(HoldSelection);
    if (Item == EItem::FullFlask)
        return !IsPaused() && Diver.Mode() == ESkipperMode::Swim && Diver.DepthM() > .5f &&
            Diver.AirFraction() < .999f && Bag.CanSwapCylinder(HoldSelection);
    if (Item == EItem::Ration) return !IsPaused() && Diver.RationRemaining() <= 0.f;
    if (Item == EItem::Buoy)
        return !IsPaused() && (Diver.Mode() == ESkipperMode::Helm || Diver.Mode() == ESkipperMode::Swim ||
            Diver.Mode() == ESkipperMode::JetSki) && !Chart.NearbyBuoy(Yacht);
    return Item != EItem::Ticket;
}
void ASailingPlayerController::ActivateInventory(ASailingYachtPawn& Yacht)
{
    if (Panel != ESailingPanel::Gear || !CanActivateInventory(Yacht)) return;
    auto* Bag = GetGameInstance()->GetSubsystem<USailingWallet>();
    const EItem Item = SelectedGear();
    if (bCatalogue)
    {
        if (Bag->Buy(Item)) Notice(InventoryLoc::Format(TEXT("Bought: {0}"), {InventoryLoc::String(Get(Item).Name)}));
    }
    else if (IsGear(Item)) UseGear(Yacht);
    else if (Item == EItem::EmptyFlask)
    {
        if (Bag->SwapCylinder(HoldSelection)) Notice(InventoryLoc::String(TEXT("Cylinder refilled")));
    }
    else if (Item == EItem::FullFlask)
    {
        if (Bag->SwapCylinder(HoldSelection)) Yacht.Explorer().UseReserveAir();
    }
    else if (Item == EItem::Ration)
    {
        if (Bag->Take(HoldSelection)) Yacht.Explorer().EatRation();
    }
    else if (Item == EItem::Buoy) NameMarker(Yacht);
    else SellSelection(false);
}
void ASailingPlayerController::CraftInventory(ASailingYachtPawn& Yacht)
{
    if (Panel!=ESailingPanel::Gear || !bCatalogue || Yacht.Explorer().Incapacitated()) return;
    auto* Bag=GetGameInstance()->GetSubsystem<USailingWallet>();
    if (!Bag) return;
    auto* Island=Yacht.Meridian();
    if (Island) Island->InitFieldCollection(*Bag);
    TArray<int32> Before;
    const int64 Balance=Bag->Balance();
    if (Island) Bag->ReadSnapshot(Before);
    const auto Item=SelectedGear();
    switch (Bag->Craft(Item))
    {
    case ESailingCraftResult::Crafted:
        if (Island && !Island->SaveFieldInventory(*Bag))
        {
            Bag->RestoreSnapshot(Balance,Before);
            Notice(InventoryLoc::String(TEXT("Could not save. Materials were not spent.")));
            return;
        }
        Notice(InventoryLoc::Format(TEXT("Crafted: {0}"),{InventoryLoc::String(Get(Item).Name)}));
        return;
    case ESailingCraftResult::MissingMaterials: Notice(InventoryLoc::String(TEXT("Not enough materials"))); return;
    case ESailingCraftResult::NoSpace: Notice(InventoryLoc::String(TEXT("Inventory full"))); return;
    default: return;
    }
}

void ASailingPlayerController::SellSelection(bool bStack)
{
    if (Panel != ESailingPanel::Gear || bCatalogue) return;
    const int32 Paid = GetGameInstance()->GetSubsystem<USailingWallet>()->Sell(HoldSelection, bStack);
    if (Paid) Notice(InventoryLoc::Format(TEXT("Sale +{0}"), {Paid}));
}
ASailingDiveBuoy* ASailingPlayerController::AimedMarker(const ASailingYachtPawn& Yacht) const
{
    const auto& Explorer = Yacht.Explorer();
    if (Explorer.DepthM() > 2.f || !PlayerCameraManager) return nullptr;
    auto* Marker = Chart.NearbyBuoy(Yacht);
    if (!Marker) return nullptr;
    FVector Eye;
    FRotator Rotation;
    PlayerCameraManager->GetCameraViewPoint(Eye, Rotation);
    const Sailing::FPickupAim Aim{Eye, Rotation.Vector(), Yacht.WorldFocus()};
    const FBoxSphereBounds& Bounds = Marker->MarkerBounds();
    return Aim.AlignmentTo(*GetWorld(), Bounds.Origin, Bounds.SphereRadius, 650.) > 0. ? Marker : nullptr;
}

void ASailingPlayerController::RecoverMarker(ASailingYachtPawn& Yacht)
{
    if (IsPaused()) return;
    if (auto* Marker = AimedMarker(Yacht); Marker && GetGameInstance()->GetSubsystem<USailingWallet>()->Add(EItem::Buoy))
    {
        Chart.RecoverBuoy(*Marker);
        Notice(InventoryLoc::String(TEXT("Buoy recovered")));
    }
}
void ASailingPlayerController::CloseMarkerName()
{
    if (!MarkerNameWidget) return;
    if (auto* Port = GetWorld()->GetGameViewport()) Port->RemoveViewportWidgetContent(MarkerNameWidget.ToSharedRef());
    MarkerNameWidget.Reset();
    if (FSlateApplication::IsInitialized()) FSlateApplication::Get().SetAllUserFocusToGameViewport();
}
void ASailingPlayerController::NameMarker(ASailingYachtPawn& Yacht)
{
    auto* Port = Yacht.GetWorld()->GetGameViewport();
    if (!Port || MarkerNameWidget) return;
    const auto Submit = [this](const FText& Text) {
        const FString Name = Text.ToString().TrimStartAndEnd().Left(32);
        auto* Boat = GetPawn<ASailingYachtPawn>();
        if (Name.IsEmpty() || !Boat || bCatalogue || SelectedGear() != EItem::Buoy || !CanActivateInventory(*Boat)) return;
        if (Chart.DeployBuoy(*Boat, Name))
        {
            GetGameInstance()->GetSubsystem<USailingWallet>()->Take(HoldSelection);
            Notice(Name);
        }
        CloseMarkerName();
    };
    const auto Font = InventoryLoc::Font(TEXT("Regular"), 11);
    const TSharedRef<SEditableTextBox> Input = SNew(SEditableTextBox)
        .Font(Font).Text(InventoryLoc::Text(TEXT("Dive site"))).SelectAllTextWhenFocused(true)
        .OnTextCommitted_Lambda([this, Submit](const FText& Text, ETextCommit::Type Method) {
            if (Method == ETextCommit::OnEnter) Submit(Text);
            else if (Method == ETextCommit::OnCleared) CloseMarkerName();
        });
    MarkerNameWidget = SNew(SBorder).HAlign(HAlign_Center).VAlign(VAlign_Center)
        .BorderBackgroundColor(FLinearColor(.02f,.06f,.07f,.94f))
        [SNew(SBox).WidthOverride(360)[SNew(SVerticalBox)
            + SVerticalBox::Slot().AutoHeight().Padding(0, 8)[SNew(STextBlock).Font(Font).Text(InventoryLoc::Text(TEXT("Dive site name")))]
            + SVerticalBox::Slot().AutoHeight()[Input]
            + SVerticalBox::Slot().AutoHeight().Padding(0, 8)[SNew(SHorizontalBox)
                + SHorizontalBox::Slot().FillWidth(1)[SNew(SButton)
                    .OnClicked_Lambda([Submit, Input] { Submit(Input->GetText()); return FReply::Handled(); })
                    [SNew(STextBlock).Font(Font).Text(InventoryLoc::Text(TEXT("Place buoy")))]]
                + SHorizontalBox::Slot().FillWidth(1)[SNew(SButton)
                    .OnClicked_Lambda([this] { CloseMarkerName(); return FReply::Handled(); })
                    [SNew(STextBlock).Font(Font).Text(InventoryLoc::Text(TEXT("Cancel")))]]]]];
    MarkerNameWidget->SetFlowDirectionPreference(InventoryLoc::IsRightToLeft()
        ? EFlowDirectionPreference::RightToLeft : EFlowDirectionPreference::LeftToRight);
    Port->AddViewportWidgetContent(MarkerNameWidget.ToSharedRef(), 50);
    FSlateApplication::Get().SetKeyboardFocus(Input, EFocusCause::SetDirectly);
}
