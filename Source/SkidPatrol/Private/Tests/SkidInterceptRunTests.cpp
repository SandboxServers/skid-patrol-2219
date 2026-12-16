// Skid Patrol 2219

#include "Misc/AutomationTest.h"
#include "EngineUtils.h"
#include "Engine/DataTable.h"
#include "InputCoreTypes.h"
#include "SkidCombatComponent.h"
#include "SkidCourier.h"
#include "SkidCourierRoute.h"
#include "SkidFalseSign.h"
#include "SkidFixedStepClock.h"
#include "SkidGameTestWorld.h"
#include "SkidGateMarker.h"
#include "SkidHoverMovementComponent.h"
#include "SkidHullComponent.h"
#include "SkidInterceptObjective.h"
#include "SkidInterceptRun.h"
#include "SkidInterceptTestSupport.h"
#include "SkidMissionScore.h"
#include "SkidPatrolGameMode.h"
#include "SkidPatrolPlayerController.h"
#include "SkidPawn.h"
#include "SkidPracticeDrone.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace SkidInterceptRunTestSupport
{
	/** The PlayerStart the practice-course helper spawns, in centimetres. The synthetic course starts 80 m ahead of it. */
	const FVector2D PlayerStartCm(-8000.f, 0.f);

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
		W.SpawnPlayerStart(FVector(PlayerStartCm.X, PlayerStartCm.Y, 0.f));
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

	/**
	 * Raises the events of a mask the way the world does: the hull's destruction, the courier's gate crossing and its
	 * stop, each from its own native event. Bit values follow ESkidInterceptEvent: destroyed 1, gate 2, stop 4.
	 */
	void RaiseEvents(USkidInterceptRun* Run, ASkidPawn* Skid, uint8 Mask)
	{
		if (Mask & 1)
		{
			Skid->GetHull()->OnHullDestroyedNative.Broadcast();
		}
		if (Mask & 2)
		{
			Run->GetCourier()->OnGateCrossedNative.Broadcast();
		}
		if (Mask & 4)
		{
			Run->GetCourier()->OnCourierStoppedNative.Broadcast();
		}
	}

	/** The priority the brief pins: destroyed beats gate, gate beats stop. */
	ESkidInterceptState ExpectedState(uint8 Mask)
	{
		if (Mask & 1)
		{
			return ESkidInterceptState::FailedDestroyed;
		}
		if (Mask & 2)
		{
			return ESkidInterceptState::FailedEscaped;
		}
		return ESkidInterceptState::Won;
	}

	/** Actors a run owns or leaves behind. A retry must leave these exactly as the first run had them. */
	struct FActorCounts
	{
		int32 Couriers = 0;
		int32 Skids = 0;
		int32 Markers = 0;
		int32 PracticeDrones = 0;
		int32 FalseSigns = 0;

		bool operator==(const FActorCounts& Other) const
		{
			return Couriers == Other.Couriers && Skids == Other.Skids && Markers == Other.Markers && PracticeDrones == Other.PracticeDrones && FalseSigns == Other.FalseSigns;
		}
	};

	FActorCounts CountActors(UWorld* World)
	{
		FActorCounts Counts;
		for (TActorIterator<ASkidCourier> It(World); It; ++It)
		{
			++Counts.Couriers;
		}
		for (TActorIterator<ASkidPawn> It(World); It; ++It)
		{
			++Counts.Skids;
		}
		for (TActorIterator<ASkidGateMarker> It(World); It; ++It)
		{
			++Counts.Markers;
		}
		for (TActorIterator<ASkidPracticeDrone> It(World); It; ++It)
		{
			++Counts.PracticeDrones;
		}
		for (TActorIterator<ASkidFalseSign> It(World); It; ++It)
		{
			++Counts.FalseSigns;
		}
		return Counts;
	}

	/** The run's objective and score state, as the results screen reads them. */
	struct FRunState
	{
		ESkidInterceptState State = ESkidInterceptState::Running;
		double Seconds = 0.0;
		int64 Steps = 0;
		int32 ObjectivesComplete = 0;
		bool bPrimaryComplete = false;
		float HullLost = 0.f;
		float ResultSeconds = 0.f;
	};

	FRunState ReadRunState(const USkidInterceptRun* Run)
	{
		FRunState State;
		State.State = Run->GetState();
		State.Seconds = Run->GetSimSeconds();
		State.Steps = Run->GetLocalStep();
		State.ObjectivesComplete = Run->GetResult().ObjectivesComplete;
		State.bPrimaryComplete = Run->GetResult().bPrimaryComplete;
		State.HullLost = Run->GetResult().HullLost;
		State.ResultSeconds = Run->GetResult().Seconds;
		return State;
	}

	/**
	 * Places a point and a heading on a polyline, at an arc length from its start. Past the last point the lane has
	 * rejoined the courier line, so the position runs straight on along +X from there.
	 */
	void PoseOnLane(const TArray<FVector2D>& Path, double ArcCm, FVector2D& OutXY, float& OutYawDeg)
	{
		OutYawDeg = 0.f;
		if (Path.IsEmpty())
		{
			OutXY = FVector2D::ZeroVector;
			return;
		}
		double Remaining = FMath::Max(0.0, ArcCm);
		for (int32 Index = 0; Index + 1 < Path.Num(); ++Index)
		{
			const FVector2D From = Path[Index];
			const FVector2D To = Path[Index + 1];
			const double Length = FVector2D::Distance(From, To);
			if (Length > 0.0 && Remaining <= Length)
			{
				const FVector2D Dir = (To - From) / Length;
				OutXY = From + Dir * Remaining;
				OutYawDeg = FMath::RadiansToDegrees(FMath::Atan2(Dir.Y, Dir.X));
				return;
			}
			Remaining -= Length;
		}
		OutXY = FVector2D(Path.Last().X + Remaining, Path.Last().Y);
	}

	/** Arc length of a polyline, in centimetres. */
	double PolylineLengthCm(const TArray<FVector2D>& Path)
	{
		double Length = 0.0;
		for (int32 Index = 0; Index + 1 < Path.Num(); ++Index)
		{
			Length += FVector2D::Distance(Path[Index], Path[Index + 1]);
		}
		return Length;
	}

	/**
	 * A scripted clean run on one player lane, in Classic (heading) aim. Each frame the skid is put on the lane's own path
	 * FollowLagCm behind the courier's arc position, so it classifies as that lane, and turned to face the courier. When
	 * bChaseAfterLane is set and the lane's path has run out, the skid closes on the courier along the courier line (a
	 * boost at the lane's end, as the sim pilot does). Fire is held through the key while the courier is on the final
	 * straight: the controller sets the combat trigger from input every tick, so a direct SetFireHeld would be overwritten.
	 * One frame is 1/60 s (two fixed steps). Returns true once the run has ended within MaxFrames.
	 */
	bool DriveLaneRun(FSkidGameWorld& W, USkidInterceptRun* Run, ASkidPawn* Skid, const USkidCourierRoute& Route, const TArray<FVector2D>& LanePath, bool bChaseAfterLane, int32 MaxFrames)
	{
		constexpr double FollowLagCm = 4000.0;
		constexpr float FrameSeconds = 1.f / 60.f;
		const double LaneLengthCm = PolylineLengthCm(LanePath);
		bool bFireKeyDown = false;
		for (int32 Frame = 0; Frame < MaxFrames && Run->GetState() == ESkidInterceptState::Running; ++Frame)
		{
			ASkidCourier* Courier = Run->GetCourier();
			if (!Courier)
			{
				return false;
			}
			// The lane path starts StartLeadCm behind the courier's own path start, so the skid's lane arc is the courier's
			// distance plus that lead, less the follow lag.
			const double LaneArcCm = Courier->GetDistanceCm() + Route.StartLeadCm - FollowLagCm;
			const FVector2D CourierXY = Courier->GetShotTargetPositionCm();
			FVector2D Pos;
			float LaneYawDeg = 0.f;
			if (bChaseAfterLane && LaneArcCm >= LaneLengthCm)
			{
				Pos = FVector2D(CourierXY.X - FollowLagCm, CourierXY.Y);
			}
			else
			{
				PoseOnLane(LanePath, LaneArcCm, Pos, LaneYawDeg);
			}
			const FVector2D ToCourier = CourierXY - Pos;
			const float FacingDeg = FMath::RadiansToDegrees(FMath::Atan2(ToCourier.Y, ToCourier.X));
			const double HoverZ = Skid->GetActorLocation().Z;
			// A pose reset clears the trigger and latch; the key state then re-arms fire on this frame's input.
			Skid->ResetToTransform(FTransform(FRotator(0.f, FacingDeg, 0.f), FVector(Pos.X, Pos.Y, HoverZ)));
			const bool bWantFire = Courier->IsOnFinalStraight() && !Courier->IsHalted();
			if (bWantFire != bFireKeyDown)
			{
				W.SetKey(EKeys::SpaceBar, bWantFire);
				bFireKeyDown = bWantFire;
			}
			W.Tick(1, FrameSeconds);
		}
		if (bFireKeyDown)
		{
			W.SetKey(EKeys::SpaceBar, false);
		}
		return Run->GetState() != ESkidInterceptState::Running;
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidInterceptRunSingleTerminalTransition, "SkidPatrol.Game.InterceptRun.SingleTerminalTransition", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidInterceptRunSingleTerminalTransition::RunTest(const FString& Parameters)
{
	using namespace SkidInterceptRunTestSupport;
	// Every non-empty subset of the three events, at each frame rate. Each case is a fresh world, so the cases are independent.
	const int32 FrameRates[] = {30, 60, 120, 144};
	for (uint8 Mask = 1; Mask <= 7; ++Mask)
	{
		for (const int32 Rate : FrameRates)
		{
			FSkidGameWorld W;
			ASkidPatrolGameMode* Mode = StartPracticeCourse(W);
			FRouteHandle Handle(SkidInterceptSimTestSupport::MakeSyntheticRoute());
			USkidInterceptRun* Run = StartRun(Mode, Handle.Route);
			ASkidPawn* Skid = PossessedSkid(W);
			const FString Case = FString::Printf(TEXT("mask %d at %d FPS"), Mask, Rate);
			if (!TestNotNull(*(Case + TEXT(": run starts")), Run) || !TestNotNull(*(Case + TEXT(": skid possessed")), Skid))
			{
				return false;
			}

			// The events land between frames and settle on the next fixed step, as they do in play.
			RaiseEvents(Run, Skid, Mask);
			W.Tick(FMath::Max(1, Rate / 4), 1.f / Rate);

			TestTrue(*(Case + TEXT(": reaches a terminal state")), Run->GetObjective()->IsTerminal());
			TestTrue(*(Case + TEXT(": priority is destroyed, then gate, then stop")), Run->GetState() == ExpectedState(Mask));
			TestEqual(*(Case + TEXT(": one completion broadcast")), Run->GetObjective()->GetCompletionBroadcastCount(), 1);
			TestEqual(*(Case + TEXT(": one result computed")), Run->GetObjective()->GetResultComputeCount(), 1);
			const ESkidInterceptState Terminal = Run->GetState();

			// An event after the terminal state changes nothing, at this frame rate as well.
			RaiseEvents(Run, Skid, 7);
			W.Tick(FMath::Max(1, Rate / 4), 1.f / Rate);
			TestTrue(*(Case + TEXT(": a later event leaves the state alone")), Run->GetState() == Terminal);
			TestEqual(*(Case + TEXT(": still one completion after a later event")), Run->GetObjective()->GetCompletionBroadcastCount(), 1);
			TestEqual(*(Case + TEXT(": still one result after a later event")), Run->GetObjective()->GetResultComputeCount(), 1);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidInterceptRunTerminalSideEffects, "SkidPatrol.Game.InterceptRun.TerminalSideEffects", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidInterceptRunTerminalSideEffects::RunTest(const FString& Parameters)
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

	StopCourier(Run);
	W.Tick(2);
	TestTrue(TEXT("the run is won"), Run->GetState() == ESkidInterceptState::Won);
	TestTrue(TEXT("the courier halts"), Run->GetCourier()->IsHalted());
	TestTrue(TEXT("the hull goes invulnerable"), Skid->GetHull()->bInvulnerable);
	TestTrue(TEXT("gameplay input locks"), W.Controller->IsGameplayInputLocked());

	// Damage after the end does nothing to the hull.
	const float ArmourLostBefore = Skid->GetHull()->GetArmourLostFraction();
	Skid->GetHull()->ApplyDamage(90.f);
	TestTrue(TEXT("damage after the end leaves the armour alone"), FMath::IsNearlyEqual(Skid->GetHull()->GetArmourLostFraction(), ArmourLostBefore));

	// Reset is still allowed: after the lockout, R restarts the run.
	W.Tick(40);
	W.SetKey(EKeys::R, true);
	W.Tick(2);
	W.SetKey(EKeys::R, false);
	W.Tick(2);
	TestEqual(TEXT("R still restarts after a win"), Run->GetRestartCount(), 1);
	TestFalse(TEXT("input unlocks on the restart"), W.Controller->IsGameplayInputLocked());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidInterceptRunFreshState, "SkidPatrol.Game.InterceptRun.FreshState", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidInterceptRunFreshState::RunTest(const FString& Parameters)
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

	// Put the run into a dirty state: the skid off its start and hurt, the gun warm, the courier moved, and a loss on the screen.
	Skid->ResetToTransform(FTransform(FRotator::ZeroRotator, FVector(-2000.f, 3000.f, Skid->GetActorLocation().Z)));
	Skid->GetHull()->ApplyDamage(130.f);
	W.SetKey(EKeys::SpaceBar, true);
	W.Tick(10);
	W.SetKey(EKeys::SpaceBar, false);
	TestTrue(TEXT("the gun is warm before the retry"), Combat->GetHeat().Heat > 0.f || Combat->GetHeat().bOverheated);
	Run->StepForTest(static_cast<float>(FSkidFixedStepClock::StepSeconds));
	const FSkidInterceptObjective* OldObjective = Run->GetObjective();
	DestroySkid(W);
	W.Tick(2);
	TestTrue(TEXT("the wreck ends the run"), Run->GetState() == ESkidInterceptState::FailedDestroyed);

	W.Tick(40);
	Run->RequestRestart(true);
	TestEqual(TEXT("the retry ran"), Run->GetRestartCount(), 1);

	// The skid is back at the PlayerStart, with the spec's shield and armour and a clear gun.
	const FVector Location = Skid->GetActorLocation();
	TestTrue(TEXT("the skid is at the PlayerStart"), FVector2D::Distance(FVector2D(Location.X, Location.Y), PlayerStartCm) < 1.f);
	TestTrue(TEXT("full shield"), FMath::IsNearlyEqual(Skid->GetHull()->GetState().Shield, Skid->GetHull()->Spec.MaxShield));
	TestTrue(TEXT("full armour"), FMath::IsNearlyEqual(Skid->GetHull()->GetState().Armour, Skid->GetHull()->Spec.MaxArmour));
	TestTrue(TEXT("no armour lost"), FMath::IsNearlyEqual(Skid->GetHull()->GetArmourLostFraction(), 0.f));
	TestTrue(TEXT("heat is clear"), FMath::IsNearlyZero(Combat->GetHeat().Heat) && !Combat->GetHeat().bOverheated);
	TestFalse(TEXT("the hull is no longer invulnerable"), Skid->GetHull()->bInvulnerable);

	// The courier is back at its start, with full health and not halted or stopped.
	ASkidCourier* Courier = Run->GetCourier();
	TestTrue(TEXT("the courier is at its start"), Courier->GetDistanceCm() == 0.f && Courier->GetShotTargetPositionCm().Equals(FVector2D(0.f, 0.f)));
	TestTrue(TEXT("the courier is at full health"), FMath::IsNearlyEqual(Courier->GetModel().Damage.Shield, Courier->GetModel().Spec.MaxShield) && FMath::IsNearlyEqual(Courier->GetModel().Damage.Armour, Courier->GetModel().Spec.MaxArmour));
	TestFalse(TEXT("the courier is not halted"), Courier->IsHalted());
	TestFalse(TEXT("the courier is not stopped"), Courier->IsStopped());

	// A new objective instance, running, with zero time, steps and score.
	TestTrue(TEXT("a new objective instance"), Run->GetObjective() != OldObjective);
	TestTrue(TEXT("the new objective is running"), Run->GetState() == ESkidInterceptState::Running);
	TestTrue(TEXT("zero time"), Run->GetSimSeconds() == 0.0);
	TestTrue(TEXT("zero steps"), Run->GetLocalStep() == 0);
	TestEqual(TEXT("zero objectives complete"), Run->GetResult().ObjectivesComplete, 0);
	TestFalse(TEXT("no primary completion"), Run->GetResult().bPrimaryComplete);
	TestTrue(TEXT("zero seconds on the result"), Run->GetResult().Seconds == 0.f);

	TestFalse(TEXT("input is unlocked"), W.Controller->IsGameplayInputLocked());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidInterceptRunCourierStartsClear, "SkidPatrol.Game.InterceptRun.CourierStartsClear", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidInterceptRunCourierStartsClear::RunTest(const FString& Parameters)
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

	const FVector SkidLocation = Skid->GetActorLocation();
	const float Gap = FVector2D::Distance(FVector2D(SkidLocation.X, SkidLocation.Y), Run->GetCourier()->GetShotTargetPositionCm());
	TestTrue(TEXT("the courier starts 80 m ahead of the skid"), FMath::IsNearlyEqual(Gap, 8000.f, 5.f));
	TestTrue(TEXT("the courier starts outside the 60 m range"), Gap > 6000.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidInterceptRunServiceLaneWins, "SkidPatrol.Game.InterceptRun.ServiceLaneWins", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidInterceptRunServiceLaneWins::RunTest(const FString& Parameters)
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

	// The stop lands about 50 s in, on the final straight. The loop caps at 70 s, past the 65 s gate, so an escape would
	// also end it; the loop stops as soon as the run ends either way.
	W.Controller->SetControlScheme(ESkidControlScheme::Classic);
	const bool bEnded = DriveLaneRun(W, Run, Skid, *Handle.Route, Handle.Route->ServiceLanePlayerPathCm, false, 70 * 60);
	TestTrue(TEXT("the scripted service-lane run ends"), bEnded);
	TestTrue(TEXT("the service-lane shots were not blocked by the lane rule"), Combat->GetShotBlockedCount() == 0);
	TestTrue(TEXT("twenty hits were needed and landed"), Combat->GetShotCount() >= 20);
	TestTrue(TEXT("the scripted service-lane run is won"), Run->GetState() == ESkidInterceptState::Won);
	TestTrue(TEXT("the courier is stopped, not through the gate"), Run->GetCourier() && Run->GetCourier()->IsStopped());
	if (Run->GetObjective())
	{
		const double Terminal = Run->GetObjective()->GetTerminalSeconds();
		TestTrue(TEXT("the stop comes after the final straight opens at 47.5 s"), Terminal > 47.5);
		TestTrue(TEXT("the stop comes before the gate at about 65 s"), Terminal < 65.0);
	}
	TestTrue(TEXT("the lane-gated shots from the service lane stopped the courier"), Run->GetCourier()->GetModel().IsDestroyed());
	return true;
}

namespace SkidInterceptRunTestSupport
{
	/** The outcome of one scripted lane run, read after the run ends. */
	struct FLaneRunOutcome
	{
		bool bEnded = false;
		ESkidInterceptState State = ESkidInterceptState::Running;
		double Terminal = 0.0;
		int32 Shots = 0;
		int32 ShotsBlocked = 0;
		bool bStopped = false;
	};

	/** Plays one scripted run in its own world on the synthetic route, Classic aim. Returns false if the run did not start. */
	bool PlayLaneRun(bool bMainChannel, bool bChaseAfterLane, FLaneRunOutcome& Out)
	{
		FSkidGameWorld W;
		ASkidPatrolGameMode* Mode = StartPracticeCourse(W);
		FRouteHandle Handle(SkidInterceptSimTestSupport::MakeSyntheticRoute());
		USkidInterceptRun* Run = StartRun(Mode, Handle.Route);
		ASkidPawn* Skid = PossessedSkid(W);
		USkidCombatComponent* Combat = Skid ? Skid->FindComponentByClass<USkidCombatComponent>() : nullptr;
		if (!Run || !Skid || !Combat || !W.Controller)
		{
			return false;
		}
		W.Controller->SetControlScheme(ESkidControlScheme::Classic);
		const TArray<FVector2D>& LanePath = bMainChannel ? Handle.Route->MainChannelPlayerPathCm : Handle.Route->ServiceLanePlayerPathCm;
		Out.bEnded = DriveLaneRun(W, Run, Skid, *Handle.Route, LanePath, bChaseAfterLane, 70 * 60);
		Out.State = Run->GetState();
		Out.Terminal = Run->GetObjective() ? Run->GetObjective()->GetTerminalSeconds() : 0.0;
		Out.Shots = Combat->GetShotCount();
		Out.ShotsBlocked = Combat->GetShotBlockedCount();
		Out.bStopped = Run->GetCourier() && Run->GetCourier()->IsStopped();
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidInterceptRunMainChannelWins, "SkidPatrol.Game.InterceptRun.MainChannelWins", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidInterceptRunMainChannelWins::RunTest(const FString& Parameters)
{
	using namespace SkidInterceptRunTestSupport;
	// The clean service-lane run is the reference. Each lane runs in its own world, on the same synthetic route.
	FLaneRunOutcome Service;
	FLaneRunOutcome Main;
	if (!TestTrue(TEXT("the service-lane reference run starts"), PlayLaneRun(false, false, Service)))
	{
		return false;
	}
	if (!TestTrue(TEXT("the main-channel run starts"), PlayLaneRun(true, true, Main)))
	{
		return false;
	}

	TestTrue(TEXT("the scripted main-channel run ends"), Main.bEnded);
	TestTrue(TEXT("the main-channel run is won"), Main.State == ESkidInterceptState::Won);
	TestTrue(TEXT("the courier is stopped, not through the gate"), Main.bStopped);
	TestTrue(TEXT("twenty hits were needed and landed"), Main.Shots >= 20);
	TestEqual(TEXT("the main-channel shots were not blocked by the lane rule"), Main.ShotsBlocked, 0);
	TestTrue(TEXT("the main-channel stop comes after the final straight opens at 47.5 s"), Main.Terminal > 47.5);
	TestTrue(TEXT("the main-channel stop comes before the gate at about 65 s"), Main.Terminal < 65.0);
	TestTrue(TEXT("the main channel clears more than a second after the clean service lane"), Main.Terminal > Service.Terminal + 1.0);
	AddInfo(FString::Printf(TEXT("service lane stops at %.2f s, main channel at %.2f s"), Service.Terminal, Main.Terminal));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidInterceptRunNoStoryLoaded, "SkidPatrol.Game.InterceptRun.NoStoryLoaded", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidInterceptRunNoStoryLoaded::RunTest(const FString& Parameters)
{
	using namespace SkidInterceptRunTestSupport;
	// The run plays start to finish without loading any story table. Story tables loaded by other tests in this process
	// do not count: the check is that this run adds none.
	auto CountStoryTables = []()
	{
		int32 Count = 0;
		for (TObjectIterator<UDataTable> It; It; ++It)
		{
			if (It->GetPathName().Contains(TEXT("/Story/")))
			{
				++Count;
			}
		}
		return Count;
	};
	const int32 StoryTablesBefore = CountStoryTables();

	FSkidGameWorld W;
	ASkidPatrolGameMode* Mode = StartPracticeCourse(W);
	FRouteHandle Handle(SkidInterceptSimTestSupport::MakeSyntheticRoute());
	USkidInterceptRun* Run = StartRun(Mode, Handle.Route);
	if (!TestNotNull(TEXT("run starts"), Run))
	{
		return false;
	}
	StopCourier(Run);
	W.Tick(2);
	TestTrue(TEXT("the run completes with no story data"), Run->GetState() == ESkidInterceptState::Won);
	TestEqual(TEXT("the run loads no story tables"), CountStoryTables(), StoryTablesBefore);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidInterceptRunTwentyRestarts, "SkidPatrol.Game.InterceptRun.TwentyRestarts", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidInterceptRunTwentyRestarts::RunTest(const FString& Parameters)
{
	using namespace SkidInterceptRunTestSupport;
	FSkidGameWorld W;
	ASkidPatrolGameMode* Mode = StartPracticeCourse(W);
	FRouteHandle Handle(SkidInterceptSimTestSupport::MakeSyntheticRoute());
	// Two markers, the course's maximum: a leftover marker after a retry would show in the counts.
	Handle.Route->MarkerTransforms = {FTransform(FVector(30000.f, 0.f, 0.f)), FTransform(FVector(130000.f, 0.f, 0.f))};
	USkidInterceptRun* Run = StartRun(Mode, Handle.Route);
	if (!TestNotNull(TEXT("run starts"), Run))
	{
		return false;
	}
	UWorld* World = W.World;

	// The first run's counts and state are the reference every retry must match.
	const FActorCounts FirstCounts = CountActors(World);
	const FRunState FirstState = ReadRunState(Run);
	TestEqual(TEXT("the first run has one courier"), FirstCounts.Couriers, 1);
	TestEqual(TEXT("the first run has one skid"), FirstCounts.Skids, 1);
	TestEqual(TEXT("the first run has two markers"), FirstCounts.Markers, 2);
	TestEqual(TEXT("the first run has no practice drone"), FirstCounts.PracticeDrones, 0);
	TestEqual(TEXT("the first run has one false sign"), FirstCounts.FalseSigns, 1);

	// Each cycle plays one of three outcomes in turn: a courier stop (win), a gate crossing (escape), and a wreck. Each
	// run is stepped the same number of steps before its event, so its result is the same every time it occurs.
	const float StepSeconds = static_cast<float>(FSkidFixedStepClock::StepSeconds);
	constexpr int32 StepsBeforeEvent = 600;
	ESkidInterceptState KindState[3] = {ESkidInterceptState::Won, ESkidInterceptState::FailedEscaped, ESkidInterceptState::FailedDestroyed};
	FRunState KindFirst[3];
	bool bKindSeen[3] = {false, false, false};

	for (int32 Cycle = 0; Cycle < 20; ++Cycle)
	{
		const int32 Kind = Cycle % 3;
		for (int32 Step = 0; Step < StepsBeforeEvent; ++Step)
		{
			Run->StepForTest(StepSeconds);
		}
		// Flip the false sign before each event, so every restart rebuilds a sign that has already flipped.
		ASkidFalseSign* Sign = Run->GetFalseSign();
		if (!TestNotNull(FString::Printf(TEXT("cycle %d has a false sign"), Cycle), Sign))
		{
			return false;
		}
		Sign->SetProgress(1.f);
		TestTrue(FString::Printf(TEXT("cycle %d: the sign flipped before the restart"), Cycle), Sign->IsFlipped());
		switch (Kind)
		{
			case 0:
				StopCourier(Run);
				break;
			case 1:
				Run->GetCourier()->OnGateCrossedNative.Broadcast();
				break;
			default:
				DestroySkid(W);
				break;
		}
		Run->StepForTest(StepSeconds);

		const FRunState Ended = ReadRunState(Run);
		if (!TestTrue(FString::Printf(TEXT("cycle %d ends in the expected state"), Cycle), Ended.State == KindState[Kind]))
		{
			return false;
		}
		// The same outcome gives the same result, cycle after cycle.
		if (!bKindSeen[Kind])
		{
			KindFirst[Kind] = Ended;
			bKindSeen[Kind] = true;
		}
		else
		{
			TestEqual(FString::Printf(TEXT("cycle %d matches the first %d result: objectives"), Cycle, Kind), Ended.ObjectivesComplete, KindFirst[Kind].ObjectivesComplete);
			TestTrue(FString::Printf(TEXT("cycle %d matches the first %d result: primary"), Cycle, Kind), Ended.bPrimaryComplete == KindFirst[Kind].bPrimaryComplete);
			TestTrue(FString::Printf(TEXT("cycle %d matches the first %d result: seconds"), Cycle, Kind), FMath::IsNearlyEqual(Ended.ResultSeconds, KindFirst[Kind].ResultSeconds, 0.001f));
			TestTrue(FString::Printf(TEXT("cycle %d matches the first %d result: hull lost"), Cycle, Kind), FMath::IsNearlyEqual(Ended.HullLost, KindFirst[Kind].HullLost, 0.001f));
		}

		// The retry: once the results have been up, one request rebuilds the run.
		Run->AdvanceRealSeconds(1.f);
		Run->RequestRestart(true);
		if (!TestEqual(FString::Printf(TEXT("cycle %d: restart count follows the cycle"), Cycle), Run->GetRestartCount(), Cycle + 1))
		{
			return false;
		}

		const FRunState Fresh = ReadRunState(Run);
		TestTrue(FString::Printf(TEXT("cycle %d: the restarted run is running"), Cycle), Fresh.State == ESkidInterceptState::Running);
		TestTrue(FString::Printf(TEXT("cycle %d: fresh sim clock"), Cycle), Fresh.Seconds == FirstState.Seconds);
		TestTrue(FString::Printf(TEXT("cycle %d: fresh step count"), Cycle), Fresh.Steps == FirstState.Steps);
		TestEqual(FString::Printf(TEXT("cycle %d: objectives match a first run"), Cycle), Fresh.ObjectivesComplete, FirstState.ObjectivesComplete);
		TestTrue(FString::Printf(TEXT("cycle %d: result is empty as on a first run"), Cycle), Fresh.bPrimaryComplete == FirstState.bPrimaryComplete);
		TestTrue(FString::Printf(TEXT("cycle %d: no leftover hull loss"), Cycle), FMath::IsNearlyEqual(Fresh.HullLost, FirstState.HullLost));

		// The false sign: the same actor, rebuilt unflipped with its flip count cleared.
		TestTrue(FString::Printf(TEXT("cycle %d: the sign is the same actor"), Cycle), Run->GetFalseSign() == Sign);
		TestFalse(FString::Printf(TEXT("cycle %d: the rebuilt sign is unflipped"), Cycle), Sign->IsFlipped());
		TestEqual(FString::Printf(TEXT("cycle %d: the rebuilt sign has no flips counted"), Cycle), Sign->GetFlipCount(), 0);

		// Actors: the same courier, skid and markers as the first run, and no practice drone at any point.
		const FActorCounts Counts = CountActors(World);
		TestTrue(FString::Printf(TEXT("cycle %d: actor counts match a first run (couriers %d, skids %d, markers %d, drones %d)"), Cycle, Counts.Couriers, Counts.Skids, Counts.Markers, Counts.PracticeDrones), Counts == FirstCounts);
	}

	TestEqual(TEXT("twenty restarts were counted"), Run->GetRestartCount(), 20);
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidInterceptRunHeldClockDoesNotAdvance, "SkidPatrol.Game.InterceptRun.HeldClockDoesNotAdvance", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidInterceptRunHeldClockDoesNotAdvance::RunTest(const FString& Parameters)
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

	// An unheld run steps: the clock and the step counter both move.
	const float StepSeconds = static_cast<float>(FSkidFixedStepClock::StepSeconds);
	for (int32 Step = 0; Step < 60; ++Step)
	{
		Run->StepForTest(StepSeconds);
	}
	const double Running = Run->GetSimSeconds();
	const int64 RunningSteps = Run->GetLocalStep();
	TestTrue(TEXT("the free run's clock advances"), Running > 0.0);

	// Held: sixty more steps leave the clock, the step counter and the state exactly where they were.
	Run->SetHeld(true);
	TestTrue(TEXT("the run reports held"), Run->IsHeld());
	for (int32 Step = 0; Step < 60; ++Step)
	{
		Run->StepForTest(StepSeconds);
	}
	TestTrue(TEXT("held: the sim clock does not advance"), Run->GetSimSeconds() == Running);
	TestTrue(TEXT("held: the step counter does not advance"), Run->GetLocalStep() == RunningSteps);
	TestTrue(TEXT("held: the run is still running"), Run->GetState() == ESkidInterceptState::Running);

	// Released: the clock picks up from where it stopped.
	Run->SetHeld(false);
	TestFalse(TEXT("the run reports released"), Run->IsHeld());
	Run->StepForTest(StepSeconds);
	TestTrue(TEXT("released: the sim clock advances"), Run->GetSimSeconds() > Running);
	TestTrue(TEXT("released: the step counter advances"), Run->GetLocalStep() > RunningSteps);
	return true;
}

#endif
