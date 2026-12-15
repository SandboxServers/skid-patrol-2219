// Skid Patrol 2219

#include "SkidPracticeDroneModel.h"

namespace
{
	constexpr float WreckTimeTolerance = 1e-4f;
}

FSkidDamageSpec FSkidPracticeDroneModel::DefaultSpec()
{
	FSkidDamageSpec Spec;
	Spec.MaxShield = 120.f;
	Spec.MaxArmour = 120.f;
	Spec.ShieldRegenPerSecond = 20.f;
	Spec.ShieldRegenDelay = 4.f;
	return Spec;
}

void FSkidPracticeDroneModel::Init(const FSkidDamageSpec& NewSpec)
{
	Spec = NewSpec;
	Reset();
}

void FSkidPracticeDroneModel::Reset()
{
	Damage = FSkidDamageModel::MakeInitialState(Spec);
	WreckSecondsRemaining = 0.f;
	bCompletionArmed = true;
}

TOptional<ESkidCombatFeedback> FSkidPracticeDroneModel::ApplyHit(float InDamage)
{
	if (Damage.bDestroyed)
	{
		// The wreck takes no damage and raises nothing.
		return TOptional<ESkidCombatFeedback>();
	}

	const FSkidDamageResult Result = Damage.ApplyDamage(Spec, InDamage);
	if (Result.bDestroyedThisHit && bCompletionArmed)
	{
		bCompletionArmed = false;
		WreckSecondsRemaining = WreckSeconds;
		return ESkidCombatFeedback::Destroyed;
	}
	if (Result.ArmourDamage > 0.f)
	{
		return ESkidCombatFeedback::ArmourHit;
	}
	if (Result.ShieldDamage > 0.f)
	{
		return ESkidCombatFeedback::ShieldHit;
	}
	return TOptional<ESkidCombatFeedback>();
}

void FSkidPracticeDroneModel::Step(float DeltaSeconds)
{
	Damage.Tick(Spec, DeltaSeconds);
	if (WreckSecondsRemaining > 0.f)
	{
		WreckSecondsRemaining = FMath::Max(0.f, WreckSecondsRemaining - DeltaSeconds);
		if (WreckSecondsRemaining < WreckTimeTolerance)
		{
			WreckSecondsRemaining = 0.f;
		}
	}
}
