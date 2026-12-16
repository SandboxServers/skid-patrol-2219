// Skid Patrol 2219

#include "Misc/AutomationTest.h"
#include "Misc/PackageName.h"
#include "SkidCourierRoute.h"
#include "SkidFixedStepClock.h"
#include "SkidInterceptObjective.h"
#include "SkidInterceptSim.h"
#include "SkidPracticeDroneModel.h"
#include "UObject/UObjectGlobals.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace SkidInterceptSimTestSupport
{
	/** The authored E1M01 courier route. Until it exists the E1M01 check warns and skips. */
	const TCHAR* E1M01RouteObjectPath = TEXT("/Game/Missions/E1M01/DA_E1M01_CourierRoute.DA_E1M01_CourierRoute");
	const TCHAR* E1M01RoutePackagePath = TEXT("/Game/Missions/E1M01/DA_E1M01_CourierRoute");

	/**
	 * The synthetic Harborline course, in centimetres: a 1,300 m courier line along +X, a gate at the path end, the
	 * service lane and the main channel as the reference pilots fly them, and the 350 m final straight from 950 m.
	 * The main channel is about 180 m longer than the service lane. Caller must RemoveFromRoot.
	 */
	USkidCourierRoute* MakeSyntheticRoute()
	{
		USkidCourierRoute* Route = NewObject<USkidCourierRoute>(GetTransientPackage());
		Route->AddToRoot();
		Route->PathCm = {FVector2D(0.f, 0.f), FVector2D(130000.f, 0.f)};
		Route->GateA = FVector2D(130000.f, -5000.f);
		Route->GateB = FVector2D(130000.f, 5000.f);
		Route->ForkCm = FVector2D(30000.f, 0.f);
		Route->CourierBranch = ESkidCourseBranch::ServiceLane;
		// Service lane: the bend at the fork, then a run at 12 m off the courier line. The clean drift covers the bend and
		// the run to index 3, about 252 m, which saves about 3.5 s over the same run at cruise.
		Route->ServiceLanePlayerPathCm = {FVector2D(-8000.f, 0.f), FVector2D(30000.f, 0.f), FVector2D(34000.f, 1200.f), FVector2D(55000.f, 1200.f), FVector2D(95000.f, 1200.f), FVector2D(95000.f, 0.f)};
		// Main channel: 160 m wide, about 180 m longer than the service lane. Its pilot reaches range of the courier after
		// the straight opens, so the fork choice changes the stop time.
		Route->MainChannelPlayerPathCm = {FVector2D(-8000.f, 0.f), FVector2D(30000.f, -16000.f), FVector2D(95000.f, -16000.f), FVector2D(95000.f, 0.f)};
		Route->ServiceLaneDriftStartIndex = 1;
		Route->ServiceLaneDriftEndIndex = 3;
		Route->CruiseSpeedCmPerSec = 2000.f;
		Route->StartLeadCm = 8000.f;
		Route->FinalStraightCm = 35000.f;
		// A botched service-lane run (no drift through the bend) loses this long at the bend entry: the wall scrape and
		// speed loss the brief describes. It must land after the main channel.
		Route->BotchedStallSeconds = 8.f;
		Route->ParSeconds = 50.f;
		return Route;
	}

	constexpr double Step = FSkidFixedStepClock::StepSeconds;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidInterceptSimIdleLoses, "SkidPatrol.Game.Intercept.IdleLoses", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidInterceptSimIdleLoses::RunTest(const FString& Parameters)
{
	USkidCourierRoute* Route = SkidInterceptSimTestSupport::MakeSyntheticRoute();

	const FSkidInterceptSimResult Result = FSkidInterceptSim::Run(Route, ESkidReferencePilot::Idle, SkidInterceptSimTestSupport::Step);
	TestFalse(TEXT("an idle run does not win"), Result.bWon);
	TestTrue(TEXT("an idle run ends at the gate"), Result.bGateCrossed);
	TestTrue(TEXT("the gate is crossed at 65 s on a 1,300 m course at 20 m/s"), FMath::IsNearlyEqual(Result.TerminalSeconds, 65.0, 0.1));
	TestEqual(TEXT("an idle run fires nothing"), Result.ShotsFired, 0);

	Route->RemoveFromRoot();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidInterceptSimServiceLaneWins, "SkidPatrol.Game.Intercept.ServiceLaneWins", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidInterceptSimServiceLaneWins::RunTest(const FString& Parameters)
{
	USkidCourierRoute* Route = SkidInterceptSimTestSupport::MakeSyntheticRoute();

	const FSkidInterceptSimResult Result = FSkidInterceptSim::Run(Route, ESkidReferencePilot::ServiceLaneClean, SkidInterceptSimTestSupport::Step);
	TestTrue(TEXT("the clean service-lane pilot wins"), Result.bWon);
	TestFalse(TEXT("the courier is stopped, not through the gate"), Result.bGateCrossed);
	// Shots only start on the final straight at 47.5 s, so the stop is no earlier than that.
	TestTrue(TEXT("the stop comes after the straight opens"), Result.TerminalSeconds > 47.5);
	TestTrue(TEXT("the stop comes before the botch window"), Result.TerminalSeconds < 52.0);
	TestEqual(TEXT("twenty hits stop the courier"), Result.HitsLanded, 20);
	TestEqual(TEXT("exactly twenty shots are fired: no overheat, no extra shots"), Result.ShotsFired, 20);

	Route->RemoveFromRoot();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidInterceptSimMainChannelWins, "SkidPatrol.Game.Intercept.MainChannelWins", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidInterceptSimMainChannelWins::RunTest(const FString& Parameters)
{
	USkidCourierRoute* Route = SkidInterceptSimTestSupport::MakeSyntheticRoute();

	const FSkidInterceptSimResult Service = FSkidInterceptSim::Run(Route, ESkidReferencePilot::ServiceLaneClean, SkidInterceptSimTestSupport::Step);
	const FSkidInterceptSimResult Main = FSkidInterceptSim::Run(Route, ESkidReferencePilot::MainChannel, SkidInterceptSimTestSupport::Step);
	TestTrue(TEXT("the main-channel pilot wins"), Main.bWon);

	// The brief: the main channel wins with less margin than the service lane. The service pilot is in range as the
	// straight opens, so its stop is set by the straight. The main pilot arrives after the straight opens, so it stops later.
	constexpr double MarginSeconds = 2.0;
	TestTrue(TEXT("the main channel stops more than the margin after the service lane"), Main.TerminalSeconds > Service.TerminalSeconds + MarginSeconds);
	AddInfo(FString::Printf(TEXT("service lane stops at %.3f s, main channel at %.3f s"), Service.TerminalSeconds, Main.TerminalSeconds));

	Route->RemoveFromRoot();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidInterceptSimBotchedLaneSlower, "SkidPatrol.Game.Intercept.BotchedLaneSlower", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidInterceptSimBotchedLaneSlower::RunTest(const FString& Parameters)
{
	USkidCourierRoute* Route = SkidInterceptSimTestSupport::MakeSyntheticRoute();

	const FSkidInterceptSimResult Clean = FSkidInterceptSim::Run(Route, ESkidReferencePilot::ServiceLaneClean, SkidInterceptSimTestSupport::Step);
	const FSkidInterceptSimResult Botched = FSkidInterceptSim::Run(Route, ESkidReferencePilot::ServiceLaneBotched, SkidInterceptSimTestSupport::Step);
	TestTrue(TEXT("a botched drift still wins, but later"), Botched.bWon);
	TestTrue(TEXT("the botched run clears more than a second after the clean run"), Botched.TerminalSeconds > Clean.TerminalSeconds + 1.0);

	const FSkidInterceptSimResult Main = FSkidInterceptSim::Run(Route, ESkidReferencePilot::MainChannel, SkidInterceptSimTestSupport::Step);
	TestTrue(TEXT("the botched run clears after the main channel, as the brief requires"), Botched.TerminalSeconds > Main.TerminalSeconds);
	AddInfo(FString::Printf(TEXT("clean %.3f s, main %.3f s, botched %.3f s"), Clean.TerminalSeconds, Main.TerminalSeconds, Botched.TerminalSeconds));

	Route->RemoveFromRoot();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidInterceptSimParMeasuredSynthetic, "SkidPatrol.Game.Intercept.ParMeasuredSynthetic", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidInterceptSimParMeasuredSynthetic::RunTest(const FString& Parameters)
{
	USkidCourierRoute* Route = SkidInterceptSimTestSupport::MakeSyntheticRoute();

	const float Par = FSkidInterceptSim::MeasurePar(Route);
	AddInfo(FString::Printf(TEXT("measured synthetic par: %.0f s"), Par));
	TestTrue(TEXT("par is in the 45 to 55 s band"), Par >= 45.f && Par <= 55.f);
	TestTrue(TEXT("par is within 2 s of the 50 s design value"), FMath::Abs(Par - 50.f) <= 2.f);

	Route->RemoveFromRoot();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidInterceptSimTwentyHitsStop, "SkidPatrol.Game.Intercept.TwentyHitsStop", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidInterceptSimTwentyHitsStop::RunTest(const FString& Parameters)
{
	FSkidPracticeDroneModel Courier;
	Courier.Init(FSkidInterceptSim::CourierDamageSpec());
	constexpr float ShotDamage = 8.f;

	for (int32 Hit = 1; Hit <= 19; ++Hit)
	{
		const TOptional<ESkidCombatFeedback> Feedback = Courier.ApplyHit(ShotDamage);
		TestFalse(FString::Printf(TEXT("hit %d does not stop the courier"), Hit), Courier.IsDestroyed());
		TestFalse(FString::Printf(TEXT("hit %d is not a kill"), Hit), Feedback.IsSet() && Feedback.GetValue() == ESkidCombatFeedback::Destroyed);
	}

	const TOptional<ESkidCombatFeedback> Killing = Courier.ApplyHit(ShotDamage);
	TestTrue(TEXT("the twentieth hit stops the courier"), Courier.IsDestroyed());
	TestTrue(TEXT("the twentieth hit reports Destroyed"), Killing.IsSet() && Killing.GetValue() == ESkidCombatFeedback::Destroyed);

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidInterceptSimFrameRateAgreement, "SkidPatrol.Game.Intercept.FrameRateAgreement", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidInterceptSimFrameRateAgreement::RunTest(const FString& Parameters)
{
	USkidCourierRoute* Route = SkidInterceptSimTestSupport::MakeSyntheticRoute();

	const int32 Rates[4] = {30, 60, 120, 144};
	double Reference = -1.0;
	for (int32 Rate : Rates)
	{
		const FSkidInterceptSimResult Result = FSkidInterceptSim::Run(Route, ESkidReferencePilot::ServiceLaneClean, 1.0 / Rate);
		TestTrue(FString::Printf(TEXT("the clean run wins at %d fps"), Rate), Result.bWon);
		if (Reference < 0.0)
		{
			Reference = Result.TerminalSeconds;
			continue;
		}
		TestTrue(FString::Printf(TEXT("the stop time at %d fps agrees within one fixed step"), Rate),
			FMath::Abs(Result.TerminalSeconds - Reference) <= SkidInterceptSimTestSupport::Step + 1e-9);
	}

	Route->RemoveFromRoot();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidInterceptSimInvalidRoute, "SkidPatrol.Game.Intercept.InvalidRouteDoesNotRun", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidInterceptSimInvalidRoute::RunTest(const FString& Parameters)
{
	const FSkidInterceptSimResult NullRoute = FSkidInterceptSim::Run(nullptr, ESkidReferencePilot::Idle, SkidInterceptSimTestSupport::Step);
	TestFalse(TEXT("a null route does not win"), NullRoute.bWon);
	TestFalse(TEXT("a null route does not cross the gate"), NullRoute.bGateCrossed);
	TestEqual(TEXT("a null route never ends"), NullRoute.TerminalSeconds, 0.0);

	USkidCourierRoute* Route = SkidInterceptSimTestSupport::MakeSyntheticRoute();
	const FSkidInterceptSimResult ZeroFrame = FSkidInterceptSim::Run(Route, ESkidReferencePilot::Idle, 0.0);
	TestEqual(TEXT("a zero frame time never ends"), ZeroFrame.TerminalSeconds, 0.0);

	// A straight longer than the path would start before the courier does, so the lane rule would mean nothing.
	Route->FinalStraightCm = Route->GetPathLengthCm() + 100.f;
	const FSkidInterceptSimResult LongStraight = FSkidInterceptSim::Run(Route, ESkidReferencePilot::Idle, SkidInterceptSimTestSupport::Step);
	TestEqual(TEXT("a final straight longer than the path never ends"), LongStraight.TerminalSeconds, 0.0);
	Route->FinalStraightCm = 35000.f;

	Route->ServiceLanePlayerPathCm.Reset();
	const FSkidInterceptSimResult NoPilotPath = FSkidInterceptSim::Run(Route, ESkidReferencePilot::ServiceLaneClean, SkidInterceptSimTestSupport::Step);
	TestFalse(TEXT("a pilot with no path does not win"), NoPilotPath.bWon);
	TestEqual(TEXT("MeasurePar is zero when the clean pilot cannot run"), FSkidInterceptSim::MeasurePar(Route), 0.f);

	Route->RemoveFromRoot();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidInterceptSimLaneGatedStops, "SkidPatrol.Game.Intercept.NoStopBeforeFinalStraight", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidInterceptSimLaneGatedStops::RunTest(const FString& Parameters)
{
	USkidCourierRoute* Route = SkidInterceptSimTestSupport::MakeSyntheticRoute();
	// Courier reaches the straight at (950 m) / 20 m/s. Twenty shots take at least 19 fire intervals more.
	const double StraightOpensSeconds = Route->GetFinalStraightStartCm() / Route->CruiseSpeedCmPerSec;
	TestTrue(TEXT("the synthetic straight opens at 47.5 s"), FMath::IsNearlyEqual(StraightOpensSeconds, 47.5, 0.01));

	const ESkidReferencePilot Pilots[3] = {ESkidReferencePilot::ServiceLaneClean, ESkidReferencePilot::MainChannel, ESkidReferencePilot::ServiceLaneBotched};
	for (ESkidReferencePilot Pilot : Pilots)
	{
		const FSkidInterceptSimResult Result = FSkidInterceptSim::Run(Route, Pilot, SkidInterceptSimTestSupport::Step);
		TestTrue(TEXT("the pilot wins"), Result.bWon);
		TestTrue(TEXT("no shot counts before the straight opens, so the stop is after it"), Result.TerminalSeconds > StraightOpensSeconds);
		AddInfo(FString::Printf(TEXT("pilot %d: %d shots, %d hits, stop %.3f s"), (int32)Pilot, Result.ShotsFired, Result.HitsLanded, Result.TerminalSeconds));
		TestEqual(TEXT("twenty hits stop the courier, no fewer"), Result.HitsLanded, 20);
	}

	Route->RemoveFromRoot();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidInterceptSimMeasuredParGrades, "SkidPatrol.Game.Intercept.MeasuredParGrades", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidInterceptSimMeasuredParGrades::RunTest(const FString& Parameters)
{
	USkidCourierRoute* Route = SkidInterceptSimTestSupport::MakeSyntheticRoute();
	Route->ParSeconds = FSkidInterceptSim::MeasurePar(Route);
	TestTrue(TEXT("measured par is under 54 s, so a 90 s clear can miss S"), Route->ParSeconds > 0.f && Route->ParSeconds < 54.f);

	const FSkidInterceptSimResult Clean = FSkidInterceptSim::Run(Route, ESkidReferencePilot::ServiceLaneClean, SkidInterceptSimTestSupport::Step);
	const FSkidInterceptRunStats Stats = FSkidInterceptRunStats::FromRoute(Route, 0.f);

	FSkidInterceptObjective Reference;
	Reference.Raise(ESkidInterceptEvent::CourierStopped, Clean.TerminalSeconds);
	Reference.SettleStep(1);
	TestEqual(TEXT("the reference clear at full hull grades S against its own par"), FSkidMissionScore::Grade(Reference.GetResult(Stats)), ESkidMissionGrade::S);

	FSkidInterceptObjective Slow;
	Slow.Raise(ESkidInterceptEvent::CourierStopped, 90.0);
	Slow.SettleStep(1);
	TestTrue(TEXT("a 90 s clear at full hull misses S against the measured par"), FSkidMissionScore::Grade(Slow.GetResult(Stats)) != ESkidMissionGrade::S);

	Route->RemoveFromRoot();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidInterceptSimParMeasuredE1M01, "SkidPatrol.Game.Intercept.ParMeasuredE1M01", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidInterceptSimParMeasuredE1M01::RunTest(const FString& Parameters)
{
	if (!FPackageName::DoesPackageExist(SkidInterceptSimTestSupport::E1M01RoutePackagePath))
	{
		AddWarning(TEXT("DA_E1M01_CourierRoute is not authored yet; skipping the E1M01 par check"));
		return true;
	}

	USkidCourierRoute* Route = LoadObject<USkidCourierRoute>(nullptr, SkidInterceptSimTestSupport::E1M01RouteObjectPath);
	if (!Route)
	{
		AddWarning(TEXT("DA_E1M01_CourierRoute exists but did not load; skipping the E1M01 par check"));
		return true;
	}

	const float Measured = FSkidInterceptSim::MeasurePar(Route);
	TestTrue(TEXT("the E1M01 clean pilot stops the courier"), Measured > 0.f);
	TestTrue(TEXT("the authored par is within 2 s of the measured par"), FMath::Abs(Route->ParSeconds - Measured) <= 2.f);
	return true;
}

#endif
