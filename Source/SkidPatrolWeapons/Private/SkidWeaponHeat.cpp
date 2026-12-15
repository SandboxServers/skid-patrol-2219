// Skid Patrol 2219

#include "SkidWeaponHeat.h"

namespace
{
	// Float tolerances so that accumulated rounding never moves a shot or an unlock by one step.
	constexpr float CooldownReadyTolerance = 1e-4f;
	constexpr float OverheatTolerance = 1e-3f;
}

FSkidWeaponSpec FSkidWeaponSpec::Sanitized() const
{
	FSkidWeaponSpec Out = *this;
	Out.FireInterval = FMath::Max(0.f, FireInterval);
	Out.HeatPerShot = FMath::Max(0.f, HeatPerShot);
	Out.MaxHeat = FMath::Max(1.f, MaxHeat);
	Out.CoolPerSecond = FMath::Max(0.01f, CoolPerSecond);
	Out.RestartFraction = FMath::Clamp(RestartFraction, 0.f, 0.99f);
	Out.DamagePerHit = FMath::Max(0.f, DamagePerHit);
	Out.RangeCm = FMath::Max(0.f, RangeCm);
	return Out;
}

float FSkidWeaponSpec::GetRestartHeat() const
{
	const FSkidWeaponSpec Safe = Sanitized();
	return Safe.MaxHeat * Safe.RestartFraction;
}

bool FSkidWeaponHeat::TryFire(const FSkidWeaponSpec& Spec)
{
	if (bOverheated || Cooldown > 0.f)
	{
		return false;
	}
	Heat += Spec.HeatPerShot;
	Cooldown = Spec.FireInterval;
	if (Heat >= Spec.MaxHeat)
	{
		Heat = Spec.MaxHeat;
		bOverheated = true;
	}
	return true;
}

void FSkidWeaponHeat::Tick(const FSkidWeaponSpec& Spec, float DeltaSeconds)
{
	Cooldown = FMath::Max(0.f, Cooldown - DeltaSeconds);
	Heat = FMath::Max(0.f, Heat - Spec.CoolPerSecond * DeltaSeconds);
	if (bOverheated && Heat <= Spec.MaxHeat * Spec.RestartFraction)
	{
		bOverheated = false;
	}
}

FSkidWeaponStepResult FSkidWeaponHeat::Step(const FSkidWeaponSpec& InSpec, float StepSeconds, bool bFireHeld)
{
	const FSkidWeaponSpec Spec = InSpec.Sanitized();
	const float RestartHeat = Spec.GetRestartHeat();
	FSkidWeaponStepResult Result;
	const float Dt = FMath::Max(0.f, StepSeconds);

	// (1) Fire. A shot adds to the cooldown rather than resetting it, so the overshoot carries into the next step.
	if (bFireHeld && !bOverheated && Cooldown <= CooldownReadyTolerance)
	{
		Result.bFired = true;
		Heat += Spec.HeatPerShot;
		Cooldown += Spec.FireInterval;
		if (Heat >= Spec.MaxHeat - OverheatTolerance)
		{
			Heat = Spec.MaxHeat;
			bOverheated = true;
			Result.bOverheatedThisStep = true;
		}
	}

	// (2) Advance. The overshoot is capped at one step, so a late frame cannot bank more than one step of early fire.
	Cooldown = FMath::Max(Cooldown - Dt, -Dt);
	if (!bFireHeld || bOverheated)
	{
		// Nothing is banked while the trigger is up or the weapon is locked.
		Cooldown = FMath::Max(Cooldown, 0.f);
	}

	Heat = FMath::Max(0.f, Heat - Spec.CoolPerSecond * Dt);
	if (bOverheated && Heat <= RestartHeat + OverheatTolerance)
	{
		bOverheated = false;
		Result.bReadyThisStep = true;
	}
	return Result;
}

void FSkidWeaponHeat::Reset()
{
	Heat = 0.f;
	Cooldown = 0.f;
	bOverheated = false;
}

float FSkidWeaponHeat::GetReadyInSeconds(const FSkidWeaponSpec& InSpec) const
{
	const FSkidWeaponSpec Spec = InSpec.Sanitized();
	if (!bOverheated)
	{
		return 0.f;
	}
	return FMath::Max(0.f, (Heat - Spec.GetRestartHeat()) / Spec.CoolPerSecond);
}
