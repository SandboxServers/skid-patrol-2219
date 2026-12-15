// Skid Patrol 2219

#include "SkidHitscan.h"

FVector2D FSkidHitscan::AimOnHoverPlane(FVector2D Aim, FVector2D Fallback)
{
	if (Aim.ContainsNaN() || !FMath::IsFinite(Aim.X) || !FMath::IsFinite(Aim.Y) || Aim.SizeSquared() < KINDA_SMALL_NUMBER)
	{
		Aim = Fallback;
	}
	if (Aim.SizeSquared() < KINDA_SMALL_NUMBER)
	{
		return FVector2D(1.f, 0.f);
	}
	return Aim.GetSafeNormal();
}

void FSkidHitscan::ShotSegment(FVector Origin, FVector2D Aim, float RangeCm, FVector& OutStart, FVector& OutEnd)
{
	const FVector2D Dir = AimOnHoverPlane(Aim);
	OutStart = Origin;
	OutEnd = FVector(Origin.X + Dir.X * RangeCm, Origin.Y + Dir.Y * RangeCm, Origin.Z);
}
