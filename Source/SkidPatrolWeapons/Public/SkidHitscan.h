// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"

/** Pure hitscan geometry on the hover plane. No world access; the trace itself lives in the game module. */
struct SKIDPATROLWEAPONS_API FSkidHitscan
{
	/** Unit XY aim. A zero or non-finite aim returns Fallback (normalized), so it never produces NaN. */
	static FVector2D AimOnHoverPlane(FVector2D Aim, FVector2D Fallback = FVector2D(1.f, 0.f));

	/** Segment from Origin along the aim, RangeCm long, at the origin's Z. */
	static void ShotSegment(FVector Origin, FVector2D Aim, float RangeCm, FVector& OutStart, FVector& OutEnd);
};
