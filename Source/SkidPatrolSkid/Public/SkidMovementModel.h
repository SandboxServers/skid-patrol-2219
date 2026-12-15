// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"
#include "SkidPatrolSettings.h"
#include "SkidMovementModel.generated.h"

/** Tuning for one hoverskid. Units: cm, seconds, degrees. Both control schemes read the same struct. */
USTRUCT(BlueprintType)
struct SKIDPATROLSKID_API FSkidMovementParams
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Skid")
	float Thrust = 3000.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Skid")
	float MaxSpeed = 2400.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Skid")
	float TurnRateDeg = 220.f;
	/** Exponential drag per second when coasting. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Skid")
	float Drag = 1.2f;
	/** How fast sideways slide is killed. High = planted; low = drifting. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Skid")
	float Grip = 6.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Skid")
	float DriftGrip = 0.6f;
	/** Boost-drift multiplies thrust and top speed while holding the drift. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Skid")
	float BoostMultiplier = 1.5f;
	/** Seconds for the boosted speed cap to fall back to MaxSpeed after boost is released. 0 is abrupt (shipped). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Skid", meta = (ClampMin = "0"))
	float BoostBleedSeconds = 0.f;
};

USTRUCT(BlueprintType)
struct SKIDPATROLSKID_API FSkidMovementState
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Skid")
	FVector2D Velocity = FVector2D::ZeroVector;
	/** Yaw in degrees; 0 faces +X. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Skid")
	float HeadingDeg = 0.f;
	/** Current speed cap, used for boost bleed. 0 means not yet initialised; the first step sets it to the target cap. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Skid")
	float SpeedCap = 0.f;
};

USTRUCT(BlueprintType)
struct SKIDPATROLSKID_API FSkidMovementInput
{
	GENERATED_BODY()

	/** Classic: -1 reverse .. 1 full thrust. Ignored by Modern. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Skid")
	float Throttle = 0.f;
	/** Classic: -1 left .. 1 right. Ignored by Modern. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Skid")
	float Steer = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Skid")
	bool bBoostDrift = false;
	/** Which meaning Throttle/Steer or MoveIntent has. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Skid")
	ESkidControlScheme Scheme = ESkidControlScheme::Classic;
	/** Modern: world-space movement intent, magnitude 0..1. Aim never enters this. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Skid")
	FVector2D MoveIntent = FVector2D::ZeroVector;
};

/** Pure, deterministic hoverskid physics on the ground plane. The pawn and its tests both use this. */
struct SKIDPATROLSKID_API FSkidMovementModel
{
	static FSkidMovementState Step(const FSkidMovementState& State, const FSkidMovementInput& Input, const FSkidMovementParams& Params, float DeltaSeconds);

	static FVector2D Forward(float HeadingDeg);

	/** Turns FromDeg toward ToDeg by at most MaxDeltaDeg, along the shorter arc. Never overshoots. */
	static float TurnToward(float FromDeg, float ToDeg, float MaxDeltaDeg);
};
