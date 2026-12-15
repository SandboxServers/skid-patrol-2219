// Skid Patrol 2219

#include "Misc/AutomationTest.h"
#include "SkidWeaponHeat.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidWeaponFireRate, "SkidPatrol.Weapons.Heat.FireRate", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidWeaponFireRate::RunTest(const FString& Parameters)
{
	const FSkidWeaponSpec Spec;
	FSkidWeaponHeat W;
	TestTrue(TEXT("first shot fires"), W.TryFire(Spec));
	TestFalse(TEXT("cannot fire again before the interval"), W.TryFire(Spec));
	W.Tick(Spec, Spec.FireInterval);
	TestTrue(TEXT("fires after the interval"), W.TryFire(Spec));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidWeaponOverheat, "SkidPatrol.Weapons.Heat.OverheatLocksUntilCool", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidWeaponOverheat::RunTest(const FString& Parameters)
{
	FSkidWeaponSpec Spec;
	Spec.FireInterval = 0.f;
	Spec.CoolPerSecond = 10.f;
	FSkidWeaponHeat W;
	int32 Shots = 0;
	while (W.TryFire(Spec) && Shots < 100)
	{
		++Shots;
	}
	TestEqual(TEXT("overheats after MaxHeat / HeatPerShot shots"), Shots, FMath::CeilToInt(Spec.MaxHeat / Spec.HeatPerShot));
	TestTrue(TEXT("overheated"), W.bOverheated);
	W.Tick(Spec, 1.f);
	TestFalse(TEXT("still locked while hot"), W.TryFire(Spec));
	W.Tick(Spec, 10.f);
	TestFalse(TEXT("unlocks once cooled to the restart level"), W.bOverheated);
	TestTrue(TEXT("fires again"), W.TryFire(Spec));
	return true;
}

#endif

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	const float HeatStepDt = 1.f / 120.f;

	/** Holds fire through Step until the first overheat. Returns the number of steps taken. */
	int32 HoldUntilOverheat(FSkidWeaponHeat& W, const FSkidWeaponSpec& Spec, int32& OverheatCount)
	{
		int32 Steps = 0;
		while (!W.bOverheated && Steps < 10000)
		{
			const FSkidWeaponStepResult R = W.Step(Spec, HeatStepDt, true);
			OverheatCount += R.bOverheatedThisStep ? 1 : 0;
			++Steps;
		}
		return Steps;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidWeaponStepOverheatLocks, "SkidPatrol.Weapons.Heat.StepOverheatLocks", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidWeaponStepOverheatLocks::RunTest(const FString& Parameters)
{
	const FSkidWeaponSpec Spec;
	FSkidWeaponHeat W;
	int32 OverheatCount = 0;
	HoldUntilOverheat(W, Spec, OverheatCount);
	TestEqual(TEXT("the overheat is reported on exactly one step"), OverheatCount, 1);
	TestTrue(TEXT("overheated"), W.bOverheated);
	// The overheat is judged before this step's cooling, so heat reads just under the maximum afterwards.
	TestTrue(TEXT("heat is at the maximum on the overheat step, less one step of cooling"), W.Heat > Spec.MaxHeat - Spec.CoolPerSecond * HeatStepDt - 1e-3f);

	const FSkidWeaponStepResult Locked = W.Step(Spec, HeatStepDt, true);
	TestFalse(TEXT("an overheated weapon does not fire"), Locked.bFired);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidWeaponStepLockHoldsUntilRestart, "SkidPatrol.Weapons.Heat.StepLockHoldsUntilRestart", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidWeaponStepLockHoldsUntilRestart::RunTest(const FString& Parameters)
{
	const FSkidWeaponSpec Spec;
	FSkidWeaponHeat W;
	int32 OverheatCount = 0;
	HoldUntilOverheat(W, Spec, OverheatCount);

	int32 ReadyCount = 0;
	int32 FiredWhileHot = 0;
	int32 Guard = 0;
	while (Guard++ < 10000)
	{
		const bool bHotBefore = W.Heat > Spec.GetRestartHeat();
		const FSkidWeaponStepResult R = W.Step(Spec, HeatStepDt, true);
		if (bHotBefore && R.bFired)
		{
			++FiredWhileHot;
		}
		ReadyCount += R.bReadyThisStep ? 1 : 0;
		if (R.bReadyThisStep)
		{
			TestTrue(TEXT("ready only once heat is at or below the restart level"), W.Heat <= Spec.GetRestartHeat() + 1e-3f);
			break;
		}
	}
	TestEqual(TEXT("no shot is accepted while heat is above the restart level"), FiredWhileHot, 0);
	TestEqual(TEXT("ready is reported on exactly one step"), ReadyCount, 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidWeaponStepUnlockFiresAgain, "SkidPatrol.Weapons.Heat.StepUnlockFiresAgain", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidWeaponStepUnlockFiresAgain::RunTest(const FString& Parameters)
{
	const FSkidWeaponSpec Spec;
	FSkidWeaponHeat W;
	int32 OverheatCount = 0;
	HoldUntilOverheat(W, Spec, OverheatCount);
	// Step until the lock clears.
	FSkidWeaponStepResult R;
	int32 Guard = 0;
	do
	{
		R = W.Step(Spec, HeatStepDt, true);
	} while (!R.bReadyThisStep && Guard++ < 10000);
	TestTrue(TEXT("the unlock step was reached"), R.bReadyThisStep);

	const FSkidWeaponStepResult Next = W.Step(Spec, HeatStepDt, true);
	TestTrue(TEXT("the first held step after unlock fires"), Next.bFired);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidWeaponStepCoolsHeldAndReleased, "SkidPatrol.Weapons.Heat.CoolsHeldAndReleased", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidWeaponStepCoolsHeldAndReleased::RunTest(const FString& Parameters)
{
	const FSkidWeaponSpec Spec;
	// Cooldown blocks firing, so the held case cools with the trigger down but no shot taken.
	FSkidWeaponHeat Held;
	Held.Heat = 50.f;
	Held.Cooldown = 1.f;
	Held.Step(Spec, HeatStepDt, true);
	TestEqual(TEXT("heat falls by 35 per second while held"), Held.Heat, 50.f - Spec.CoolPerSecond * HeatStepDt);

	FSkidWeaponHeat Released;
	Released.Heat = 50.f;
	Released.Step(Spec, HeatStepDt, false);
	TestEqual(TEXT("heat falls by 35 per second while released"), Released.Heat, 50.f - Spec.CoolPerSecond * HeatStepDt);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidWeaponStepResetClears, "SkidPatrol.Weapons.Heat.ResetClears", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidWeaponStepResetClears::RunTest(const FString& Parameters)
{
	const FSkidWeaponSpec Spec;
	FSkidWeaponHeat W;
	for (int32 I = 0; I < 10; ++I)
	{
		W.Step(Spec, HeatStepDt, true);
	}
	W.Reset();
	TestEqual(TEXT("heat cleared"), W.Heat, 0.f);
	TestEqual(TEXT("cooldown cleared"), W.Cooldown, 0.f);
	TestFalse(TEXT("not overheated"), W.bOverheated);
	TestTrue(TEXT("fires on the next held step"), W.Step(Spec, HeatStepDt, true).bFired);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidWeaponStepReadyInSeconds, "SkidPatrol.Weapons.Heat.ReadyInSeconds", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidWeaponStepReadyInSeconds::RunTest(const FString& Parameters)
{
	const FSkidWeaponSpec Spec;
	FSkidWeaponHeat Locked;
	Locked.Heat = 82.f;
	Locked.bOverheated = true;
	TestEqual(TEXT("(82 - 40) / 35 is 1.2 s while locked"), Locked.GetReadyInSeconds(Spec), 1.2f, 1e-3f);

	FSkidWeaponHeat Free;
	Free.Heat = 82.f;
	TestEqual(TEXT("zero when not locked"), Free.GetReadyInSeconds(Spec), 0.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidWeaponInvalidSpecClamped, "SkidPatrol.Weapons.Heat.InvalidSpecClamped", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidWeaponInvalidSpecClamped::RunTest(const FString& Parameters)
{
	FSkidWeaponSpec Spec;
	Spec.MaxHeat = 0.f;
	Spec.CoolPerSecond = 0.f;
	const FSkidWeaponSpec Safe = Spec.Sanitized();
	TestTrue(TEXT("MaxHeat is clamped to at least 1"), Safe.MaxHeat >= 1.f);
	TestTrue(TEXT("CoolPerSecond is clamped above zero"), Safe.CoolPerSecond > 0.f);

	// A zero MaxHeat must not overheat and unlock on the same step.
	FSkidWeaponHeat W;
	int32 SameStep = 0;
	for (int32 Step = 0; Step < 240; ++Step)
	{
		const FSkidWeaponStepResult Result = W.Step(Spec, 1.f / 120.f, true);
		if (Result.bOverheatedThisStep && Result.bReadyThisStep)
		{
			++SameStep;
		}
	}
	TestEqual(TEXT("no step both overheats and unlocks"), SameStep, 0);

	// A zero cooling rate must still report a ready time while locked, so the HUD has a reason to show.
	FSkidWeaponHeat Locked;
	Locked.Heat = 100.f;
	Locked.bOverheated = true;
	TestTrue(TEXT("a locked weapon reports a ready time"), Locked.GetReadyInSeconds(Spec) > 0.f);
	return true;
}

#endif
