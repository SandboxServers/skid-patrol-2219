// Skid Patrol 2219

#include "SkidWeaponHeat.h"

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
