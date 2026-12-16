// Skid Patrol 2219

#include "Misc/AutomationTest.h"
#include "SkidMissionScore.h"
#include "SkidPatrolHUD.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace SkidInterceptHudTestSupport
{
	/** A clean escape at 64 s with 30 percent of the armour gone, on the route's 50 s par. */
	FSkidMissionResult EscapeResult()
	{
		FSkidMissionResult Result;
		Result.ObjectivesTotal = 1;
		Result.ObjectivesComplete = 0;
		Result.bPrimaryComplete = false;
		Result.Seconds = 64.f;
		Result.ParSeconds = 50.f;
		Result.HullLost = 0.3f;
		return Result;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidHudResultHeadlines, "SkidPatrol.Game.Hud.ResultHeadlines", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidHudResultHeadlines::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("a stopped courier"), ASkidPatrolHUD::ResultHeadline(ESkidInterceptState::Won), FString(TEXT("COURIER STOPPED")));
	TestEqual(TEXT("an escaped courier"), ASkidPatrolHUD::ResultHeadline(ESkidInterceptState::FailedEscaped), FString(TEXT("COURIER THROUGH THE GATE")));
	TestEqual(TEXT("a wreck"), ASkidPatrolHUD::ResultHeadline(ESkidInterceptState::FailedDestroyed), FString(TEXT("SKID DESTROYED")));
	TestTrue(TEXT("no headline while running"), ASkidPatrolHUD::ResultHeadline(ESkidInterceptState::Running).IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidHudResultFormatters, "SkidPatrol.Game.Hud.ResultFormatters", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidHudResultFormatters::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("time, one decimal"), ASkidPatrolHUD::FormatResultTime(64.04), FString(TEXT("TIME 64.0 s")));
	TestEqual(TEXT("armour, whole percent"), ASkidPatrolHUD::FormatArmourLost(0.3f), FString(TEXT("ARMOUR LOST 30%")));
	TestEqual(TEXT("armour clamps high"), ASkidPatrolHUD::FormatArmourLost(1.7f), FString(TEXT("ARMOUR LOST 100%")));
	TestEqual(TEXT("armour clamps low"), ASkidPatrolHUD::FormatArmourLost(-0.2f), FString(TEXT("ARMOUR LOST 0%")));
	TestEqual(TEXT("par, whole seconds"), ASkidPatrolHUD::FormatPar(50.f), FString(TEXT("PAR 50 s")));

	FSkidMissionResult AtPar;
	AtPar.ObjectivesTotal = 1;
	AtPar.ObjectivesComplete = 1;
	AtPar.bPrimaryComplete = true;
	AtPar.Seconds = 50.f;
	AtPar.ParSeconds = 50.f;
	TestEqual(TEXT("grade and points"), ASkidPatrolHUD::FormatGrade(AtPar), FString(TEXT("GRADE S  1000 PTS")));

	TestTrue(TEXT("retry line names R"), ASkidPatrolHUD::RetryLine().Contains(TEXT("R")));
	TestTrue(TEXT("retry line says retry"), ASkidPatrolHUD::RetryLine().Contains(TEXT("retry")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidHudResultLineOrder, "SkidPatrol.Game.Hud.ResultLineOrder", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidHudResultLineOrder::RunTest(const FString& Parameters)
{
	TArray<FString> Lines;
	ASkidPatrolHUD::ResultLines(ESkidInterceptState::FailedEscaped, SkidInterceptHudTestSupport::EscapeResult(), Lines);
	if (!TestEqual(TEXT("six result lines"), Lines.Num(), 6))
	{
		return false;
	}
	TestEqual(TEXT("headline first"), Lines[0], FString(TEXT("COURIER THROUGH THE GATE")));
	TestTrue(TEXT("time second"), Lines[1].StartsWith(TEXT("TIME")));
	TestTrue(TEXT("armour third"), Lines[2].StartsWith(TEXT("ARMOUR LOST")));
	TestTrue(TEXT("grade fourth"), Lines[3].StartsWith(TEXT("GRADE")));
	TestTrue(TEXT("par fifth"), Lines[4].StartsWith(TEXT("PAR")));
	TestTrue(TEXT("retry last"), Lines[5].Contains(TEXT("retry")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidHudResultLayoutAspect, "SkidPatrol.Game.Hud.ResultLayoutAspect", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidHudResultLayoutAspect::RunTest(const FString& Parameters)
{
	// Scale follows the height and clamps at both ends.
	TestEqual(TEXT("scale clamps low"), ASkidPatrolHUD::ResultPanelScale(100.f), 0.5f);
	TestEqual(TEXT("scale clamps high"), ASkidPatrolHUD::ResultPanelScale(5000.f), 2.f);

	// The panel stays on screen at the viewports the game ships to: 720p, 1080p, ultrawide, Steam Deck, portrait and a tiny window.
	const FVector2D Viewports[] = {
		FVector2D(1280.f, 720.f),
		FVector2D(1920.f, 1080.f),
		FVector2D(3440.f, 1440.f),
		FVector2D(1280.f, 800.f),
		FVector2D(800.f, 1280.f),
		FVector2D(640.f, 360.f),
	};
	for (const FVector2D& Viewport : Viewports)
	{
		const float Scale = ASkidPatrolHUD::ResultPanelScale(Viewport.Y);
		const FVector2D Size = ASkidPatrolHUD::ResultPanelSize(Scale);
		const FVector2D TopLeft = ASkidPatrolHUD::ResultPanelTopLeft(Viewport, Scale);
		const FString Name = FString::Printf(TEXT("%.0fx%.0f"), Viewport.X, Viewport.Y);
		TestTrue(*FString::Printf(TEXT("%s: panel inside the width"), *Name), TopLeft.X >= 0.f && TopLeft.X + Size.X <= Viewport.X);
		TestTrue(*FString::Printf(TEXT("%s: panel inside the height"), *Name), TopLeft.Y >= 0.f && TopLeft.Y + Size.Y <= Viewport.Y);
	}

	// The headline stays at least 24 px tall at the smallest scale.
	TestTrue(TEXT("headline at least 24 px at the smallest scale"), ASkidPatrolHUD::ResultHeadlineHeight(0.5f) >= 24.f);
	return true;
}

#endif
