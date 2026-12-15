// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"

/** Pure Modern-scheme input shaping and aim geometry. No world, no engine input, no traces. */
struct SKIDPATROLSKID_API FSkidModernControls
{
	static constexpr float StickDeadZone = 0.25f;

	/** Radial dead zone, rescaled so just outside the zone is near 0 and full deflection is 1. Direction is kept. */
	static FVector2D ShapeMoveIntent(FVector2D Raw, float DeadZone = StickDeadZone);

	/** Maps camera-space intent (+X right, +Y forward on screen) to world XY using the camera yaw. Yaw 0: W is +X. */
	static FVector2D CameraToWorld(FVector2D CameraIntent, float CameraYawDeg);

	/**
	 * Intersects a ray with the horizontal hover plane at HoverZ. Returns false when the ray is parallel to the plane
	 * or the hit is behind the origin. Geometry under the cursor never enters: the plane is the only surface.
	 */
	static bool IntersectHoverPlane(const FVector& RayOrigin, const FVector& RayDir, float HoverZ, FVector2D& OutPoint);
};

/** Where the Modern aim points. Held when there is no valid input. Aim only drives the reticle; it never feeds movement. */
struct SKIDPATROLSKID_API FSkidAimState
{
	FVector2D AimDirection = FVector2D(1.f, 0.f);
	FVector2D AimPoint = FVector2D::ZeroVector;
	bool bHasAim = false;

	/** Cursor ray at the hover plane. Holds the last aim on a miss or when the point is within 1 cm of the skid. */
	void UpdateFromCursor(bool bRayValid, const FVector& Origin, const FVector& Dir, float HoverZ, FVector2D SkidXY);

	/** Right stick. Inside the dead zone it holds the last aim. */
	void UpdateFromStick(FVector2D Raw, FVector2D SkidXY, float ReticleRangeCm = 800.f);

	/** Marks that the aim is held until fresh input arrives. Used by control switches. */
	void Hold() {}
};
