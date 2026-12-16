// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"

/**
 * Constant-speed mover along a 2D polyline. Keeps flying straight past the path end along the last segment,
 * so an escaping courier keeps going. Pure: no world, no actors.
 */
struct SKIDPATROLMISSIONS_API FSkidCourierRouteFollower
{
	void Init(const TArray<FVector2D>& Path, float SpeedCmPerSec);

	/** Advances by Speed * Dt. Ignored once halted. Negative or NaN Dt does nothing. */
	void Step(float Dt);

	void Halt();

	FVector2D GetPosition() const;
	FVector2D GetHeading() const;
	float GetDistanceCm() const { return DistanceCm; }

	/** True when the segment [Prev, Cur] crosses the gate segment [A, B] once. Touching only at the end counts once; travel along the gate line does not. */
	static bool CrossedSegment(FVector2D Prev, FVector2D Cur, FVector2D A, FVector2D B);

private:
	TArray<FVector2D> Path;
	float SpeedCmPerSec = 0.f;
	float DistanceCm = 0.f;
	bool bHalted = false;
};
