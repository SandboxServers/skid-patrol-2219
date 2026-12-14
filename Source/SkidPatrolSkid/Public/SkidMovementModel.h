// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"
#include "SkidMovementModel.generated.h"

/** Tuning for one hoverskid. Units: cm, seconds, degrees. */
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
};

USTRUCT(BlueprintType)
struct SKIDPATROLSKID_API FSkidMovementInput
{
	GENERATED_BODY()

	/** -1 reverse .. 1 full thrust. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Skid")
	float Throttle = 0.f;
	/** -1 left .. 1 right. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Skid")
	float Steer = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Skid")
	bool bBoostDrift = false;
};

/** Pure, deterministic hoverskid physics on the ground plane. The pawn and its tests both use this. */
struct SKIDPATROLSKID_API FSkidMovementModel
{
	static FSkidMovementState Step(const FSkidMovementState& State, const FSkidMovementInput& Input, const FSkidMovementParams& Params, float DeltaSeconds);

	static FVector2D Forward(float HeadingDeg);
};
