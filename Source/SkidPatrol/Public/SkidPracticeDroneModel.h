// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"
#include "SkidDamageModel.h"
#include "SkidCombatFeedback.h"
#include "SkidPracticeDroneModel.generated.h"

/**
 * The practice drone's gameplay state, with no world. Damage goes through FSkidDamageState::ApplyDamage only.
 * A hit maps to one feedback event; the killing hit maps to Destroyed and disarms the completion event.
 */
USTRUCT(BlueprintType)
struct SKIDPATROL_API FSkidPracticeDroneModel
{
	GENERATED_BODY()

	/** Seconds the wreck stays after the kill before it disappears. */
	static constexpr float WreckSeconds = 1.f;

	/** 120 shield, 120 armour, 20 shield per second after a 4 s quiet interval. */
	static FSkidDamageSpec DefaultSpec();

	FSkidPracticeDroneModel() { Init(DefaultSpec()); }

	/** Sets the damage spec and starts a fresh life. */
	void Init(const FSkidDamageSpec& NewSpec);

	/**
	 * Routes one hit. Returns ShieldHit, ArmourHit or Destroyed, or nothing: a hit on the wreck does nothing.
	 * Destroyed is returned once per life.
	 */
	TOptional<ESkidCombatFeedback> ApplyHit(float Damage);

	/** Shield regen and the wreck timer, on the fixed step. */
	void Step(float DeltaSeconds);

	/** Fresh life: full shield and armour, not destroyed, completion event re-armed. */
	void Reset();

	bool IsDestroyed() const { return Damage.bDestroyed; }
	/** True from the kill until the wreck timer runs out. */
	bool IsWreckVisible() const { return Damage.bDestroyed && WreckSecondsRemaining > 0.f; }

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Drone")
	FSkidDamageSpec Spec;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Drone")
	FSkidDamageState Damage;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Drone")
	float WreckSecondsRemaining = 0.f;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Drone")
	bool bCompletionArmed = true;
};
