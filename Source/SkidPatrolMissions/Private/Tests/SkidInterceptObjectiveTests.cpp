// Skid Patrol 2219

#include "Misc/AutomationTest.h"
#include "SkidInterceptObjective.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace SkidInterceptTestSupport
{
	/** Sim steps per second used by the frame-rate test: 120 fixed steps, times 144 so every common frame rate divides cleanly. */
	constexpr int64 UnitsPerSecond = 120 * 144;
	constexpr int64 UnitsPerStep = 144;

	/** The expected terminal state for an event mask, written out independently of Resolve. */
	ESkidInterceptState ExpectedForMask(uint8 Mask)
	{
		if (Mask & 1)
		{
			return ESkidInterceptState::FailedDestroyed;
		}
		if (Mask & 2)
		{
			return ESkidInterceptState::FailedEscaped;
		}
		if (Mask & 4)
		{
			return ESkidInterceptState::Won;
		}
		return ESkidInterceptState::Running;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidInterceptTieTable, "SkidPatrol.Missions.Intercept.TieTable", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidInterceptTieTable::RunTest(const FString& Parameters)
{
	const ESkidInterceptEvent Events[3] = {ESkidInterceptEvent::PlayerDestroyed, ESkidInterceptEvent::GateCrossed, ESkidInterceptEvent::CourierStopped};

	// All seven non-empty subsets of the three events, raised in one step.
	for (uint8 Mask = 1; Mask <= 7; ++Mask)
	{
		FSkidInterceptObjective Obj;
		int32 Fired = 0;
		Obj.OnCompleted().AddLambda([&Fired]()
			{ ++Fired; });

		for (int32 i = 0; i < 3; ++i)
		{
			if (Mask & (1 << i))
			{
				Obj.Raise(Events[i], 10.0);
			}
		}
		const bool bSettled = Obj.SettleStep(1200);
		const ESkidInterceptState Expected = SkidInterceptTestSupport::ExpectedForMask(Mask);

		TestTrue(FString::Printf(TEXT("mask %d: the step makes one terminal transition"), Mask), bSettled);
		TestEqual(FString::Printf(TEXT("mask %d: terminal state follows the fixed order"), Mask), static_cast<uint8>(Obj.GetState()), static_cast<uint8>(Expected));
		TestEqual(FString::Printf(TEXT("mask %d: one completion broadcast"), Mask), Obj.GetCompletionBroadcastCount(), 1);
		TestEqual(FString::Printf(TEXT("mask %d: the delegate fired once"), Mask), Fired, 1);

		const FSkidInterceptRunStats Stats{0.f, 50.f};
		Obj.GetResult(Stats);
		Obj.GetResult(Stats);
		TestEqual(FString::Printf(TEXT("mask %d: one result computed after two reads"), Mask), Obj.GetResultComputeCount(), 1);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidInterceptEmptyStep, "SkidPatrol.Missions.Intercept.EmptyStepStaysRunning", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidInterceptEmptyStep::RunTest(const FString& Parameters)
{
	FSkidInterceptObjective Obj;
	int32 Fired = 0;
	Obj.OnCompleted().AddLambda([&Fired]()
		{ ++Fired; });

	for (int64 Step = 0; Step < 50; ++Step)
	{
		TestFalse(TEXT("an empty step does not settle"), Obj.SettleStep(Step));
	}
	TestEqual(TEXT("still running"), static_cast<uint8>(Obj.GetState()), static_cast<uint8>(ESkidInterceptState::Running));
	TestFalse(TEXT("not terminal"), Obj.IsTerminal());
	TestEqual(TEXT("no broadcast"), Fired, 0);
	TestEqual(TEXT("no broadcast count"), Obj.GetCompletionBroadcastCount(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidInterceptLateEvent, "SkidPatrol.Missions.Intercept.LateEventIgnored", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidInterceptLateEvent::RunTest(const FString& Parameters)
{
	FSkidInterceptObjective Obj;
	int32 Fired = 0;
	Obj.OnCompleted().AddLambda([&Fired]()
		{ ++Fired; });

	Obj.Raise(ESkidInterceptEvent::GateCrossed, 5.0);
	TestTrue(TEXT("gate crossed settles"), Obj.SettleStep(600));
	TestEqual(TEXT("escaped"), static_cast<uint8>(Obj.GetState()), static_cast<uint8>(ESkidInterceptState::FailedEscaped));

	// Same step as the transition, after it: dropped.
	Obj.Raise(ESkidInterceptEvent::CourierStopped, 5.0);
	Obj.Raise(ESkidInterceptEvent::PlayerDestroyed, 5.0);
	TestFalse(TEXT("a second settle of the same step does nothing"), Obj.SettleStep(600));

	// Later steps: dropped.
	Obj.Raise(ESkidInterceptEvent::CourierStopped, 6.0);
	TestFalse(TEXT("a later step does nothing"), Obj.SettleStep(720));

	TestEqual(TEXT("still escaped"), static_cast<uint8>(Obj.GetState()), static_cast<uint8>(ESkidInterceptState::FailedEscaped));
	TestEqual(TEXT("one broadcast"), Obj.GetCompletionBroadcastCount(), 1);
	TestEqual(TEXT("one delegate fire"), Fired, 1);
	TestEqual(TEXT("terminal step kept"), Obj.GetTerminalStep(), static_cast<int64>(600));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidInterceptFrameRateAgreement, "SkidPatrol.Missions.Intercept.FrameRateAgreement", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidInterceptFrameRateAgreement::RunTest(const FString& Parameters)
{
	using namespace SkidInterceptTestSupport;

	// Runs the same scheduled events through frames at one frame rate. Sim time advances in whole fixed steps only.
	struct FOutcome
	{
		ESkidInterceptState State;
		int64 Step;
		double Seconds;
		int32 Broadcasts;
	};

	auto RunAt = [](int32 Fps, double WonAt, double GateAndStopAt, double DestroyedAt) -> FOutcome
	{
		FSkidInterceptObjective Obj;
		const int64 FrameUnits = UnitsPerSecond / Fps;
		int64 Accumulator = 0;
		int64 Step = 0;
		bool bWonRaised = false;
		bool bGateRaised = false;
		bool bDestroyedRaised = false;

		for (int32 Frame = 0; Frame < 30 * Fps && !Obj.IsTerminal(); ++Frame)
		{
			Accumulator += FrameUnits;
			while (Accumulator >= UnitsPerStep)
			{
				Accumulator -= UnitsPerStep;
				++Step;
				const double Now = static_cast<double>(Step) / 120.0;
				if (!bWonRaised && Now >= WonAt)
				{
					bWonRaised = true;
					Obj.Raise(ESkidInterceptEvent::CourierStopped, Now);
				}
				if (!bGateRaised && Now >= GateAndStopAt)
				{
					bGateRaised = true;
					Obj.Raise(ESkidInterceptEvent::GateCrossed, Now);
					Obj.Raise(ESkidInterceptEvent::CourierStopped, Now);
				}
				if (!bDestroyedRaised && Now >= DestroyedAt)
				{
					bDestroyedRaised = true;
					Obj.Raise(ESkidInterceptEvent::PlayerDestroyed, Now);
				}
				Obj.SettleStep(Step);
			}
		}
		return {Obj.GetState(), Obj.GetTerminalStep(), Obj.GetTerminalSeconds(), Obj.GetCompletionBroadcastCount()};
	};

	// Scenario A: a clean courier stop at 12.345 s, with a destruction after it. Expect Won at the same step everywhere.
	// Scenario B: gate and stop in the same step at 5.0 s, with destruction later. Expect FailedEscaped at 5.0 s.
	const int32 Rates[4] = {30, 60, 120, 144};
	const FOutcome Reference[2] = {RunAt(30, 12.345, 1000.0, 20.0), RunAt(30, 1000.0, 5.0, 20.0)};

	TestEqual(TEXT("scenario A wins"), static_cast<uint8>(Reference[0].State), static_cast<uint8>(ESkidInterceptState::Won));
	TestEqual(TEXT("scenario B escapes"), static_cast<uint8>(Reference[1].State), static_cast<uint8>(ESkidInterceptState::FailedEscaped));

	for (int32 Rate : Rates)
	{
		const FOutcome A = RunAt(Rate, 12.345, 1000.0, 20.0);
		const FOutcome B = RunAt(Rate, 1000.0, 5.0, 20.0);
		TestEqual(FString::Printf(TEXT("%d FPS: A state"), Rate), static_cast<uint8>(A.State), static_cast<uint8>(Reference[0].State));
		TestEqual(FString::Printf(TEXT("%d FPS: A terminal step"), Rate), A.Step, Reference[0].Step);
		TestEqual(FString::Printf(TEXT("%d FPS: A seconds"), Rate), A.Seconds, Reference[0].Seconds);
		TestEqual(FString::Printf(TEXT("%d FPS: A one broadcast"), Rate), A.Broadcasts, 1);
		TestEqual(FString::Printf(TEXT("%d FPS: B state"), Rate), static_cast<uint8>(B.State), static_cast<uint8>(Reference[1].State));
		TestEqual(FString::Printf(TEXT("%d FPS: B terminal step"), Rate), B.Step, Reference[1].Step);
		TestEqual(FString::Printf(TEXT("%d FPS: B seconds"), Rate), B.Seconds, Reference[1].Seconds);
		TestEqual(FString::Printf(TEXT("%d FPS: B one broadcast"), Rate), B.Broadcasts, 1);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidInterceptResultFeed, "SkidPatrol.Missions.Intercept.ResultFeed", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidInterceptResultFeed::RunTest(const FString& Parameters)
{
	{
		FSkidInterceptObjective Won;
		Won.Raise(ESkidInterceptEvent::CourierStopped, 90.0);
		Won.SettleStep(10800);
		const FSkidInterceptRunStats Stats{0.4f, 50.f};
		const FSkidMissionResult& R = Won.GetResult(Stats);
		TestEqual(TEXT("hull lost is armour lost"), R.HullLost, 0.4f);
		TestEqual(TEXT("objectives complete"), R.ObjectivesComplete, 1);
		TestEqual(TEXT("objectives total"), R.ObjectivesTotal, 1);
		TestTrue(TEXT("primary complete on a win"), R.bPrimaryComplete);
		TestEqual(TEXT("seconds are the simulated terminal time"), R.Seconds, 90.f);
		TestEqual(TEXT("no civilians lost"), R.CiviliansLost, 0);
		TestEqual(TEXT("par comes from the stats"), R.ParSeconds, 50.f);
	}
	{
		FSkidInterceptObjective Failed;
		Failed.Raise(ESkidInterceptEvent::GateCrossed, 65.0);
		Failed.SettleStep(7800);
		const FSkidInterceptRunStats Stats{1.f, 50.f};
		const FSkidMissionResult& R = Failed.GetResult(Stats);
		TestEqual(TEXT("a failed run completes 0 of 1"), R.ObjectivesComplete, 0);
		TestFalse(TEXT("primary not complete"), R.bPrimaryComplete);
		TestEqual(TEXT("a failed run grades Failed"), FSkidMissionScore::Grade(R), ESkidMissionGrade::Failed);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidInterceptParNeverDefault, "SkidPatrol.Missions.Intercept.ParNeverDefault", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidInterceptParNeverDefault::RunTest(const FString& Parameters)
{
	{
		FSkidInterceptObjective Obj;
		Obj.Raise(ESkidInterceptEvent::CourierStopped, 47.0);
		Obj.SettleStep(5640);
		const FSkidInterceptRunStats Stats{0.f, 47.f};
		TestEqual(TEXT("valid par is used as given"), Obj.GetResult(Stats).ParSeconds, 47.f);
	}
	{
		FSkidInterceptObjective Obj;
		Obj.Raise(ESkidInterceptEvent::CourierStopped, 47.0);
		Obj.SettleStep(5640);
		const FSkidInterceptRunStats Stats{0.f, 0.f};
		const FSkidMissionResult& R = Obj.GetResult(Stats);
		TestTrue(TEXT("par never falls back to 300"), R.ParSeconds != 300.f);
		TestEqual(TEXT("missing par gives zero"), R.ParSeconds, 0.f);
		TestFalse(TEXT("missing par takes the failed path"), R.bPrimaryComplete);
		TestTrue(TEXT("missing par does not grade S"), FSkidMissionScore::Grade(R) != ESkidMissionGrade::S);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidInterceptGradeAgainstPar, "SkidPatrol.Missions.Intercept.GradeAgainstPar", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidInterceptGradeAgainstPar::RunTest(const FString& Parameters)
{
	const FSkidInterceptRunStats Stats{0.f, 50.f};

	FSkidInterceptObjective Slow;
	Slow.Raise(ESkidInterceptEvent::CourierStopped, 90.0);
	Slow.SettleStep(10800);
	TestTrue(TEXT("a 90 s clear at full hull is not S"), FSkidMissionScore::Grade(Slow.GetResult(Stats)) != ESkidMissionGrade::S);

	FSkidInterceptObjective Par;
	Par.Raise(ESkidInterceptEvent::CourierStopped, 50.0);
	Par.SettleStep(6000);
	TestEqual(TEXT("a par-time clear at full hull is S"), FSkidMissionScore::Grade(Par.GetResult(Stats)), ESkidMissionGrade::S);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidInterceptParFromRoute, "SkidPatrol.Missions.Intercept.ParFromRoute", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidInterceptParFromRoute::RunTest(const FString& Parameters)
{
	USkidCourierRoute* Route = NewObject<USkidCourierRoute>(GetTransientPackage());
	Route->AddToRoot();
	Route->ParSeconds = 50.f;

	const FSkidInterceptRunStats Stats = FSkidInterceptRunStats::FromRoute(Route, 0.25f);
	TestEqual(TEXT("par is read from the route"), Stats.ParSeconds, 50.f);
	TestEqual(TEXT("armour lost passes through"), Stats.ArmourLostFraction, 0.25f);

	const FSkidInterceptRunStats NoRoute = FSkidInterceptRunStats::FromRoute(nullptr, 0.f);
	TestEqual(TEXT("a null route gives zero par"), NoRoute.ParSeconds, 0.f);

	FSkidInterceptObjective Obj;
	Obj.Raise(ESkidInterceptEvent::CourierStopped, 47.0);
	Obj.SettleStep(5640);
	TestFalse(TEXT("a null route takes the failed path"), Obj.GetResult(NoRoute).bPrimaryComplete);

	Route->RemoveFromRoot();
	return true;
}

#endif
