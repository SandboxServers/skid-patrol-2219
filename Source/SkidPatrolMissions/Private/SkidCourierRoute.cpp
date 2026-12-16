// Skid Patrol 2219

#include "SkidCourierRoute.h"

namespace
{
	/** Where a point sits on a polyline: the nearest point, its arc length from the start, and the local direction. */
	struct FSkidNearestOnPath
	{
		FVector2D Point = FVector2D::ZeroVector;
		FVector2D Direction = FVector2D(1.f, 0.f);
		float ArcCm = 0.f;
		float DistanceCm = TNumericLimits<float>::Max();
	};

	FSkidNearestOnPath NearestOnPath(const TArray<FVector2D>& Path, FVector2D Position)
	{
		FSkidNearestOnPath Best;
		float Arc = 0.f;
		for (int32 Index = 1; Index < Path.Num(); ++Index)
		{
			const FVector2D A = Path[Index - 1];
			const FVector2D AB = Path[Index] - A;
			const float Length = AB.Size();
			const float T = Length > KINDA_SMALL_NUMBER ? FMath::Clamp(FVector2D::DotProduct(Position - A, AB) / (Length * Length), 0.f, 1.f) : 0.f;
			const FVector2D Q = A + AB * T;
			const float Distance = FVector2D::Distance(Position, Q);
			if (Distance < Best.DistanceCm)
			{
				Best.DistanceCm = Distance;
				Best.Point = Q;
				Best.ArcCm = Arc + Length * T;
				Best.Direction = Length > KINDA_SMALL_NUMBER ? AB / Length : FVector2D(1.f, 0.f);
			}
			Arc += Length;
		}
		return Best;
	}
}

float USkidCourierRoute::GetPathLengthCm() const
{
	float Total = 0.f;
	for (int32 i = 1; i < PathCm.Num(); ++i)
	{
		Total += FVector2D::Distance(PathCm[i - 1], PathCm[i]);
	}
	return Total;
}

float USkidCourierRoute::GetFinalStraightStartCm() const
{
	return GetPathLengthCm() - FinalStraightCm;
}

float USkidCourierRoute::GetPathDistanceToForkCm() const
{
	const FSkidNearestOnPath Fork = NearestOnPath(PathCm, ForkCm);
	return Fork.DistanceCm < TNumericLimits<float>::Max() ? Fork.ArcCm : 0.f;
}

float USkidCourierRoute::GetFalseSignProgress(FVector2D PositionCm) const
{
	const float ForkArc = GetPathDistanceToForkCm();
	if (ForkArc <= KINDA_SMALL_NUMBER)
	{
		return 1.f;
	}
	const FSkidNearestOnPath Here = NearestOnPath(PathCm, PositionCm);
	return FMath::Clamp(Here.ArcCm / ForkArc, 0.f, 1.f);
}

float USkidCourierRoute::GetFalseSignWarningSecondsAt(float SpeedCmPerSec) const
{
	if (SpeedCmPerSec <= 0.f)
	{
		return 0.f;
	}
	const float Unflipped = FMath::Max(0.f, 1.f - FalseSignFlipShare) * GetPathDistanceToForkCm();
	return Unflipped / SpeedCmPerSec;
}

FTransform USkidCourierRoute::GetFalseSignTransform() const
{
	if (PathCm.Num() < 2)
	{
		return FTransform(FRotator::ZeroRotator, FVector(ForkCm.X, ForkCm.Y + FalseSignOffsetCm, 0.f));
	}
	const FSkidNearestOnPath Fork = NearestOnPath(PathCm, ForkCm);
	const FVector2D LeftNormal(-Fork.Direction.Y, Fork.Direction.X);
	const FVector2D Location = Fork.Point + LeftNormal * FalseSignOffsetCm;
	const float YawDeg = FMath::RadiansToDegrees(FMath::Atan2(Fork.Direction.Y, Fork.Direction.X));
	return FTransform(FRotator(0.f, YawDeg, 0.f), FVector(Location.X, Location.Y, 0.f));
}

bool USkidCourierRoute::IsValidRoute(FString& OutWhy) const
{
	if (PathCm.Num() < 2)
	{
		OutWhy = TEXT("courier path needs at least two points");
		return false;
	}
	if (FVector2D::Distance(GateA, GateB) <= KINDA_SMALL_NUMBER)
	{
		OutWhy = TEXT("gate segment has zero length");
		return false;
	}
	if (FinalStraightCm <= 0.f)
	{
		OutWhy = TEXT("final straight must be above zero");
		return false;
	}
	if (FinalStraightCm > GetPathLengthCm())
	{
		OutWhy = TEXT("final straight is longer than the courier path");
		return false;
	}
	if (BotchedStallSeconds < 0.f)
	{
		OutWhy = TEXT("botched stall must be zero or more");
		return false;
	}
	if (PlayerLaneHalfWidthCm <= 0.f)
	{
		OutWhy = TEXT("player lane half-width must be above zero");
		return false;
	}
	if (MarkerTransforms.Num() > 2)
	{
		OutWhy = TEXT("at most two gate markers (fork and gate)");
		return false;
	}
	if (FalseSignFlipShare <= 0.f || FalseSignFlipShare >= 1.f)
	{
		OutWhy = TEXT("false sign flip share must be above zero and below one");
		return false;
	}
	if (ParSeconds <= 0.f)
	{
		OutWhy = TEXT("par is not measured (must be above zero)");
		return false;
	}
	OutWhy.Reset();
	return true;
}
