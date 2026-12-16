// Skid Patrol 2219

#include "Misc/AutomationTest.h"
#include "SkidMissionScore.h"
#include "SkidPatrolHUD.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace SkidScenePanelTestSupport
{
	/** A loss on the 50 s par: the escape at 64 s with 30 percent of the armour gone, or a wreck at 40 s. */
	FSkidMissionResult LossResult(float Seconds)
	{
		FSkidMissionResult Result;
		Result.ObjectivesTotal = 1;
		Result.ObjectivesComplete = 0;
		Result.bPrimaryComplete = false;
		Result.Seconds = Seconds;
		Result.ParSeconds = 50.f;
		Result.HullLost = 0.3f;
		return Result;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidHudScenePanelLines, "SkidPatrol.Game.Hud.ScenePanelLines", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidHudScenePanelLines::RunTest(const FString& Parameters)
{
	// Index is zero-based: the second of six lines reads "Line 2 of 6".
	TArray<FString> Lines;
	ASkidPatrolHUD::ScenePanelLines(TEXT("Dispatcher"), TEXT("Keep your line."), 1, 6, Lines);

	TestEqual(TEXT("four panel lines"), Lines.Num(), 4);
	if (Lines.Num() != 4)
	{
		return false;
	}
	TestEqual(TEXT("the speaker line"), Lines[0], FString(TEXT("Dispatcher")));
	TestEqual(TEXT("the dialogue line"), Lines[1], FString(TEXT("Keep your line.")));
	TestEqual(TEXT("the progress line counts from one"), Lines[2], FString(TEXT("Line 2 of 6")));
	TestTrue(TEXT("the controls line names Next"), Lines[3].Contains(TEXT("Next")));
	TestTrue(TEXT("the controls line names Skip"), Lines[3].Contains(TEXT("Skip")));
	TestEqual(TEXT("the controls line matches the helper"), Lines[3], ASkidPatrolHUD::SceneControlsLine());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidHudLossShowsCauseAndRetry, "SkidPatrol.Game.Hud.LossShowsCauseAndRetry", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidHudLossShowsCauseAndRetry::RunTest(const FString& Parameters)
{
	using namespace SkidScenePanelTestSupport;
	const FString RetryLine = ASkidPatrolHUD::RetryLine();

	// Each loss names its cause on the first line and ends on the retry key. A wreck and an escape both count.
	const struct FLossCase
	{
		ESkidInterceptState State;
		float Seconds;
		const TCHAR* Name;
	} Cases[] = {
		{ESkidInterceptState::FailedDestroyed, 40.f, TEXT("a wreck")},
		{ESkidInterceptState::FailedEscaped, 64.f, TEXT("an escape")},
	};

	for (const FLossCase& Case : Cases)
	{
		const FString Headline = ASkidPatrolHUD::ResultHeadline(Case.State);
		TestFalse(FString::Printf(TEXT("%s: the cause has a headline"), Case.Name), Headline.IsEmpty());

		TArray<FString> Lines;
		ASkidPatrolHUD::ResultLines(Case.State, LossResult(Case.Seconds), Lines);
		TestTrue(FString::Printf(TEXT("%s: the headline is on the panel"), Case.Name), Lines.Contains(Headline));
		TestTrue(FString::Printf(TEXT("%s: the panel has lines"), Case.Name), Lines.Num() > 1);
		TestEqual(FString::Printf(TEXT("%s: the last line is the retry key"), Case.Name), Lines.Last(), RetryLine);
	}
	return true;
}

#endif
