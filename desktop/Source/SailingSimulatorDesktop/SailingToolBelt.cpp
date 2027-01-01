#include "SailingToolBelt.h"

#include "InputKeyEventArgs.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "SailingExplorer.h"
#include "SailingPlayerController.h"
#include "SailingMegaIsland.h"
#include "SailingSandSpray.h"
#include "SailingTrial.h"
#include "SailingVoyageSound.h"

bool ASailingPlayerController::CanEquip(const ASailingYachtPawn& Yacht) const
{
    const auto& Explorer = Yacht.Explorer();
    const auto Mode = Explorer.Mode();
    return Panel == ESailingPanel::None && !Yacht.IsCinematic() && Yacht.PhoneLift() == 0.f &&
        !SignalShot.IsValid() && !Explorer.Incapacitated() && !bRearLook &&
        (Mode == ESkipperMode::Helm || Mode == ESkipperMode::Deck || Mode == ESkipperMode::Shore);
}

bool ASailingPlayerController::ToolInput(ASailingYachtPawn& Yacht, const FInputKeyEventArgs& Params)
{
    const FKey Key = Params.Key;
    const bool bPressed = Params.Event == IE_Pressed;
    if (Key == EKeys::U && !Belt.bOpen && bPressed && CanEquip(Yacht) && !HasShortcutModifier(Yacht.Explorer().Away()))
    {
        Drag = EDrag::None;
        PickupPressTime = LastTapTime = -1.;
        Yacht.Explorer().ClearInput();
        const auto Held = Belt.Equipped;
        Belt = {};
        Belt.Equipped = Held;
        Belt.bOpen = true;
        InterfaceCue(TEXT("UI_Tab"));
        return true;
    }
    if (Belt.bOpen)
    {
        const auto Before = Belt.Hovered();
        if (Key == EKeys::U && Params.Event == IE_Released)
        {
            Belt = {};
            if (CanEquip(Yacht)) Belt.Equipped = Before;
            NoticeUntil = 0.;
            InterfaceCue(TEXT("UI_Click"));
        }
        else if (bPressed && Key == EKeys::Escape) Belt.bOpen = false;
        else if (Params.Event == IE_Axis && (Key == EKeys::MouseX || Key == EKeys::MouseY))
        {
            static const bool bOffscreen = FParse::Param(FCommandLine::Get(), TEXT("RenderOffscreen"));
            if (!bOffscreen || Params.IsSimulatedInput())
            {
                const double Delta = Params.AmountDepressed / 90.;
                Belt.Cursor += Key == EKeys::MouseX ? FVector2D(Delta, 0.) : FVector2D(0., -Delta);
                Belt.Cursor = Belt.Cursor.GetClampedToMaxSize(1.);
            }
        }
        else if (bPressed)
        {
            if (Key == EKeys::Up || Key == EKeys::One) Belt.Cursor = Belt.Direction(ESailingTool::Binoculars);
            if (Key == EKeys::Right || Key == EKeys::Two) Belt.Cursor = Belt.Direction(ESailingTool::Flare);
            if (Key == EKeys::Left || Key == EKeys::Three) Belt.Cursor = Belt.Direction(ESailingTool::Shovel);
            if (Key == EKeys::Down) Belt.Cursor = FVector2D::ZeroVector;
        }
        if (Belt.bOpen && Belt.Hovered() != Before) InterfaceCue(TEXT("UI_Hover"));
        return true;
    }
    if (Belt.Equipped == ESailingTool::None) return false;
    if (!CanEquip(Yacht) || (bPressed && (Key == EKeys::Escape || Key == EKeys::V ||
        Key == EKeys::P || Key == EKeys::MiddleMouseButton || Key == EKeys::T)))
    {
        Belt = {};
        return Key == EKeys::Escape;
    }
    if (Key == EKeys::MouseWheelAxis) return true;
    if (Key != EKeys::LeftMouseButton && Key != EKeys::RightMouseButton) return false;
    if (Params.Event == IE_Released && Key == EKeys::LeftMouseButton) Belt.bDigHeld = false;
    if (!bPressed && Params.Event != IE_DoubleClick) return true;
    if (Belt.Equipped == ESailingTool::Binoculars) Belt.bLooking = !Belt.bLooking;
    else if (Belt.Equipped == ESailingTool::Flare)
        Signal(Yacht, Key == EKeys::LeftMouseButton ? EKeys::F : EKeys::G, true);
    else if (Key == EKeys::LeftMouseButton)
    {
        Belt.bDigHeld = true;
        if (Belt.Stroke == 0.f) Belt.Stroke = UE_SMALL_NUMBER;
    }
    return true;
}

void ASailingPlayerController::AdvanceTools(ASailingYachtPawn& Yacht, float Dt)
{
    using Sailing::Sand::FStroke;
    const float Step = FMath::Min(Dt, .1f);
    if (auto* Sand = MovingSand.Get(); Sand && !Sand->Advance(Step)) MovingSand.Reset();
    if (!Belt.bOpen && Belt.Equipped == ESailingTool::None) return;
    if (!CanEquip(Yacht)) { Belt = {}; return; }
    if (Belt.bOpen) return;
    if (Belt.Equipped==ESailingTool::Shovel)
    {
        // Blend straight into the wind-up on an immediate click. Even a
        // short tap still reaches the original contact time and aim point.
        Belt.ShovelDraw=FMath::Min(1.f,Belt.ShovelDraw+Step/(Belt.Stroke>0.f ? .255f : .46f));
    }
    Belt.Lift = FMath::Clamp(Belt.Lift + Step * (Belt.bLooking ? 2.8f : -3.6f), 0.f, 1.f);
    if (Belt.Stroke <= 0.f) return;
    double Remaining = Step;
    if (Belt.Stroke < .4f)
    {
        const double Windup = (FStroke::Contact-Belt.Stroke)*FStroke::ContactTime/FStroke::Contact;
        if (Remaining+UE_SMALL_NUMBER < Windup)
        {
            Belt.Stroke += float(Remaining*FStroke::Contact/FStroke::ContactTime);
            return;
        }
        Remaining = FMath::Max(0.,Remaining-Windup);
        Belt.Stroke = .4f;
        // Commit just once. A very fast re-equip can interrupt the recovery.
        if (auto* Sand = MovingSand.Get()) Sand->Finish();
        MovingSand.Reset();
        USailingSandSpray* Motion = nullptr;
        const auto& Explorer = Yacht.Explorer();
        if (Explorer.Mode() == ESkipperMode::Shore && Yacht.Meridian() &&
            Yacht.Meridian()->DigSand(Explorer.GetComponentLocation(), Explorer.GetForwardVector(), &Motion))
        {
            MovingSand = Motion;
            Belt.Scoop = Motion->Stroke();
            Motion->Advance(Remaining);
            VoyageSound->Cue(ESailingCue::Dig);
            if (RecentNotice == TEXT("Aim at sand within reach")) NoticeUntil = 0.;
        }
        else Notice(TEXT("Aim at sand within reach"));
    }
    const double Rate = (1.-FStroke::Contact)/(Belt.Scoop.Duration-FStroke::ContactTime);
    const double Phase = Belt.Stroke + Remaining*Rate;
    if (Phase < 1.) Belt.Stroke = float(Phase);
    else
    {
        // Carry the subframe remainder across a held stroke, even at 30 Hz.
        Belt.Stroke = Belt.bDigHeld ? FMath::Max(UE_SMALL_NUMBER,float((Phase-1.)/Rate*FStroke::Contact/FStroke::ContactTime)) : 0.f;
        Belt.Scoop = {};
    }
}
