// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Delegates/Delegate.h"
#include "SkidDamageModel.h"
#include "SkidHullComponent.generated.h"

/**
 * The player skid's damage state. Wraps FSkidDamageModel so the skid can reach destroyed, and reports it once per life.
 */
UCLASS(ClassGroup = (Skid), meta = (BlueprintSpawnableComponent))
class SKIDPATROLSKID_API USkidHullComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	USkidHullComponent();

	/**
	 * Rebuilds the state from Spec when play starts. The constructor only sees the default Spec, so without this a
	 * Blueprint default or a per-instance Spec edit would leave State out of step with Spec.
	 */
	virtual void BeginPlay() override;

	/** Shield and armour tuning for this skid. Defaults to shield 100 and armour 100. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Damage")
	FSkidDamageSpec Spec;

	/** Set by the run component after an intercept's terminal transition. While set, damage is ignored. */
	UPROPERTY(BlueprintReadWrite, Category = "Damage")
	bool bInvulnerable = false;

	/** Does nothing once destroyed, or while bInvulnerable is set. */
	UFUNCTION(BlueprintCallable, Category = "Damage")
	FSkidDamageResult ApplyDamage(float Damage);

	/**
	 * Rebuilds the full damage state from Spec. Uses FSkidDamageModel::MakeInitialState.
	 * It must not use MakeNextMissionState: retry is a fresh start, and that function is reserved for linked sorties.
	 */
	UFUNCTION(BlueprintCallable, Category = "Damage")
	void ResetHull();

	/** Armour lost as 0..1 of the spec's max. Shield is not counted. */
	UFUNCTION(BlueprintPure, Category = "Damage")
	float GetArmourLostFraction() const;

	UFUNCTION(BlueprintPure, Category = "Damage")
	bool IsDestroyed() const { return State.bDestroyed; }

	const FSkidDamageState& GetState() const { return State; }

	/** Fires once per life, on the hit that takes armour to zero. */
	FSimpleMulticastDelegate OnHullDestroyedNative;

	/** Shield regeneration. Bound to the movement component's fixed step. */
	void StepFixed(float Dt);

private:
	FSkidDamageState State;
	bool bDestroyedBroadcast = false;
};
