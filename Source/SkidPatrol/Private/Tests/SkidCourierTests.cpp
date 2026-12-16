// Skid Patrol 2219

#include "Misc/AutomationTest.h"
#include "SkidCourier.h"
#include "SkidCourierRoute.h"
#include "SkidFixedStepClock.h"
#include "SkidGameTestWorld.h"
#include "SkidShotTarget.h"
#include "Engine/World.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	/** Each shot's damage. Shield 80 plus armour 80 with no regen is exactly twenty hits. */
	constexpr float CourierHitDamage = 8.f;
	constexpr int32 CourierHitsToStop = 20;

	/** The courier's route in centimetres: a straight course along +X, with the gate across it at x = 5000. */
	struct FCourierCourse
	{
		USkidCourierRoute* Route = nullptr;

		FCourierCourse()
		{
			Route = NewObject<USkidCourierRoute>(GetTransientPackage());
			Route->AddToRoot();
			Route->PathCm = {FVector2D(0.f, 0.f), FVector2D(130000.f, 0.f)};
			Route->GateA = FVector2D(5000.f, -500.f);
			Route->GateB = FVector2D(5000.f, 500.f);
			Route->CruiseSpeedCmPerSec = 2000.f;
			Route->FinalStraightCm = 35000.f;
		}

		~FCourierCourse()
		{
			if (Route)
			{
				Route->RemoveFromRoot();
			}
		}
	};

	float FixedStep()
	{
		return static_cast<float>(FSkidFixedStepClock::StepSeconds);
	}

	void StepCourier(ASkidCourier* Courier, int32 Steps)
	{
		for (int32 I = 0; I < Steps; ++I)
		{
			Courier->StepFixed(FixedStep());
		}
	}

	/** Fires hits at the courier until it reports Destroyed or Limit hits land. Returns the number of hits landed. */
	int32 LandHitsUntilDestroyed(ASkidCourier* Courier, int32 Limit)
	{
		int32 Hits = 0;
		while (Hits < Limit)
		{
			++Hits;
			if (Courier->ReceiveShot(CourierHitDamage, FVector2D(1.f, 0.f)) == ESkidShotOutcome::Destroyed)
			{
				return Hits;
			}
		}
		return Hits;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCourierTwentyHitsStop, "SkidPatrol.Game.Courier.TwentyHitsStop", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCourierTwentyHitsStop::RunTest(const FString& Parameters)
{
	FSkidGameWorld W;
	FCourierCourse Course;
	ASkidCourier* Courier = W.World->SpawnActor<ASkidCourier>();
	if (!TestNotNull(TEXT("courier spawned"), Courier))
	{
		return false;
	}
	Courier->ResetCourier(*Course.Route, 0.f);

	int32 Stops = 0;
	Courier->OnCourierStoppedNative.AddLambda([&Stops]()
		{ ++Stops; });

	for (int32 Hit = 1; Hit < CourierHitsToStop; ++Hit)
	{
		const ESkidShotOutcome Outcome = Courier->ReceiveShot(CourierHitDamage, FVector2D(1.f, 0.f));
		TestTrue(FString::Printf(TEXT("hit %d lands and does not stop the courier"), Hit), Outcome == ESkidShotOutcome::ShieldHit || Outcome == ESkidShotOutcome::ArmourHit);
	}
	TestFalse(TEXT("19 hits leave the courier running"), Courier->IsStopped());
	TestEqual(TEXT("no stop event before the twentieth hit"), Stops, 0);

	TestEqual(TEXT("the twentieth hit destroys the courier"), Courier->ReceiveShot(CourierHitDamage, FVector2D(1.f, 0.f)), ESkidShotOutcome::Destroyed);
	TestTrue(TEXT("the courier reports stopped"), Courier->IsStopped());
	TestEqual(TEXT("the stop event fires once"), Stops, 1);

	TestEqual(TEXT("a hit after the stop is ignored"), Courier->ReceiveShot(CourierHitDamage, FVector2D(1.f, 0.f)), ESkidShotOutcome::Ignored);
	TestEqual(TEXT("a further hit does not fire the stop event again"), Stops, 1);

	const float StoppedAt = Courier->GetDistanceCm();
	StepCourier(Courier, 240);
	TestEqual(TEXT("a destroyed courier does not move"), Courier->GetDistanceCm(), StoppedAt);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCourierNoShieldRegen, "SkidPatrol.Game.Courier.NoShieldRegen", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCourierNoShieldRegen::RunTest(const FString& Parameters)
{
	FSkidGameWorld W;
	FCourierCourse Course;
	ASkidCourier* Courier = W.World->SpawnActor<ASkidCourier>();
	if (!TestNotNull(TEXT("courier spawned"), Courier))
	{
		return false;
	}
	Courier->ResetCourier(*Course.Route, 0.f);

	Courier->ReceiveShot(CourierHitDamage, FVector2D(1.f, 0.f));
	TestTrue(TEXT("one hit takes shield to 72"), FMath::IsNearlyEqual(Courier->GetModel().Damage.Shield, 72.f, 1e-3f));

	// Ten seconds of fixed steps: the shield must stay down.
	StepCourier(Courier, 1200);
	TestTrue(TEXT("shield stays at 72 after ten seconds"), FMath::IsNearlyEqual(Courier->GetModel().Damage.Shield, 72.f, 1e-3f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCourierFrameRateAgreement, "SkidPatrol.Game.Courier.FrameRateAgreement", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCourierFrameRateAgreement::RunTest(const FString& Parameters)
{
	FSkidGameWorld W;
	FCourierCourse Course;
	ASkidCourier* Courier = W.World->SpawnActor<ASkidCourier>();
	if (!TestNotNull(TEXT("courier spawned"), Courier))
	{
		return false;
	}

	const int32 Rates[4] = {30, 60, 120, 144};
	const double Seconds = 10.0;
	for (int32 Rate : Rates)
	{
		Courier->ResetCourier(*Course.Route, 0.f);

		FSkidFixedStepClock Clock;
		const int32 Frames = static_cast<int32>(Rate * Seconds);
		for (int32 Frame = 0; Frame < Frames; ++Frame)
		{
			StepCourier(Courier, Clock.Advance(1.0 / Rate));
		}

		// 2000 cm/s for ten seconds is 20000 cm; one fixed step is 2000/120 cm of slack.
		const float Expected = 20000.f;
		const float Tolerance = 2000.f / 120.f;
		TestTrue(FString::Printf(TEXT("%d FPS: distance after ten seconds is 20000 cm within one step"), Rate), FMath::Abs(Courier->GetDistanceCm() - Expected) <= Tolerance);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCourierGateCrossedOnce, "SkidPatrol.Game.Courier.GateCrossedOnce", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCourierGateCrossedOnce::RunTest(const FString& Parameters)
{
	FSkidGameWorld W;
	FCourierCourse Course;
	ASkidCourier* Courier = W.World->SpawnActor<ASkidCourier>();
	if (!TestNotNull(TEXT("courier spawned"), Courier))
	{
		return false;
	}
	Courier->ResetCourier(*Course.Route, 0.f);

	int32 Crossings = 0;
	Courier->OnGateCrossedNative.AddLambda([&Crossings]()
		{ ++Crossings; });

	// The gate is at x = 5000; ten seconds at 2000 cm/s carries the courier well past it.
	StepCourier(Courier, 1200);
	TestEqual(TEXT("the gate crossing fires exactly once"), Crossings, 1);
	TestTrue(TEXT("the courier passed the gate"), Courier->GetDistanceCm() > 5000.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCourierResetRestoresLife, "SkidPatrol.Game.Courier.ResetRestoresLife", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCourierResetRestoresLife::RunTest(const FString& Parameters)
{
	FSkidGameWorld W;
	FCourierCourse Course;
	ASkidCourier* Courier = W.World->SpawnActor<ASkidCourier>();
	if (!TestNotNull(TEXT("courier spawned"), Courier))
	{
		return false;
	}
	Courier->ResetCourier(*Course.Route, 0.f);

	int32 Stops = 0;
	Courier->OnCourierStoppedNative.AddLambda([&Stops]()
		{ ++Stops; });

	TestEqual(TEXT("first life ends on the twentieth hit"), LandHitsUntilDestroyed(Courier, CourierHitsToStop + 5), CourierHitsToStop);
	TestEqual(TEXT("first life stop event fires once"), Stops, 1);

	Courier->ResetCourier(*Course.Route, 0.f);
	TestFalse(TEXT("a reset courier is not stopped"), Courier->IsStopped());
	TestFalse(TEXT("a reset courier is not halted"), Courier->IsHalted());
	TestTrue(TEXT("a reset courier can take shots"), Courier->CanReceiveShot());
	TestTrue(TEXT("a reset courier has full shield"), FMath::IsNearlyEqual(Courier->GetModel().Damage.Shield, 80.f, 1e-3f));
	TestTrue(TEXT("a reset courier is back at the route start"), FMath::IsNearlyZero(Courier->GetDistanceCm(), 1e-3f));

	TestEqual(TEXT("second life ends on the twentieth hit too"), LandHitsUntilDestroyed(Courier, CourierHitsToStop + 5), CourierHitsToStop);
	TestEqual(TEXT("the second life fires its own stop event"), Stops, 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCourierHaltStopsMovementAndShots, "SkidPatrol.Game.Courier.HaltStopsMovementAndShots", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCourierHaltStopsMovementAndShots::RunTest(const FString& Parameters)
{
	FSkidGameWorld W;
	FCourierCourse Course;
	ASkidCourier* Courier = W.World->SpawnActor<ASkidCourier>();
	if (!TestNotNull(TEXT("courier spawned"), Courier))
	{
		return false;
	}
	Courier->ResetCourier(*Course.Route, 0.f);
	StepCourier(Courier, 120);
	const float HaltedAt = Courier->GetDistanceCm();

	Courier->Halt();
	TestTrue(TEXT("a halted courier reports halted"), Courier->IsHalted());
	TestFalse(TEXT("a halted courier cannot take shots"), Courier->CanReceiveShot());
	TestEqual(TEXT("a halted courier ignores shots"), Courier->ReceiveShot(CourierHitDamage, FVector2D(1.f, 0.f)), ESkidShotOutcome::Ignored);
	TestTrue(TEXT("a halted courier keeps its shield"), FMath::IsNearlyEqual(Courier->GetModel().Damage.Shield, 80.f, 1e-3f));

	StepCourier(Courier, 600);
	TestEqual(TEXT("a halted courier does not move"), Courier->GetDistanceCm(), HaltedAt);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCourierLaneCueSelection, "SkidPatrol.Game.Courier.LaneCueSelection", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCourierLaneCueSelection::RunTest(const FString& Parameters)
{
	const float StraightStart = 95000.f;
	TestEqual(TEXT("just before the final straight the lane is locked"), ASkidCourier::LaneCueFor(94999.f, StraightStart), ESkidLaneCue::LaneLocked);
	TestEqual(TEXT("at the start of the final straight the lane is clear"), ASkidCourier::LaneCueFor(95000.f, StraightStart), ESkidLaneCue::ClearToFire);
	TestEqual(TEXT("after the final straight starts the lane stays clear"), ASkidCourier::LaneCueFor(130000.f, StraightStart), ESkidLaneCue::ClearToFire);

	FSkidGameWorld W;
	FCourierCourse Course;
	ASkidCourier* Courier = W.World->SpawnActor<ASkidCourier>();
	if (!TestNotNull(TEXT("courier spawned"), Courier))
	{
		return false;
	}
	Courier->ResetCourier(*Course.Route, 0.f);
	TestFalse(TEXT("a courier at the start is not on the final straight"), Courier->IsOnFinalStraight());
	TestEqual(TEXT("the shown cue starts locked"), Courier->GetShownLaneCue(), ESkidLaneCue::LaneLocked);

	// Fly to the final straight (95000 cm at 2000 cm/s is 47.5 s), then let Tick show the new cue.
	int32 Steps = 0;
	while (!Courier->IsOnFinalStraight() && Steps < 6000)
	{
		Courier->StepFixed(FixedStep());
		++Steps;
	}
	TestTrue(TEXT("the courier reaches the final straight"), Courier->IsOnFinalStraight());
	Courier->Tick(1.f / 60.f);
	TestEqual(TEXT("on the final straight the shown cue is clear to fire"), Courier->GetShownLaneCue(), ESkidLaneCue::ClearToFire);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCourierLaneCuePulseDistinct, "SkidPatrol.Game.Courier.LaneCuePulseDistinct", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCourierLaneCuePulseDistinct::RunTest(const FString& Parameters)
{
	const float Locked = ASkidCourier::LaneCuePulse(ESkidLaneCue::LaneLocked, 0.1);
	const float Clear = ASkidCourier::LaneCuePulse(ESkidLaneCue::ClearToFire, 0.1);
	TestTrue(TEXT("the two cues read apart at the same moment"), FMath::Abs(Locked - Clear) > 0.1f);

	TestTrue(TEXT("the locked pulse is periodic on its own period"), FMath::IsNearlyEqual(ASkidCourier::LaneCuePulse(ESkidLaneCue::LaneLocked, 0.3), ASkidCourier::LaneCuePulse(ESkidLaneCue::LaneLocked, 0.3 + ASkidCourier::DefaultLaneLockedPulsePeriodSeconds), 1e-4f));
	TestTrue(TEXT("the clear pulse is periodic on its own period"), FMath::IsNearlyEqual(ASkidCourier::LaneCuePulse(ESkidLaneCue::ClearToFire, 0.1), ASkidCourier::LaneCuePulse(ESkidLaneCue::ClearToFire, 0.1 + ASkidCourier::DefaultClearToFirePulsePeriodSeconds), 1e-4f));
	TestTrue(TEXT("the pulse stays in [0,1]"), Locked >= 0.f && Locked <= 1.f && Clear >= 0.f && Clear <= 1.f);
	return true;
}

#endif
