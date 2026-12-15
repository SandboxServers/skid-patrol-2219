// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"
#include "SkidWeaponHeat.generated.h"

/** Fire rate, heat and hit damage for one weapon. Overheating locks the weapon until it cools to the restart level. */
USTRUCT(BlueprintType)
struct SKIDPATROLWEAPONS_API FSkidWeaponSpec
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Weapon", meta = (ClampMin = "0"))
	float FireInterval = 0.12f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Weapon", meta = (ClampMin = "0"))
	float HeatPerShot = 8.f;
	/** Heat at which the weapon locks. Code clamps to at least 1, see Sanitized(). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Weapon", meta = (ClampMin = "1"))
	float MaxHeat = 100.f;
	/** Cooling per second. Code clamps to at least 0.01, so a lock always clears. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Weapon", meta = (ClampMin = "0.01"))
	float CoolPerSecond = 35.f;
	/** Fraction of MaxHeat the weapon must cool to after overheating. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Weapon", meta = (ClampMin = "0", ClampMax = "0.99"))
	float RestartFraction = 0.4f;
	/** Damage per accepted hit. Passed to the target's damage state; the weapon never touches shield or armour. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Weapon", meta = (ClampMin = "0"))
	float DamagePerHit = 8.f;
	/** Hitscan range along the aim direction, in cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Weapon", meta = (ClampMin = "0"))
	float RangeCm = 6000.f;

	/**
	 * A copy with every field clamped to a usable range. Editor clamps only reach the Details panel, so the weapon
	 * clamps again in code: MaxHeat 0 would overheat on every shot, and CoolPerSecond 0 would lock the gun for good.
	 */
	FSkidWeaponSpec Sanitized() const;

	/** Heat the weapon must cool to before it fires again after an overheat. */
	float GetRestartHeat() const;
};

/** What one fixed step did to the weapon. */
USTRUCT(BlueprintType)
struct SKIDPATROLWEAPONS_API FSkidWeaponStepResult
{
	GENERATED_BODY()

	/** A shot was accepted on this step. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Weapon")
	bool bFired = false;
	/** The shot on this step pushed heat to MaxHeat and locked the weapon. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Weapon")
	bool bOverheatedThisStep = false;
	/** The overheat lock cleared on this step. Only true on that step. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Weapon")
	bool bReadyThisStep = false;
};

USTRUCT(BlueprintType)
struct SKIDPATROLWEAPONS_API FSkidWeaponHeat
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Weapon")
	float Heat = 0.f;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Weapon")
	float Cooldown = 0.f;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Weapon")
	bool bOverheated = false;

	/**
	 * Frame-based API, kept for the original tests and non-gameplay callers. Gameplay must use Step, which runs on
	 * the shared fixed step so cadence does not depend on frame rate.
	 */
	bool TryFire(const FSkidWeaponSpec& Spec);

	/** Frame-based cooling, paired with TryFire. Gameplay must use Step. */
	void Tick(const FSkidWeaponSpec& Spec, float DeltaSeconds);

	/**
	 * One fixed step. Order: (1) fire if held and ready, then (2) advance cooldown and heat by StepSeconds and check
	 * for the overheat unlock. Cooldown carries its overshoot into the next step, capped at one step. A released
	 * trigger or an overheat lock clears any negative remainder, so no shots are banked.
	 */
	FSkidWeaponStepResult Step(const FSkidWeaponSpec& Spec, float StepSeconds, bool bFireHeld);

	/** Heat, cooldown and the overheat lock back to zero. */
	void Reset();

	/** Seconds until the overheat lock clears, rounded by the caller. Zero when not overheated. */
	float GetReadyInSeconds(const FSkidWeaponSpec& Spec) const;
};
