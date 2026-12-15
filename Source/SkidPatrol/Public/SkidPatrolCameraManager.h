// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"
#include "Camera/PlayerCameraManager.h"
#include "SkidPatrolCameraManager.generated.h"

DECLARE_LOG_CATEGORY_EXTERN(LogSkidCamera, Log, All);

/** Near top-down camera: looks down at the view target, tilted 10-15 degrees off vertical. */
UCLASS()
class SKIDPATROL_API ASkidPatrolCameraManager : public APlayerCameraManager
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera")
	float Height = 2600.f;

	/** Camera pose for a target, given tilt in degrees from vertical (clamped to 10-15). */
	static FMinimalViewInfo ComputeView(const FVector& TargetLocation, float TiltDegrees, float Height, float FOV);

	/** Pure: the XY lead of the camera target for a velocity, in cm. Length is capped at MaxCm. */
	static FVector2D ComputeLookAheadOffset(const FVector2D& Velocity, float LeadSeconds, float MaxCm);

	/** Pure: moves Current toward Target by an exponential step of time constant SmoothSeconds over Dt seconds. */
	static FVector2D SmoothOffset(const FVector2D& Current, const FVector2D& Target, float SmoothSeconds, float Dt);

	/**
	 * Pure: XY distance on the ground plane (at GroundZ) from Target to where the top edge of the view meets it.
	 * Pass the skid's location as Target, not the (possibly led) camera target, so look-ahead shows as extra reach.
	 * Returns -1 when the top edge does not reach the ground (the view is level or upward) or Aspect is not positive.
	 */
	static float TopOfScreenGroundDistance(const FMinimalViewInfo& View, float Aspect, const FVector& Target, float GroundZ);

	/** Logs the last computed top-of-screen distance and the look-ahead arm. Bound to skid.Camera.LogTopDistance. */
	void LogTopDistance() const;
	static void LogTopDistanceNow();

protected:
	virtual void UpdateViewTarget(FTViewTarget& OutVT, float DeltaTime) override;

private:
	float ViewportAspect() const;

	/** Smoothed XY lead, kept between frames. Decays to zero when look-ahead is off. */
	FVector2D LookAheadOffset = FVector2D::ZeroVector;
	float LastAspect = 0.f;
	float LastTopGroundCm = -1.f;
	float LastSpeedCm = 0.f;
	bool bLastLookAheadOn = false;
};
