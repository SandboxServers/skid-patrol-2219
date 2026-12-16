// Skid Patrol 2219

#include "SkidCourseLanes.h"

int32 FSkidCourseLanes::LaneForBranch(ESkidCourseBranch Branch)
{
	return Branch == ESkidCourseBranch::MainChannel ? MainChannel : ServiceLane;
}

bool FSkidCourseLanes::ShotCounts(int32 ShooterLane, int32 CourierLaneIndex, float CourierDistanceCm, float StraightStartCm)
{
	if (ShooterLane == CourierLaneIndex)
	{
		return true;
	}
	return CourierDistanceCm >= StraightStartCm;
}

int32 FSkidCourseLanes::ClassifyShooterLane(FVector2D ShooterCm, const USkidCourierRoute& Route)
{
	const float Half = Route.PlayerLaneHalfWidthCm;
	const float MainDistance = DistanceToPolylineCm(ShooterCm, Route.MainChannelPlayerPathCm);
	const float ServiceDistance = DistanceToPolylineCm(ShooterCm, Route.ServiceLanePlayerPathCm);

	// Nearest wins. A tie goes to the main channel, so a point where the two lanes meet has one answer.
	const bool bMainNearest = MainDistance <= ServiceDistance;
	const float Nearest = bMainNearest ? MainDistance : ServiceDistance;
	if (Nearest > Half)
	{
		return NoLane;
	}
	return LaneForBranch(bMainNearest ? ESkidCourseBranch::MainChannel : ESkidCourseBranch::ServiceLane);
}

int32 FSkidCourseLanes::CommittedBranch(FVector2D SkidCm, const USkidCourierRoute& Route)
{
	return ClassifyShooterLane(SkidCm, Route);
}

float FSkidCourseLanes::DistanceToPolylineCm(FVector2D P, const TArray<FVector2D>& Line)
{
	if (Line.Num() == 0)
	{
		return TNumericLimits<float>::Max();
	}
	if (Line.Num() == 1)
	{
		return FVector2D::Distance(P, Line[0]);
	}

	float Best = TNumericLimits<float>::Max();
	for (int32 i = 1; i < Line.Num(); ++i)
	{
		const FVector2D A = Line[i - 1];
		const FVector2D B = Line[i];
		const FVector2D AB = B - A;
		const float LengthSq = AB.SizeSquared();
		float T = 0.f;
		if (LengthSq > KINDA_SMALL_NUMBER)
		{
			T = FMath::Clamp(FVector2D::DotProduct(P - A, AB) / LengthSq, 0.f, 1.f);
		}
		Best = FMath::Min(Best, FVector2D::Distance(P, A + AB * T));
	}
	return Best;
}

float FSkidCourseLanes::MinLateralSeparationCm(const USkidCourierRoute& Route)
{
	const TArray<FVector2D>& Lane = Route.CourierLaneCm.Num() > 0 ? Route.CourierLaneCm : Route.PathCm;
	if (Lane.Num() < 2 || Route.MainChannelPlayerPathCm.Num() == 0 || Route.ServiceLanePlayerPathCm.Num() == 0)
	{
		return 0.f;
	}

	constexpr float SampleSpacingCm = 100.f;
	const float StraightStart = Route.GetFinalStraightStartCm();
	float Best = TNumericLimits<float>::Max();
	float ArcAtSegmentStart = 0.f;
	for (int32 i = 1; i < Lane.Num(); ++i)
	{
		const FVector2D A = Lane[i - 1];
		const FVector2D B = Lane[i];
		const float SegmentLength = FVector2D::Distance(A, B);
		const int32 Steps = FMath::Max(1, FMath::CeilToInt(SegmentLength / SampleSpacingCm));
		for (int32 k = 0; k <= Steps; ++k)
		{
			const float T = static_cast<float>(k) / static_cast<float>(Steps);
			if (ArcAtSegmentStart + SegmentLength * T >= StraightStart)
			{
				return Best == TNumericLimits<float>::Max() ? 0.f : Best;
			}
			const FVector2D P = FMath::Lerp(A, B, T);
			const float ToMain = DistanceToPolylineCm(P, Route.MainChannelPlayerPathCm);
			const float ToService = DistanceToPolylineCm(P, Route.ServiceLanePlayerPathCm);
			Best = FMath::Min(Best, FMath::Min(ToMain, ToService));
		}
		ArcAtSegmentStart += SegmentLength;
	}
	return Best == TNumericLimits<float>::Max() ? 0.f : Best;
}
