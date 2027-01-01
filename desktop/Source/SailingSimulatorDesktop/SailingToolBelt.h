#pragma once

#include "SailingHandTools.h"
#include "SailingSand.h"

struct FSailingToolBelt
{
    ESailingTool Equipped = ESailingTool::None;
    bool bOpen = false;
    FVector2D Cursor = FVector2D::ZeroVector;
    bool bLooking = false;
    float Lift = 0.f;
    float ShovelDraw = 0.f;
    float Stroke = 0.f;
    Sailing::Sand::FStroke Scoop;
    bool bDigHeld = false;

    // The pointer is relative to the centre, with positive Y down as on the HUD.
    static FVector2D Direction(ESailingTool Tool)
    {
        switch (Tool)
        {
        case ESailingTool::Binoculars: return {0., -1.};
        case ESailingTool::Flare: return {.8660254, .5};
        case ESailingTool::Shovel: return {-.8660254, .5};
        default: return FVector2D::ZeroVector;
        }
    }

    ESailingTool Hovered() const
    {
        if (Cursor.SizeSquared() < .18 * .18) return ESailingTool::None;
        if (-Cursor.Y > FMath::Abs(Cursor.X) / FMath::Sqrt(3.)) return ESailingTool::Binoculars;
        return Cursor.X > 0. ? ESailingTool::Flare : ESailingTool::Shovel;
    }

    float Magnification() const
    {
        return 1.f + 9.f * FMath::SmoothStep(.75f, 1.f, Lift);
    }
};
