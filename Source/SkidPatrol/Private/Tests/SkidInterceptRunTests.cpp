// Skid Patrol 2219

#include "Misc/AutomationTest.h"
#include "InputCoreTypes.h"
#include "SkidCombatComponent.h"
#include "SkidCourier.h"
#include "SkidCourierRoute.h"
#include "SkidFixedStepClock.h"
#include "SkidGameTestWorld.h"
#include "SkidHoverMovementComponent.h"
#include "SkidHullComponent.h"
#include "SkidInterceptObjective.h"
#include "SkidInterceptRun.h"
#include "SkidInterceptTestSupport.h"
#include "SkidMissionScore.h"
#include "SkidPatrolGameMode.h"
#include "SkidPatrolPlayerController.h"
#include "SkidPawn.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace SkidInterceptRunTestSupport
{
	/** Keeps a test route alive for one test: the route roots itself, and this drops the root on exit. */
	struct FRouteHandle
	{
		explicit FRouteHandle(USkidCourierRoute* InRoute) : Route(InRoute) {}
		~FRouteHandle()
		{
			if (Route)
			{
				Route->RemoveFromRoot();
			}
		}
		USkidCourierRoute* Route = nullptr;
	};

	/** A floor, a PlayerStart 80 m behind the course start, and the game mode with no route set: a practice course. */
	ASkidPatrolGameMode* StartPracticeCourse(FSkidGameWorld& W)
	{
		W.SpawnFloor();
		W.SpawnPlayerStart(FVector(-8000.f, 0.f, 0.f));
		if (!W.Start())
		{
			return nullptr;
		}
		return W.World->GetAuthGameMode<ASkidPatrolGameMode>();
	}

	USkidInterceptRun* StartRun(ASkidPatrolGameMode* Mode, USkidCourierRoute* Route)
	{
		if (!Mode || !Mode->StartIntercept(Route))
		{
			return nullptr;
		}
		return Mode->GetInterceptRun();
	}

	ASkidPawn* PossessedSkid(const FSkidGameWorld& W)
	{
		return W.Controller ? Cast<ASkidPawn>(W.Controller->GetPawn()) : nullptr;
	}

	/** Wrecks the skid outright. The hull's own event raises into the run on the next step. */
	void DestroySkid(const FSkidGameWorld& W)
	{
		if (ASkidPawn* Skid = PossessedSkid(W))
		{
			Skid->GetHull()->ApplyDamage(1000.f);
		}
	}

	/** Twenty 8-point hits, the courier's own shot path. Its stop is raised at once and settles on the next step. */
	void StopCourier(USkidInterceptRun* Run)
	{
		ASkidCourier* Courier = Run->GetCourier();
		for (int32 Index = 0; Index < 20 && Courier; ++Index)
		{
			Courier->ReceiveShot(8.f, FVector2D(1.f, 0.f));
		}
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidInterceptRunIdleLoses, "SkidPatrol.Game.InterceptRun.IdleLoses", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidInterceptRunIdleLoses::RunTest(const FString& Parameters)
{
	using namespace SkidInterceptRunTestSupport;
	FSkidGameWorld W;
	ASkidPatrolGameMode* Mode = StartPracticeCourse(W);
	if (!TestNotNull(TEXT("practice course started"), Mode))
	{
		return false;
	}
	FRouteHandle Handle(SkidInterceptSimTestSupport::MakeSyntheticRoute());
	USkidInterceptRun* Run = StartRun(Mode, Handle.Route);
	if (!TestNotNull(TEXT("run starts on the synthetic route"), Run))
	{
		return false;
	}

	// Idle for 66 s of sim time. The courier covers 1,300 m at 2,000 cm/s, so it reaches the gate at about 65 s.
	W.Tick(66 * 60 + 60);

	TestTrue(TEXT("an idle skid lets the courier escape"), Run->GetState() == ESkidInterceptState::FailedEscaped);
	const FSkidInterceptObjective* Objective = Run->GetObjective();
	TestTrue(TEXT("the escape lands between 60 and 70 s"), Objective && Objective->GetTerminalSeconds() >= 60.0 && Objective->GetTerminalSeconds() <= 70.0);
	TestFalse(TEXT("a loss is not a primary completion"), Run->GetResult().bPrimaryComplete);
	TestTrue(TEXT("results show after the delay"), Run->IsResultsVisible());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidInterceptRunCourierStopWins, "SkidPatrol.Game.InterceptRun.CourierStopWins", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidInterceptRunCourierStopWins::RunTest(const FString& Parameters)
{
	using namespace SkidInterceptRunTestSupport;
	FSkidGameWorld W;
	ASkidPatrolGameMode* Mode = StartPracticeCourse(W);
	FRouteHandle Handle(SkidInterceptSimTestSupport::MakeSyntheticRoute());
	USkidInterceptRun* Run = StartRun(Mode, Handle.Route);
	if (!TestNotNull(TEXT("run starts"), Run))
	{
		return false;
	}
	ASkidPawn* Skid = PossessedSkid(W);
	if (!TestNotNull(TEXT("skid possessed"), Skid))
	{
		return false;
	}

	StopCourier(Run);
	W.Tick(2);

	TestTrue(TEXT("a stopped courier wins"), Run->GetState() == ESkidInterceptState::Won);
	TestTrue(TEXT("the win is a primary completion"), Run->GetResult().bPrimaryComplete);
	TestEqual(TEXT("one objective complete"), Run->GetResult().ObjectivesComplete, 1);
	TestTrue(TEXT("the courier is halted"), Run->GetCourier() && Run->GetCourier()->IsHalted());
	TestTrue(TEXT("the skid is invulnerable after the end"), Skid->GetHull()->bInvulnerable);
	TestTrue(TEXT("gameplay input is locked after the end"), W.Controller->IsGameplayInputLocked());
	TestEqual(TEXT("one completion broadcast"), Run->GetObjective()->GetCompletionBroadcastCount(), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidInterceptRunDestroyedEndsRun, "SkidPatrol.Game.InterceptRun.DestroyedEndsRun", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidInterceptRunDestroyedEndsRun::RunTest(const FString& Parameters)
{
	using namespace SkidInterceptRunTestSupport;
	FSkidGameWorld W;
	ASkidPatrolGameMode* Mode = StartPracticeCourse(W);
	FRouteHandle Handle(SkidInterceptSimTestSupport::MakeSyntheticRoute());
	USkidInterceptRun* Run = StartRun(Mode, Handle.Route);
	if (!TestNotNull(TEXT("run starts"), Run))
	{
		return false;
	}

	DestroySkid(W);
	W.Tick(2);
	TestTrue(TEXT("a wreck ends the run as destroyed"), Run->GetState() == ESkidInterceptState::FailedDestroyed);
	TestTrue(TEXT("gameplay input is locked after the wreck"), W.Controller->IsGameplayInputLocked());

	// Later hits and a later wreck change nothing: one transition, one result.
	StopCourier(Run);
	DestroySkid(W);
	W.Tick(10);
	TestTrue(TEXT("the state stays destroyed"), Run->GetState() == ESkidInterceptState::FailedDestroyed);
	TestEqual(TEXT("one completion broadcast"), Run->GetObjective()->GetCompletionBroadcastCount(), 1);
	TestEqual(TEXT("one result computed"), Run->GetObjective()->GetResultComputeCount(), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidInterceptRunResultIsReal, "SkidPatrol.Game.InterceptRun.ResultIsReal", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidInterceptRunResultIsReal::RunTest(const FString& Parameters)
{
	using namespace SkidInterceptRunTestSupport;
	FSkidGameWorld W;
	ASkidPatrolGameMode* Mode = StartPracticeCourse(W);
	FRouteHandle Handle(SkidInterceptSimTestSupport::MakeSyntheticRoute());
	USkidInterceptRun* Run = StartRun(Mode, Handle.Route);
	ASkidPawn* Skid = PossessedSkid(W);
	if (!TestNotNull(TEXT("run starts"), Run) || !TestNotNull(TEXT("skid possessed"), Skid))
	{
		return false;
	}

	// 130 points on the default spec: 100 shield, then 30 armour.
	Skid->GetHull()->ApplyDamage(130.f);
	StopCourier(Run);
	W.Tick(2);

	const FSkidMissionResult& Result = Run->GetResult();
	const float ArmourLost = Skid->GetHull()->GetArmourLostFraction();
	TestTrue(TEXT("hull lost matches the hull's own armour fraction"), FMath::IsNearlyEqual(Result.HullLost, ArmourLost, 0.001f));
	TestTrue(TEXT("hull lost is about 30 percent"), Result.HullLost > 0.25f && Result.HullLost < 0.35f);
	TestTrue(TEXT("par comes from the route, not the 300 s default"), FMath::IsNearlyEqual(Result.ParSeconds, Handle.Route->ParSeconds));
	TestTrue(TEXT("seconds come from the terminal step"), FMath::IsNearlyEqual(Result.Seconds, static_cast<float>(Run->GetObjective()->GetTerminalSeconds()), 0.001f));
	TestEqual(TEXT("one objective of one"), Result.ObjectivesComplete, Result.ObjectivesTotal);
	TestTrue(TEXT("a stopped courier is a primary completion"), Result.bPrimaryComplete);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidInterceptRunGradeVsPar, "SkidPatrol.Game.InterceptRun.GradeVsPar", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidInterceptRunGradeVsPar::RunTest(const FString& Parameters)
{
	// A clear at par with a full hull is the top score. A slower clear at the same hull drops to an A: 889 points.
	FSkidMissionResult AtPar;
	AtPar.ObjectivesTotal = 1;
	AtPar.ObjectivesComplete = 1;
	AtPar.bPrimaryComplete = true;
	AtPar.Seconds = 50.f;
	AtPar.ParSeconds = 50.f;
	TestEqual(TEXT("a clear at par scores 1000"), FSkidMissionScore::Points(AtPar), 1000);
	TestTrue(TEXT("a clear at par is an S"), FSkidMissionScore::Grade(AtPar) == ESkidMissionGrade::S);

	FSkidMissionResult Slow = AtPar;
	Slow.Seconds = 90.f;
	TestEqual(TEXT("a 90 s clear at full hull scores 889"), FSkidMissionScore::Points(Slow), 889);
	TestTrue(TEXT("a 90 s clear is an A, not an S"), FSkidMissionScore::Grade(Slow) == ESkidMissionGrade::A);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidInterceptRunResultsTiming, "SkidPatrol.Game.InterceptRun.ResultsTiming", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidInterceptRunResultsTiming::RunTest(const FString& Parameters)
{
	using namespace SkidInterceptRunTestSupport;
	FSkidGameWorld W;
	ASkidPatrolGameMode* Mode = StartPracticeCourse(W);
	FRouteHandle Handle(SkidInterceptSimTestSupport::MakeSyntheticRoute());
	USkidInterceptRun* Run = StartRun(Mode, Handle.Route);
	if (!TestNotNull(TEXT("run starts"), Run))
	{
		return false;
	}

	DestroySkid(W);
	W.Tick(2);
	TestFalse(TEXT("no results on the terminal frame"), Run->IsResultsVisible());

	// Move the real clock to just short of the delay, then just past it.
	const float Shy = Run->ResultsDelaySeconds - static_cast<float>(Run->GetSecondsSinceTerminal()) - 0.01f;
	Run->AdvanceRealSeconds(Shy);
	TestFalse(TEXT("results stay hidden before the delay"), Run->IsResultsVisible());
	Run->AdvanceRealSeconds(0.02f);
	TestTrue(TEXT("results show once the delay has passed"), Run->IsResultsVisible());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidInterceptRunRetryLockout, "SkidPatrol.Game.InterceptRun.RetryLockout", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidInterceptRunRetryLockout::RunTest(const FString& Parameters)
{
	using namespace SkidInterceptRunTestSupport;
	FSkidGameWorld W;
	ASkidPatrolGameMode* Mode = StartPracticeCourse(W);
	FRouteHandle Handle(SkidInterceptSimTestSupport::MakeSyntheticRoute());
	USkidInterceptRun* Run = StartRun(Mode, Handle.Route);
	if (!TestNotNull(TEXT("run starts"), Run))
	{
		return false;
	}

	DestroySkid(W);
	W.Tick(2);

	// Inside the lockout (delay plus 0.3 s) a retry is refused, and nothing restarts.
	Run->AdvanceRealSeconds(0.1f - static_cast<float>(Run->GetSecondsSinceTerminal()));
	TestFalse(TEXT("retry refused inside the lockout"), Run->CanRetryNow());
	Run->RequestRestart();
	Run->AdvanceRealSeconds(0.f);
	TestEqual(TEXT("no restart inside the lockout"), Run->GetRestartCount(), 0);
	TestTrue(TEXT("still the lost run"), Run->GetState() == ESkidInterceptState::FailedDestroyed);

	// Past the lockout, the same request restarts the run.
	Run->AdvanceRealSeconds(0.46f);
	TestTrue(TEXT("retry allowed after the lockout"), Run->CanRetryNow());
	Run->RequestRestart();
	Run->AdvanceRealSeconds(0.f);
	TestEqual(TEXT("one restart after the lockout"), Run->GetRestartCount(), 1);
	TestTrue(TEXT("the restarted run is running"), Run->GetState() == ESkidInterceptState::Running);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidInterceptRunTwentyRestarts, "SkidPatrol.Game.InterceptRun.TwentyRestarts", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidInterceptRunTwentyRestarts::RunTest(const FString& Parameters)
{
	using namespace SkidInterceptRunTestSupport;
	FSkidGameWorld W;
	ASkidPatrolGameMode* Mode = StartPracticeCourse(W);
	FRouteHandle Handle(SkidInterceptSimTestSupport::MakeSyntheticRoute());
	USkidInterceptRun* Run = StartRun(Mode, Handle.Route);
	if (!TestNotNull(TEXT("run starts"), Run))
	{
		return false;
	}

	// Each cycle wrecks the skid, steps once, waits out the lockout and retries. Every restart must come back clean.
	const float StepSeconds = static_cast<float>(FSkidFixedStepClock::StepSeconds);
	for (int32 Cycle = 0; Cycle < 20; ++Cycle)
	{
		DestroySkid(W);
		Run->StepForTest(StepSeconds);
		if (!TestTrue(TEXT("the wreck ends the run"), Run->GetState() == ESkidInterceptState::FailedDestroyed))
		{
			return false;
		}
		Run->AdvanceRealSeconds(1.f);
		Run->RequestRestart(true);
		if (!TestEqual(TEXT("restart count follows the cycle"), Run->GetRestartCount(), Cycle + 1))
		{
			return false;
		}
		TestTrue(TEXT("fresh state after a restart"), Run->GetState() == ESkidInterceptState::Running);
		TestEqual(TEXT("fresh sim clock after a restart"), Run->GetSimSeconds(), 0.0);
		TestEqual(TEXT("fresh step count after a restart"), Run->GetLocalStep(), static_cast<int64>(0));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidInterceptRunPracticeUnchanged, "SkidPatrol.Game.InterceptRun.PracticeUnchanged", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidInterceptRunPracticeUnchanged::RunTest(const FString& Parameters)
{
	using namespace SkidInterceptRunTestSupport;
	FSkidGameWorld W;
	ASkidPatrolGameMode* Mode = StartPracticeCourse(W);
	if (!TestNotNull(TEXT("practice course started"), Mode))
	{
		return false;
	}
	TestNull(TEXT("no run without a route"), Mode->GetInterceptRun());
	TestNotNull(TEXT("the practice drone still spawns"), Mode->GetPracticeDrone());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidInterceptRunInvalidRouteNoRun, "SkidPatrol.Game.InterceptRun.InvalidRouteDoesNotStart", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidInterceptRunInvalidRouteNoRun::RunTest(const FString& Parameters)
{
	using namespace SkidInterceptRunTestSupport;
	FSkidGameWorld W;
	ASkidPatrolGameMode* Mode = StartPracticeCourse(W);
	if (!TestNotNull(TEXT("practice course started"), Mode))
	{
		return false;
	}

	// An empty route has no path, so it is invalid. Nothing starts, and the course stays on the practice drone.
	// The invalid route logs one error by design; declare it so the test does not fail on it.
	// A null route is rejected silently by the game mode before any log.
	AddExpectedError(TEXT("Intercept route is invalid"), EAutomationExpectedErrorFlags::Contains, 1);
	FRouteHandle Handle(NewObject<USkidCourierRoute>(GetTransientPackage()));
	Handle.Route->AddToRoot();
	TestFalse(TEXT("an invalid route does not start"), Mode->StartIntercept(Handle.Route));
	TestFalse(TEXT("a null route does not start"), Mode->StartIntercept(nullptr));
	TestNull(TEXT("no run after a failed start"), Mode->GetInterceptRun());
	TestNotNull(TEXT("the practice drone is kept"), Mode->GetPracticeDrone());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidInterceptRunResetKeyRestarts, "SkidPatrol.Game.Controls.ResetRoutesToRestart", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidInterceptRunResetKeyRestarts::RunTest(const FString& Parameters)
{
	using namespace SkidInterceptRunTestSupport;
	FSkidGameWorld W;
	ASkidPatrolGameMode* Mode = StartPracticeCourse(W);
	FRouteHandle Handle(SkidInterceptSimTestSupport::MakeSyntheticRoute());
	USkidInterceptRun* Run = StartRun(Mode, Handle.Route);
	if (!TestNotNull(TEXT("run starts"), Run))
	{
		return false;
	}

	DestroySkid(W);
	W.Tick(2);
	// Wait out the delay and the lockout, then press R once.
	W.Tick(40);
	TestEqual(TEXT("no restart before the key"), Run->GetRestartCount(), 0);
	W.SetKey(EKeys::R, true);
	W.Tick(2);
	W.SetKey(EKeys::R, false);
	W.Tick(2);

	TestEqual(TEXT("R restarts the run once"), Run->GetRestartCount(), 1);
	TestTrue(TEXT("the restarted run is running"), Run->GetState() == ESkidInterceptState::Running);
	TestFalse(TEXT("input is back after the restart"), W.Controller->IsGameplayInputLocked());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidInterceptRunInputLockHoldsSkid, "SkidPatrol.Game.Controls.InputLockZeroesHeldInput", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidInterceptRunInputLockHoldsSkid::RunTest(const FString& Parameters)
{
	using namespace SkidInterceptRunTestSupport;
	FSkidGameWorld W;
	ASkidPatrolGameMode* Mode = StartPracticeCourse(W);
	FRouteHandle Handle(SkidInterceptSimTestSupport::MakeSyntheticRoute());
	USkidInterceptRun* Run = StartRun(Mode, Handle.Route);
	ASkidPawn* Skid = PossessedSkid(W);
	if (!TestNotNull(TEXT("run starts"), Run) || !TestNotNull(TEXT("skid possessed"), Skid))
	{
		return false;
	}

	// Control: held forward input reaches the movement component before the lock.
	W.Controller->SetControlScheme(ESkidControlScheme::Modern);
	W.SetKey(EKeys::W, true);
	W.Tick(2);
	TestTrue(TEXT("held W reaches the movement intent before the lock"), Skid->GetSkidMovement()->GetHeldMoveIntent().Size() > 0.5f);

	// After the run ends, the same held key does nothing.
	DestroySkid(W);
	W.Tick(2);
	TestTrue(TEXT("the lock is on"), W.Controller->IsGameplayInputLocked());
	TestTrue(TEXT("the held intent is cleared by the lock"), Skid->GetSkidMovement()->GetHeldMoveIntent().IsNearlyZero());
	W.Tick(10);
	TestTrue(TEXT("held W stays ignored while locked"), Skid->GetSkidMovement()->GetHeldMoveIntent().IsNearlyZero());
	W.SetKey(EKeys::W, false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidInterceptRunResetClearsLatch, "SkidPatrol.Game.Fire.ResetClearsLatchedTrigger", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidInterceptRunResetClearsLatch::RunTest(const FString& Parameters)
{
	using namespace SkidInterceptRunTestSupport;
	FSkidGameWorld W;
	ASkidPatrolGameMode* Mode = StartPracticeCourse(W);
	FRouteHandle Handle(SkidInterceptSimTestSupport::MakeSyntheticRoute());
	USkidInterceptRun* Run = StartRun(Mode, Handle.Route);
	ASkidPawn* Skid = PossessedSkid(W);
	if (!TestNotNull(TEXT("run starts"), Run) || !TestNotNull(TEXT("skid possessed"), Skid))
	{
		return false;
	}
	USkidCombatComponent* Combat = Skid->FindComponentByClass<USkidCombatComponent>();
	if (!TestNotNull(TEXT("combat rig present"), Combat))
	{
		return false;
	}

	// A tap latched just before a retry must not fire after it: the pawn's reset clears the latch.
	const int32 ShotsBefore = Combat->GetShotCount();
	Combat->LatchFireTap();
	Skid->ResetToTransform(Skid->GetActorTransform());
	W.Tick(2);
	TestEqual(TEXT("a latched tap is cleared by the reset"), Combat->GetShotCount(), ShotsBefore);
	return true;
}

#endif
