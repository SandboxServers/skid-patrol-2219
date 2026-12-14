// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"
#include "SkidDamageModel.generated.h"

/** Shield and armour tuning for one skid class. Each class is a separate instance held in data; no per-class branches in code. */
USTRUCT(BlueprintType)
struct SKIDPATROLSKID_API FSkidDamageSpec
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Damage", meta = (ClampMin = "0"))
	float MaxShield = 100.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Damage", meta = (ClampMin = "0"))
	float MaxArmour = 100.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Damage", meta = (ClampMin = "0"))
	float ShieldRegenPerSecond = 20.f;
	/** Seconds since the last accepted hit before shields start to regenerate. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Damage", meta = (ClampMin = "0"))
	float ShieldRegenDelay = 4.f;
};

/** What one ApplyDamage call did. Amounts are what was actually removed; overkill is discarded. */
USTRUCT(BlueprintType)
struct SKIDPATROLSKID_API FSkidDamageResult
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Damage")
	float ShieldDamage = 0.f;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Damage")
	float ArmourDamage = 0.f;
	/** True on exactly one call over a skid's life: the hit that takes armour to 0. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Damage")
	bool bDestroyedThisHit = false;
};

/** Live shield and armour for one skid. Build it with FSkidDamageModel::MakeInitialState; a default-constructed state is empty (0/0). */
USTRUCT(BlueprintType)
struct SKIDPATROLSKID_API FSkidDamageState
{
	GENERATED_BODY()

	/** "Not hit yet": regen-ready, no delay to wait out. Tick saturates here and never overflows. */
	static constexpr float RegenReadySeconds = TNumericLimits<float>::Max();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Damage")
	float Shield = 0.f;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Damage")
	float Armour = 0.f;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Damage")
	float SecondsSinceLastHit = RegenReadySeconds;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Damage")
	bool bDestroyed = false;

	/** Shield absorbs first, overflow carries into armour. Zero, negative and NaN damage and hits on a destroyed skid change nothing. */
	FSkidDamageResult ApplyDamage(const FSkidDamageSpec& Spec, float Damage);

	/** Regenerates shield for the part of the tick past the regen delay. Never touches armour. */
	void Tick(const FSkidDamageSpec& Spec, float DeltaSeconds);
};

/** Pure constructors for damage states. No globals; deterministic. */
struct SKIDPATROLSKID_API FSkidDamageModel
{
	/**
	 * Full shield, full armour, regen-ready. A spec with no armour (MaxArmour <= 0) starts destroyed,
	 * so armour at zero always means destroyed.
	 */
	static FSkidDamageState MakeInitialState(const FSkidDamageSpec& Spec);

	/**
	 * Starting state for the next linked mission: armour carries over (clamped to the next spec's maximum),
	 * shield starts full, timer reset. A destroyed input stays destroyed with nothing repaired.
	 * Armour that clamps to zero under the next spec also starts destroyed.
	 */
	static FSkidDamageState MakeNextMissionState(const FSkidDamageSpec& NextSpec, const FSkidDamageState& Prev);
};
