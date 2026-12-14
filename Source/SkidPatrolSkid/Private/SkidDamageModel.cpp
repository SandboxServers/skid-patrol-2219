// Skid Patrol 2219

#include "SkidDamageModel.h"

FSkidDamageResult FSkidDamageState::ApplyDamage(const FSkidDamageSpec& /*Spec*/, float Damage)
{
	FSkidDamageResult Result;
	// !(Damage > 0) also rejects NaN, zero, -0, negatives and -infinity.
	if (bDestroyed || !(Damage > 0.f))
	{
		return Result;
	}

	Result.ShieldDamage = FMath::Min(Shield, Damage);
	Shield -= Result.ShieldDamage;

	// +infinity stays +infinity here, so it is lethal and never produces NaN.
	const float Rest = Damage - Result.ShieldDamage;
	Result.ArmourDamage = FMath::Min(Armour, Rest);
	Armour -= Result.ArmourDamage;

	SecondsSinceLastHit = 0.f;

	if (Armour <= 0.f)
	{
		Armour = 0.f;
		bDestroyed = true;
		Result.bDestroyedThisHit = true;
	}
	return Result;
}

void FSkidDamageState::Tick(const FSkidDamageSpec& Spec, float DeltaSeconds)
{
	if (bDestroyed || !FMath::IsFinite(DeltaSeconds) || DeltaSeconds <= 0.f)
	{
		return;
	}

	const float Delay = FMath::Max(0.f, Spec.ShieldRegenDelay);
	const float Prev = SecondsSinceLastHit;

	// Overlap of [Prev, Prev + dt] with [Delay, inf): independent of how time is split into ticks.
	const float RegenSeconds = FMath::Clamp(Prev + DeltaSeconds - Delay, 0.f, DeltaSeconds);
	SecondsSinceLastHit = FMath::Min(Prev + DeltaSeconds, RegenReadySeconds);

	if (RegenSeconds > 0.f && Shield < Spec.MaxShield)
	{
		Shield = FMath::Min(Spec.MaxShield, Shield + FMath::Max(0.f, Spec.ShieldRegenPerSecond) * RegenSeconds);
	}
}

namespace
{
	// Invariant: armour at zero means destroyed. Every factory result passes through here, so a
	// zero-armour spec or input yields a destroyed state with nothing left in shield or armour.
	void EnforceArmourInvariant(FSkidDamageState& State)
	{
		if (State.Armour <= 0.f)
		{
			State.Armour = 0.f;
			State.Shield = 0.f;
			State.bDestroyed = true;
		}
	}
}

FSkidDamageState FSkidDamageModel::MakeInitialState(const FSkidDamageSpec& Spec)
{
	FSkidDamageState State;
	State.Shield = FMath::Max(0.f, Spec.MaxShield);
	State.Armour = FMath::Max(0.f, Spec.MaxArmour);
	State.SecondsSinceLastHit = FSkidDamageState::RegenReadySeconds;
	State.bDestroyed = false;
	EnforceArmourInvariant(State);
	return State;
}

FSkidDamageState FSkidDamageModel::MakeNextMissionState(const FSkidDamageSpec& NextSpec, const FSkidDamageState& Prev)
{
	FSkidDamageState Next;
	if (Prev.bDestroyed)
	{
		// Never repairs for free; the mission runtime decides what death means.
		Next.Shield = 0.f;
		Next.Armour = 0.f;
		Next.SecondsSinceLastHit = Prev.SecondsSinceLastHit;
		Next.bDestroyed = true;
		return Next;
	}
	Next.Shield = FMath::Max(0.f, NextSpec.MaxShield);
	Next.Armour = FMath::Clamp(Prev.Armour, 0.f, FMath::Max(0.f, NextSpec.MaxArmour));
	Next.SecondsSinceLastHit = FSkidDamageState::RegenReadySeconds;
	Next.bDestroyed = false;
	EnforceArmourInvariant(Next);
	return Next;
}
