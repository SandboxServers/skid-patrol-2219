// Skid Patrol 2219

#include "SkidInterceptObjective.h"

void FSkidInterceptObjective::Raise(ESkidInterceptEvent Event, double SimSeconds)
{
	if (IsTerminal())
	{
		return;
	}
	PendingMask |= static_cast<uint8>(Event);
	PendingSeconds = SimSeconds;
}

ESkidInterceptState FSkidInterceptObjective::Resolve(uint8 EventMask)
{
	if (EventMask & static_cast<uint8>(ESkidInterceptEvent::PlayerDestroyed))
	{
		return ESkidInterceptState::FailedDestroyed;
	}
	if (EventMask & static_cast<uint8>(ESkidInterceptEvent::GateCrossed))
	{
		return ESkidInterceptState::FailedEscaped;
	}
	if (EventMask & static_cast<uint8>(ESkidInterceptEvent::CourierStopped))
	{
		return ESkidInterceptState::Won;
	}
	return ESkidInterceptState::Running;
}

bool FSkidInterceptObjective::SettleStep(int64 StepIndex)
{
	if (IsTerminal() || PendingMask == 0)
	{
		PendingMask = 0;
		return false;
	}

	const ESkidInterceptState Next = Resolve(PendingMask);
	PendingMask = 0;
	if (Next == ESkidInterceptState::Running)
	{
		return false;
	}

	// The single terminal transition. Everything below happens exactly once per objective instance.
	State = Next;
	TerminalStep = StepIndex;
	TerminalSeconds = PendingSeconds;
	++CompletionBroadcastCount;
	CompletedDelegate.Broadcast();
	return true;
}

const FSkidMissionResult& FSkidInterceptObjective::GetResult(const FSkidInterceptRunStats& Stats)
{
	if (!IsTerminal())
	{
		CachedResult = FSkidMissionResult();
		return CachedResult;
	}
	if (bResultCached)
	{
		return CachedResult;
	}

	// Invalid par takes the failed path. Points() treats a non-positive par as full time marks, so a Won
	// result with no par would otherwise be able to grade S. Never fall back to the 300 s struct default.
	const bool bParValid = Stats.ParSeconds > 0.f;
	if (!bParValid)
	{
		UE_LOG(LogTemp, Warning, TEXT("SkidIntercept: route par is missing or non-positive (%f); result takes the failed path."), Stats.ParSeconds);
	}

	FSkidMissionResult Result;
	Result.ObjectivesTotal = 1;
	const bool bWon = State == ESkidInterceptState::Won && bParValid;
	Result.ObjectivesComplete = bWon ? 1 : 0;
	Result.bPrimaryComplete = bWon;
	Result.HullLost = FMath::Clamp(Stats.ArmourLostFraction, 0.f, 1.f);
	Result.Seconds = static_cast<float>(TerminalSeconds);
	Result.CiviliansLost = 0;
	Result.ParSeconds = Stats.ParSeconds > 0.f ? Stats.ParSeconds : 0.f;

	CachedResult = Result;
	bResultCached = true;
	++ResultComputeCount;
	return CachedResult;
}
