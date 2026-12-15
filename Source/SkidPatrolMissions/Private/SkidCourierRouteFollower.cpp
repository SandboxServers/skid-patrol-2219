// Skid Patrol 2219

#include "SkidCourierRouteFollower.h"

namespace
{
	/** Position and direction at a distance along the polyline. Past the end it extrapolates the last direction. */
	void Locate(const TArray<FVector2D>& Path, float Distance, FVector2D& OutPos, FVector2D& OutDir)
	{
		OutDir = FVector2D::ZeroVector;
		if (Path.Num() == 0)
		{
			OutPos = FVector2D::ZeroVector;
			return;
		}
		if (Path.Num() == 1)
		{
			OutPos = Path[0];
			return;
		}

		float Remaining = FMath::Max(Distance, 0.f);
		FVector2D LastDir = FVector2D::ZeroVector;
		for (int32 i = 1; i < Path.Num(); ++i)
		{
			const FVector2D Segment = Path[i] - Path[i - 1];
			const float Length = Segment.Size();
			if (Length <= KINDA_SMALL_NUMBER)
			{
				continue;
			}
			const FVector2D Dir = Segment / Length;
			if (Remaining <= Length)
			{
				OutPos = Path[i - 1] + Dir * Remaining;
				OutDir = Dir;
				return;
			}
			Remaining -= Length;
			LastDir = Dir;
		}

		OutPos = Path.Last() + LastDir * Remaining;
		OutDir = LastDir;
	}
}

void FSkidCourierRouteFollower::Init(const TArray<FVector2D>& InPath, float InSpeedCmPerSec)
{
	Path = InPath;
	SpeedCmPerSec = FMath::Max(InSpeedCmPerSec, 0.f);
	DistanceCm = 0.f;
	bHalted = false;
}

void FSkidCourierRouteFollower::Step(float Dt)
{
	// Written so NaN fails the test too.
	if (bHalted || !(Dt > 0.f))
	{
		return;
	}
	DistanceCm += SpeedCmPerSec * Dt;
}

void FSkidCourierRouteFollower::Halt()
{
	bHalted = true;
}

FVector2D FSkidCourierRouteFollower::GetPosition() const
{
	FVector2D Pos, Dir;
	Locate(Path, DistanceCm, Pos, Dir);
	return Pos;
}

FVector2D FSkidCourierRouteFollower::GetHeading() const
{
	FVector2D Pos, Dir;
	Locate(Path, DistanceCm, Pos, Dir);
	return Dir;
}

bool FSkidCourierRouteFollower::CrossedSegment(FVector2D Prev, FVector2D Cur, FVector2D A, FVector2D B)
{
	const FVector2D Gate = B - A;
	const float D1 = FVector2D::CrossProduct(Gate, Prev - A);
	const float D2 = FVector2D::CrossProduct(Gate, Cur - A);

	// Half-open signs: a step that lands exactly on the line counts once, and the next step from that point does not count again.
	const bool bSignChange = (D1 < 0.f && D2 >= 0.f) || (D1 > 0.f && D2 <= 0.f);
	if (!bSignChange)
	{
		return false;
	}

	const float T = D1 / (D1 - D2);
	const FVector2D Hit = Prev + (Cur - Prev) * T;
	const float GateLengthSq = FVector2D::DotProduct(Gate, Gate);
	if (GateLengthSq <= KINDA_SMALL_NUMBER)
	{
		return false;
	}
	const float S = FVector2D::DotProduct(Hit - A, Gate) / GateLengthSq;
	return S >= 0.f && S <= 1.f;
}
