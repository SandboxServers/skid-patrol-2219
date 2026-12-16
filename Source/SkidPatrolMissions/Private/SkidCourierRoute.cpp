// Skid Patrol 2219

#include "SkidCourierRoute.h"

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
	if (ParSeconds <= 0.f)
	{
		OutWhy = TEXT("par is not measured (must be above zero)");
		return false;
	}
	OutWhy.Reset();
	return true;
}
