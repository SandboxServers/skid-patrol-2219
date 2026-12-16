// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"
#include "Capture/SkidCaptureRequest.h"

/**
 * One frame of scripted input. Mirrors the fields of FSkidFrameInput (SkidPatrolPlayerController.h) that a
 * script can drive, scheme-neutral. The adapter fills the cursor, camera and device fields itself.
 */
struct SKIDPATROLCORE_API FSkidCaptureInputSnapshot
{
	/** -1..1. Throttle press minus reverse press. */
	float Throttle = 0.f;
	/** -1..1. Steer right press minus steer left press. */
	float Steer = 0.f;
	FVector2D Move = FVector2D::ZeroVector;
	FVector2D AimStick = FVector2D::ZeroVector;
	bool bBoost = false;
	bool bFire = false;
	/** True for exactly one snapshot after a reset action. */
	bool bResetEdge = false;
};

/**
 * Holds scripted inputs between frames. A press holds until its release, reset or release_all. Axis actions
 * hold their last value until changed. Deterministic: no time, no randomness.
 */
struct SKIDPATROLCORE_API FSkidCaptureInputState
{
	/** Applies one scripted input. */
	void Apply(const FSkidCaptureInput& Input);

	/** Clears every held input and axis with no reset edge. */
	void ReleaseAll();

	/**
	 * Returns the state for this frame and consumes the reset edge. Call it once per frame.
	 */
	FSkidCaptureInputSnapshot Snapshot();

private:
	float ThrottleValue = 0.f;
	float ReverseValue = 0.f;
	float SteerLeftValue = 0.f;
	float SteerRightValue = 0.f;
	bool bBoostHeld = false;
	bool bFireHeld = false;
	FVector2D MoveAxis = FVector2D::ZeroVector;
	FVector2D AimAxis = FVector2D::ZeroVector;
	bool bResetPending = false;
};
