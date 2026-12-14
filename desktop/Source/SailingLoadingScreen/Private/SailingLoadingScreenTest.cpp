#include "SailingLoadingScreen.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Layout/ArrangedChildren.h"
#include "Misc/AutomationTest.h"
#include "Widgets/SWidget.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSailingLoadingScaleTest, "Sailing.Controls.LoadingScale",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FSailingLoadingScaleTest::RunTest(const FString&)
{
    for (float Scale : {1.f, 2.f})
    {
        auto Widget = Sailing::MakeLoadingScreen();
        Widget->SlatePrepass(Scale);
        FGeometry Geometry = FGeometry::MakeRoot(FVector2f(3840, 2160) / Scale, FSlateLayoutTransform(Scale));
        // Follow the full-screen containers to the first constrained box before any paint.
        while (Widget->GetType() != FName(TEXT("SBox")))
        {
            FArrangedChildren Children(EVisibility::Visible);
            Widget->ArrangeChildren(Geometry, Children);
            if (!TestEqual(TEXT("Single loading card"), Children.Num(), 1)) return false;
            Widget = Children[0].Widget;
            Geometry = Children[0].Geometry;
        }
        TestEqual(TEXT("First-frame card width in pixels"), float(Geometry.GetAbsoluteSize().X), 840.f);
    }
    return true;
}
#endif
