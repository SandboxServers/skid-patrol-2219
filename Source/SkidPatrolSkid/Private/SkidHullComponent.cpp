// Skid Patrol 2219

#include "SkidHullComponent.h"

USkidHullComponent::USkidHullComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	State = FSkidDamageModel::MakeInitialState(Spec);
}

void USkidHullComponent::BeginPlay()
{
	Super::BeginPlay();
	// Apply the final Spec (a Blueprint default or a per-instance edit) to the starting state.
	ResetHull();
}

FSkidDamageResult USkidHullComponent::ApplyDamage(float Damage)
{
	if (bInvulnerable || State.bDestroyed)
	{
		return FSkidDamageResult();
	}

	const FSkidDamageResult Result = State.ApplyDamage(Spec, Damage);
	if (Result.bDestroyedThisHit && !bDestroyedBroadcast)
	{
		bDestroyedBroadcast = true;
		OnHullDestroyedNative.Broadcast();
	}
	return Result;
}

void USkidHullComponent::ResetHull()
{
	// Fresh life: a full state from the spec. Not MakeNextMissionState, which is reserved for linked sorties.
	State = FSkidDamageModel::MakeInitialState(Spec);
	bInvulnerable = false;
	bDestroyedBroadcast = false;
}

float USkidHullComponent::GetArmourLostFraction() const
{
	if (Spec.MaxArmour <= 0.f)
	{
		return 1.f;
	}
	return FMath::Clamp((Spec.MaxArmour - State.Armour) / Spec.MaxArmour, 0.f, 1.f);
}

void USkidHullComponent::StepFixed(float Dt)
{
	State.Tick(Spec, Dt);
}
