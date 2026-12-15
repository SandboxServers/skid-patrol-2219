// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/MovementComponent.h"
#include "SkidMovementModel.h"
#include "SkidHoverMovementComponent.generated.h"

class UPrimitiveComponent;

/**
 * Bridge between the world-free FSkidMovementModel and the sweep world.
 * Owns one FSkidMovementState, steps the model each tick and moves UpdatedComponent with a
 * swept, planar move. Z is captured once and never changes. Walls are slid along, never entered.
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

	/** Held input for the next step. Throttle and Steer are clamped to -1..1. */
	UFUNCTION(BlueprintCallable, Category = "Skid")
	void SetSkidInput(float Throttle, float Steer, bool bBoostDrift);

	/** Zeroes velocity and held input. Keeps location, Z and heading. Never touches lifetime or input bindings. */
	UFUNCTION(BlueprintCallable, Category = "Skid")
	void ResetInPlace();

	/** Sets the model velocity directly. For scripted launches and tests; the next step still applies normal physics. */
	UFUNCTION(BlueprintCallable, Category = "Skid")
	void SetSkidVelocity(FVector2D NewVelocity);

	/** Sets the model heading (0 = +X) and turns the root to match. For scripted launches and tests. */
	UFUNCTION(BlueprintCallable, Category = "Skid")
	void SetSkidHeadingDeg(float NewHeadingDeg);

	UFUNCTION(BlueprintPure, Category = "Skid")
	FVector2D GetSkidVelocity() const { return SkidState.Velocity; }

	UFUNCTION(BlueprintPure, Category = "Skid")
	float GetSpeed() const { return SkidState.Velocity.Size(); }

	UFUNCTION(BlueprintPure, Category = "Skid")
	float GetHeadingDeg() const { return SkidState.HeadingDeg; }

	UFUNCTION(BlueprintPure, Category = "Skid")
	float GetHoverZ() const { return HoverZ; }

	UFUNCTION(BlueprintPure, Category = "Skid")
	bool IsBoosting() const { return HeldInput.bBoostDrift; }

	/** Takes Z from the current transform once, lifting it if the ground is too close. Runs from BeginPlay. */
	void CaptureHoverPlane();

	/** One full simulation step: model step, then sweeps with wall sliding. Tests call this with a fixed delta. */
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

	FSkidMovementState SkidState;
	FSkidMovementInput HeldInput;
	float HoverZ = 0.f;
	bool bHoverPlaneCaptured = false;
	bool bWarnedFlatHit = false;
	int32 LastHitCount = 0;
	TArray<FVector2D> LastContactNormals;
};
