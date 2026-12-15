// Skid Patrol 2219

#include "Misc/AutomationTest.h"
#include "SkidFixedStepClock.h"
#include "SkidHitscan.h"
#include "SkidWeaponHeat.h"
#include "SkidWeaponTrigger.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	/** One held-fire run: which global steps fired, and the first overheat step. */
	struct FHoldRun
	{
		TArray<int64> ShotSteps;
		/** Frame index (0-based) each shot fell in. */
		TArray<int32> ShotFrames;
		int64 OverheatStep = -1;
		int64 StepsRun = 0;
	};

	/**
	 * Holds fire through the shared clock. Each frame: sample the trigger, advance the clock by FrameSeconds, then run
	 * each whole step with the sampled intent. FrameSeconds sequence is supplied so hitches can be inserted.
	 */
	FHoldRun RunHold(const TArray<double>& FrameSeconds, bool bHeld = true, FSkidWeaponSpec Spec = FSkidWeaponSpec())
	{
		FHoldRun Run;
		FSkidFixedStepClock Clock;
		FSkidWeaponTrigger Trigger;
		FSkidWeaponHeat Heat;
		int32 FrameIndex = 0;
		for (const double Frame : FrameSeconds)
		{
			Trigger.SetHeld(bHeld);
			bool bFirst = true;
			const int32 Steps = Clock.Advance(Frame);
			for (int32 I = 0; I < Steps; ++I)
			{
				const int64 StepIndex = Clock.GetTotalSteps() - Steps + I;
				const FSkidWeaponStepResult R = Heat.Step(Spec, static_cast<float>(FSkidFixedStepClock::StepSeconds), Trigger.ConsumeForStep(bFirst));
				bFirst = false;
				if (R.bFired)
				{
					Run.ShotSteps.Add(StepIndex);
					Run.ShotFrames.Add(FrameIndex);
				}
				if (R.bOverheatedThisStep && Run.OverheatStep < 0)
				{
					Run.OverheatStep = StepIndex;
				}
			}
			Run.StepsRun += Steps;
			++FrameIndex;
		}
		return Run;
	}

	/** Ten seconds of held fire at a frame rate, as integer frame counts. */
	TArray<double> FramesFor(int32 Fps, double Seconds = 10.0)
	{
		TArray<double> Frames;
		const int32 Count = FMath::RoundToInt(Seconds * Fps);
		Frames.Init(1.0 / Fps, Count);
		return Frames;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidWeaponCadenceFrameRateInvariant, "SkidPatrol.Weapons.Cadence.FrameRateInvariant", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidWeaponCadenceFrameRateInvariant::RunTest(const FString& Parameters)
{
	const FHoldRun R30 = RunHold(FramesFor(30));
	const FHoldRun R60 = RunHold(FramesFor(60));
	const FHoldRun R120 = RunHold(FramesFor(120));
	const FHoldRun R144 = RunHold(FramesFor(144));

	TestEqual(TEXT("30 FPS and 60 FPS shot step indices match"), R30.ShotSteps, R60.ShotSteps);
	TestEqual(TEXT("60 FPS and 120 FPS shot step indices match"), R60.ShotSteps, R120.ShotSteps);
	TestEqual(TEXT("120 FPS and 144 FPS shot step indices match"), R120.ShotSteps, R144.ShotSteps);
	TestEqual(TEXT("ten seconds is 1200 steps at every rate"), R144.StepsRun, static_cast<int64>(1200));
	TestEqual(TEXT("accepted shots in 10 s"), R120.ShotSteps.Num(), 56);
	TestEqual(TEXT("first overheat is on shot 26"), R120.ShotSteps.IsValidIndex(25) ? R120.ShotSteps[25] : -1, R120.OverheatStep);

	const double OverheatSeconds = static_cast<double>(R120.OverheatStep) * FSkidFixedStepClock::StepSeconds;
	TestTrue(TEXT("first overheat within one step of 3.00 s"), FMath::Abs(OverheatSeconds - 3.0) <= FSkidFixedStepClock::StepSeconds + 1e-9);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidWeaponCadenceShotSpacing, "SkidPatrol.Weapons.Cadence.ShotSpacing", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidWeaponCadenceShotSpacing::RunTest(const FString& Parameters)
{
	const FHoldRun Run = RunHold(FramesFor(120));
	bool bGapsOk = true;
	int64 Worst = 0;
	const int32 Unlocked = FMath::Min(Run.ShotSteps.Num(), 26);
	for (int32 I = 1; I < Unlocked; ++I)
	{
		const int64 Gap = Run.ShotSteps[I] - Run.ShotSteps[I - 1];
		bGapsOk &= (Gap == 14 || Gap == 15);
		Worst = FMath::Max(Worst, Gap);
	}
	TestTrue(TEXT("gaps before the first overheat are 14 or 15 steps"), bGapsOk);
	const double AverageSeconds = static_cast<double>(Run.ShotSteps[25] - Run.ShotSteps[0]) / 25.0 * FSkidFixedStepClock::StepSeconds;
	TestTrue(TEXT("average interval is 0.12 s within one step"), FMath::Abs(AverageSeconds - 0.12) <= FSkidFixedStepClock::StepSeconds);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidWeaponCadenceHitch100ms, "SkidPatrol.Weapons.Cadence.Hitch100ms", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidWeaponCadenceHitch100ms::RunTest(const FString& Parameters)
{
	const FHoldRun Plain = RunHold(FramesFor(60));

	// Replace six 60 FPS frames (0.1 s) with one 100 ms frame in the middle of the hold: same elapsed time.
	TArray<double> Hitched = FramesFor(60);
	const int32 Middle = Hitched.Num() / 2;
	Hitched.RemoveAt(Middle, 6, EAllowShrinking::No);
	Hitched.Insert(0.1, Middle);
	const FHoldRun WithHitch = RunHold(Hitched);

	TestEqual(TEXT("a 100 ms hitch gives the same shots"), WithHitch.ShotSteps, Plain.ShotSteps);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidWeaponCadenceHitch1sBounded, "SkidPatrol.Weapons.Cadence.Hitch1sBounded", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidWeaponCadenceHitch1sBounded::RunTest(const FString& Parameters)
{
	FSkidFixedStepClock Clock;
	const int32 Hitch = Clock.Advance(1.0);
	TestEqual(TEXT("a 1 s frame runs at most 30 steps"), Hitch, FSkidFixedStepClock::MaxStepsPerFrame);
	TestTrue(TEXT("the excess is reported as clamped"), Clock.WasClampedLastFrame());

	const int32 Next = Clock.Advance(1.0 / 60.0);
	TestTrue(TEXT("the next normal frame runs at most 2 steps"), Next <= 2);
	TestFalse(TEXT("the next frame is not clamped"), Clock.WasClampedLastFrame());

	// The weapon after a hitch fires no more shots than its step count allows.
	FSkidWeaponSpec Spec;
	FSkidWeaponHeat Heat;
	FSkidWeaponTrigger Trigger;
	Trigger.SetHeld(true);
	int32 Fired = 0;
	int32 Ran = 0;
	bool bFirst = true;
	for (int32 I = 0; I < Hitch; ++I)
	{
		Fired += Heat.Step(Spec, static_cast<float>(FSkidFixedStepClock::StepSeconds), Trigger.ConsumeForStep(bFirst)).bFired ? 1 : 0;
		bFirst = false;
		++Ran;
	}
	TestEqual(TEXT("the hitch runs 30 steps"), Ran, 30);
	TestTrue(TEXT("shots during the hitch do not exceed steps"), Fired <= Ran);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidWeaponCadenceCarryNoLostShot, "SkidPatrol.Weapons.Cadence.CarryNoLostShot", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidWeaponCadenceCarryNoLostShot::RunTest(const FString& Parameters)
{
	FSkidFixedStepClock Clock;
	const int32 A = Clock.Advance(0.007);
	const int32 B = Clock.Advance(0.010);
	TestEqual(TEXT("7 ms gives no step"), A, 0);
	TestEqual(TEXT("the 7 ms remainder carries into the 10 ms frame: 17 ms is 2 steps"), B, 2);

	// At 30 FPS the frame is four steps, so the shots fall on frames with gaps of 3 or 4, and total drift is zero.
	const FHoldRun Run30 = RunHold(FramesFor(30));
	const FHoldRun Run120 = RunHold(FramesFor(120));
	TestEqual(TEXT("no shot lost at 30 FPS relative to the 120 Hz reference"), Run30.ShotSteps, Run120.ShotSteps);

	// Only the unlocked shots before the first overheat follow the 0.12 s interval. After the lock, cooling sets the pace.
	bool bGapsOk = true;
	const int32 Unlocked = FMath::Min(Run30.ShotFrames.Num(), 26);
	for (int32 I = 1; I < Unlocked; ++I)
	{
		const int32 FrameGap = Run30.ShotFrames[I] - Run30.ShotFrames[I - 1];
		bGapsOk &= (FrameGap == 3 || FrameGap == 4);
	}
	TestTrue(TEXT("shots at 30 FPS fall every 3 or 4 frames"), bGapsOk);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidWeaponCadenceOvershootCapped, "SkidPatrol.Weapons.Cadence.OvershootCappedOneStep", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidWeaponCadenceOvershootCapped::RunTest(const FString& Parameters)
{
	const FSkidWeaponSpec Spec;
	const float Dt = static_cast<float>(FSkidFixedStepClock::StepSeconds);
	FSkidWeaponHeat Heat;
	bool bNeverBelowCap = true;
	for (int32 I = 0; I < 1000; ++I)
	{
		Heat.Step(Spec, Dt, true);
		bNeverBelowCap &= Heat.Cooldown >= -Dt - 1e-5f;
	}
	TestTrue(TEXT("cooldown never goes below minus one step while held"), bNeverBelowCap);

	// Release, then press: no banked shots, so the press fires only once the cooldown is ready.
	FSkidWeaponHeat Released;
	Released.Cooldown = -Dt;
	Released.Step(Spec, Dt, false);
	TestEqual(TEXT("release clears the banked remainder"), Released.Cooldown, 0.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidWeaponCadenceTapShorterThanFrame, "SkidPatrol.Weapons.Cadence.TapShorterThanFrame", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidWeaponCadenceTapShorterThanFrame::RunTest(const FString& Parameters)
{
	const FSkidWeaponSpec Spec;
	FSkidWeaponTrigger Trigger;
	FSkidWeaponHeat Heat;
	FSkidFixedStepClock Clock;

	// A tap while the weapon is ready fires once, on the first step of the frame, though the button is already up.
	Trigger.SetHeld(false);
	Trigger.LatchTap();
	int32 Fired = 0;
	bool bFirst = true;
	const int32 Steps = Clock.Advance(1.0 / 60.0);
	for (int32 I = 0; I < Steps; ++I)
	{
		Fired += Heat.Step(Spec, static_cast<float>(FSkidFixedStepClock::StepSeconds), Trigger.ConsumeForStep(bFirst)).bFired ? 1 : 0;
		bFirst = false;
	}
	TestEqual(TEXT("a tap on a ready weapon fires once"), Fired, 1);

	// A tap while the weapon is cooling does not fire, and the latch is cleared rather than banked.
	Trigger.LatchTap();
	int32 FiredAgain = 0;
	bFirst = true;
	const int32 Steps2 = Clock.Advance(1.0 / 60.0);
	for (int32 I = 0; I < Steps2; ++I)
	{
		FiredAgain += Heat.Step(Spec, static_cast<float>(FSkidFixedStepClock::StepSeconds), Trigger.ConsumeForStep(bFirst)).bFired ? 1 : 0;
		bFirst = false;
	}
	TestEqual(TEXT("a tap while not ready does not fire"), FiredAgain, 0);
	TestFalse(TEXT("the latch clears after the first step"), Trigger.ConsumeForStep(true));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidWeaponHitscanSegment, "SkidPatrol.Weapons.Hitscan.SegmentOnHoverPlane", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidWeaponHitscanSegment::RunTest(const FString& Parameters)
{
	const FVector Origin(100.f, -50.f, 200.f);
	FVector Start;
	FVector End;
	FSkidHitscan::ShotSegment(Origin, FVector2D(0.f, 3.f), 6000.f, Start, End);
	TestEqual(TEXT("segment starts at the origin"), Start, Origin);
	TestEqual(TEXT("segment keeps the hover Z"), End.Z, Origin.Z);
	TestEqual(TEXT("segment is 6000 cm along the normalized aim"), FVector2D(End.X - Origin.X, End.Y - Origin.Y).Size(), 6000.0);
	TestEqual(TEXT("segment points along +Y"), (End.Y - Origin.Y) > 0.f, true);

	const FVector2D Zero = FSkidHitscan::AimOnHoverPlane(FVector2D::ZeroVector);
	TestFalse(TEXT("a zero aim does not produce NaN"), Zero.ContainsNaN());
	TestEqual(TEXT("a zero aim falls back to the fallback direction"), Zero, FVector2D(1.f, 0.f));
	return true;
}

#endif
