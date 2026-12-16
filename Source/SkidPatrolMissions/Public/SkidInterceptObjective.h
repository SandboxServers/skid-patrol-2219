// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"
#include "Delegates/Delegate.h"
#include "SkidCourierRoute.h"
#include "SkidMissionScore.h"
#include "SkidInterceptObjective.generated.h"

/** Where the objective stands. Exactly one terminal state is ever reached. */
UENUM(BlueprintType)
enum class ESkidInterceptState : uint8
{
	Running,
	Won,
	FailedEscaped,
	FailedDestroyed
};

/** Events the game module raises into the objective. Bits, so one step can carry several. */
enum class ESkidInterceptEvent : uint8
{
	PlayerDestroyed = 1,
	GateCrossed = 2,
	CourierStopped = 4
};

/** What the world measured about one run. Seconds come from the objective's terminal step, not from here. */
USTRUCT(BlueprintType)
struct SKIDPATROLMISSIONS_API FSkidInterceptRunStats
{
	GENERATED_BODY()

	/** Armour lost divided by the spec's max armour. Shield is not counted. Clamped to 0..1 on use. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Intercept")
	float ArmourLostFraction = 0.f;
	/** The course's measured par. Must be > 0; anything else takes the failed path, never the 300 s default. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Intercept")
	float ParSeconds = 0.f;

	/** Stats for a run on Route, with par read from the route asset. A null route gives zero par, which fails the run. */
	static FSkidInterceptRunStats FromRoute(const USkidCourierRoute* Route, float ArmourLostFraction)
	{
		FSkidInterceptRunStats Stats;
		Stats.ArmourLostFraction = ArmourLostFraction;
		Stats.ParSeconds = Route ? Route->ParSeconds : 0.f;
		return Stats;
	}
};

/**
 * Pure, world-free intercept objective. No actors, no timers, no engine ticking, so it tests without a world.
 *
 * Events are queued with Raise() during a fixed sim step and settled once, at the end of that step, by SettleStep().
 * Priority inside a step: PlayerDestroyed, then GateCrossed, then CourierStopped. After the terminal transition,
 * later events (including ones queued in the same step) are dropped.
 *
 * Retry builds a NEW instance of this struct. It is not reset in place.
 * FSkidDamageModel::MakeNextMissionState is reserved for linked sorties and is never used for retry.
 */
struct SKIDPATROLMISSIONS_API FSkidInterceptObjective
{
	/** Queue an event into this step's mask. Ignored once the objective is terminal. */
	void Raise(ESkidInterceptEvent Event, double SimSeconds);

	/** Settles the pending step. Returns true only on the single terminal transition. */
	bool SettleStep(int64 StepIndex);

	/** Priority resolution for a step's event mask. Any player destruction beats gate and stop; gate beats stop. */
	static ESkidInterceptState Resolve(uint8 EventMask);

	ESkidInterceptState GetState() const { return State; }
	bool IsTerminal() const { return State != ESkidInterceptState::Running; }
	int64 GetTerminalStep() const { return TerminalStep; }
	double GetTerminalSeconds() const { return TerminalSeconds; }

	/** Result for a terminal objective. Computed once and cached. A non-terminal objective returns an empty, uncached result. */
	const FSkidMissionResult& GetResult(const FSkidInterceptRunStats& Stats);

	int32 GetCompletionBroadcastCount() const { return CompletionBroadcastCount; }
	int32 GetResultComputeCount() const { return ResultComputeCount; }

	/** Fires once, inside SettleStep, on the terminal transition. */
	FSimpleMulticastDelegate& OnCompleted() { return CompletedDelegate; }

private:
	ESkidInterceptState State = ESkidInterceptState::Running;
	uint8 PendingMask = 0;
	double PendingSeconds = 0.0;
	int64 TerminalStep = -1;
	double TerminalSeconds = 0.0;
	int32 CompletionBroadcastCount = 0;
	int32 ResultComputeCount = 0;
	bool bResultCached = false;
	FSkidMissionResult CachedResult;
	FSimpleMulticastDelegate CompletedDelegate;
};
