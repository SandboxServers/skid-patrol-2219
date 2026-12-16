// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/MovementComponent.h"
#include "SkidMovementModel.h"
#include "SkidFixedStepClock.h"
#include "SkidHoverMovementComponent.generated.h"

class UPrimitiveComponent;

/** Broadcast after each fixed step: the step length in seconds and its global step index. Shared by every system that runs on the step. */
DECLARE_MULTICAST_DELEGATE_TwoParams(FSkidFixedStepSignature, float /*StepSeconds*/, int64 /*StepIndex*/);

/**
 * Bridge between the world-free FSkidMovementModel and the sweep world.
 * Owns one FSkidMovementState and advances it on a fixed 1/120 s step. Each frame samples input once and
 * runs the whole steps that frame's time pays for. Moves UpdatedComponent with a swept, planar move.
 * Z is captured once and never changes. Walls are slid along, never entered.
 */
UCLASS(ClassGroup = (Skid), meta = (BlueprintSpawnableComponent))
class SKIDPATROLSKID_API USkidHoverMovementComponent : public UMovementComponent
{
	GENERATED_BODY()

public:
	USkidHoverMovementComponent();

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Skid")
	FSkidMovementParams Params;

	/** Sweep passes per step. Each pass resolves one surface, so corners and V-shapes need two or more. */
	UPROPERTY(EditAnywhere, Category = "Skid", meta = (ClampMin = "1", ClampMax = "8"))
	int32 MaxSlideIterations = 4;

	/** Centimetres kept between the hover sphere's bottom and the ground when Z is captured. */
	UPROPERTY(EditAnywhere, Category = "Skid")
	float MinGroundClearance = 5.f;

	/** Classic held input for the next steps. Throttle and Steer are clamped to -1..1. Sets the Classic scheme. */
	UFUNCTION(BlueprintCallable, Category = "Skid")
	void SetSkidInput(float Throttle, float Steer, bool bBoostDrift);

	/** Modern held input: world-space intent (clamped to magnitude 1) and boost. Sets the Modern scheme. Aim never comes here. */
	UFUNCTION(BlueprintCallable, Category = "Skid")
	void SetModernInput(FVector2D WorldIntent, bool bBoostDrift);

	/** Zeroes the held input. Keeps velocity, heading, position, the boost cap and the clock. Used by control switches. */
	UFUNCTION(BlueprintCallable, Category = "Skid")
	void ClearHeldInput();

	/** Zeroes velocity and held input. Keeps location, Z and heading. Restarts the clock. Never touches input bindings. */
	UFUNCTION(BlueprintCallable, Category = "Skid")
	void ResetInPlace();

	/**
	 * Moves the sim to a 2D pose and clears all motion: velocity, boost cap, held input, the clock and the
	 * presentation pose. Z stays on the hover plane. Used by ResetToTransform; RequestReset keeps using ResetInPlace.
	 */
	void ResetToPose(FVector2D LocationCm, float HeadingDeg);

	/** Sets the model velocity directly. For scripted launches and tests; the next step still applies normal physics. */
	UFUNCTION(BlueprintCallable, Category = "Skid")
	void SetSkidVelocity(FVector2D NewVelocity);

	/** Sets the model heading (0 = +X) and turns the root to match. For scripted launches and tests. */
	UFUNCTION(BlueprintCallable, Category = "Skid")
	void SetSkidHeadingDeg(float NewHeadingDeg);

	/**
	 * Adds a frame's time to the fixed-step clock and runs the whole steps it pays for, each with the held input.
	 * At most FSkidFixedStepClock::MaxStepsPerFrame steps; excess time is discarded with one warning.
	 * Returns the steps run. TickComponent calls this with DeltaTime.
	 */
	UFUNCTION(BlueprintCallable, Category = "Skid")
	int32 AdvanceFrame(float FrameSeconds);

	UFUNCTION(BlueprintPure, Category = "Skid")
	FVector2D GetSkidVelocity() const { return SkidState.Velocity; }

	UFUNCTION(BlueprintPure, Category = "Skid")
	float GetSpeed() const { return SkidState.Velocity.Size(); }

	UFUNCTION(BlueprintPure, Category = "Skid")
	float GetHeadingDeg() const { return SkidState.HeadingDeg; }

	UFUNCTION(BlueprintPure, Category = "Skid")
	float GetHoverZ() const { return HoverZ; }
	/** False until the hover plane is captured in BeginPlay. GetHoverZ is only meaningful after that. */
	bool IsHoverPlaneCaptured() const { return bHoverPlaneCaptured; }

	UFUNCTION(BlueprintPure, Category = "Skid")
	bool IsBoosting() const { return HeldInput.bBoostDrift; }

	/** The world-space Modern intent held for the next steps, already shaped and clamped. For tests and diagnostics. */
	UFUNCTION(BlueprintPure, Category = "Skid")
	FVector2D GetHeldMoveIntent() const { return HeldInput.MoveIntent; }

	/** Visible position: the last two sim states blended by the fraction of the next step already elapsed. */
	UFUNCTION(BlueprintPure, Category = "Skid")
	FVector GetPresentationLocation() const;

	/** Visible heading in degrees, blended on the shortest arc. */
	UFUNCTION(BlueprintPure, Category = "Skid")
	float GetPresentationHeadingDeg() const;

	/** The authoritative sim position, equal to the collision root after each step. */
	UFUNCTION(BlueprintPure, Category = "Skid")
	FVector GetSimLocation() const { return SimLocation; }

	/** Steps run by the last AdvanceFrame. */
	int32 GetLastFrameStepCount() const { return LastFrameStepCount; }

	const FSkidFixedStepClock& GetClock() const { return Clock; }

	/** Fires after each StepSkid inside AdvanceFrame. Systems that run on the step subscribe here, so there is one clock. */
	FSkidFixedStepSignature OnFixedStep;

	/** Takes Z from the current transform once, lifting it if the ground is too close. Runs from BeginPlay. */
	void CaptureHoverPlane();

	/** One full simulation step: model step, then sweeps with wall sliding. Tests may call this directly. */
	void StepSkid(float DeltaSeconds);

	/** Number of blocking hits in the last StepSkid. Diagnostics for tests and the HUD. */
	int32 GetLastStepHitCount() const { return LastHitCount; }

	/** Unit XY normals of the surfaces touched in the last StepSkid. */
	const TArray<FVector2D>& GetLastStepContactNormals() const { return LastContactNormals; }

	virtual void BeginPlay() override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

private:
	/** Projects V so it has no component into any recorded surface. Two passes handle corners; still-blocked means zero. */
	static FVector2D RemoveIntoSurfaceComponents(FVector2D V, const TArray<FVector2D>& Normals);

	/** Sets the previous and current sim pose to the root's pose, so the visible pose does not jump. */
	void SnapPresentationToSim();

	FSkidMovementState SkidState;
	FSkidMovementInput HeldInput;
	FSkidFixedStepClock Clock;
	FVector SimLocation = FVector::ZeroVector;
	FVector PrevSimLocation = FVector::ZeroVector;
	float SimHeadingDeg = 0.f;
	float PrevSimHeadingDeg = 0.f;
	int32 LastFrameStepCount = 0;
	float HoverZ = 0.f;
	bool bHoverPlaneCaptured = false;
	bool bWarnedFlatHit = false;
	int32 LastHitCount = 0;
	TArray<FVector2D> LastContactNormals;
};
