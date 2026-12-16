// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "SkidInterceptObjective.h"
#include "SkidInterceptRun.generated.h"

class ASkidCourier;
class ASkidFalseSign;
class ASkidGateMarker;
class ASkidPawn;
class ASkidPatrolPlayerController;
class USkidCombatComponent;
class USkidCourierRoute;
class USkidHoverMovementComponent;
class USkidHullComponent;

/**
 * One intercept run on the course: the courier, the gate markers, the objective, the result and the retry.
 *
 * Owned by the game mode as a plain UObject. It is not a component: AGameModeBase is not an actor. The run is driven by
 * the skid's fixed step (HandleFixedStep, bound in BindToSkid, after the hull and the gun), and by the controller's
 * PlayerTick for real-time work (AdvanceRealSeconds: the results delay, the retry lockout and a pending restart).
 *
 * Gameplay state changes only from the fixed step, from the hull and the gun, or from a restart at a frame boundary.
 * The run stores no story or dialogue references.
 */
UCLASS()
class SKIDPATROL_API USkidInterceptRun : public UObject
{
	GENERATED_BODY()

public:
	/** Seconds from the terminal transition to the results screen. Must stay at or under 0.5 s. */
	UPROPERTY(EditAnywhere, Category = "Intercept", meta = (ClampMin = "0", ClampMax = "0.5"))
	float ResultsDelaySeconds = 0.25f;

	/** Seconds the results screen must be up before a retry is accepted. A mashed key never skips the result. */
	UPROPERTY(EditAnywhere, Category = "Intercept", meta = (ClampMin = "0"))
	float RetryLockoutAfterShownSeconds = 0.3f;

	/**
	 * Spawns the courier and the markers once and starts the first objective. Returns false, and spawns nothing, when
	 * the route is null or fails IsValidRoute (logged as an error).
	 */
	bool InitRun(USkidCourierRoute* InRoute, UWorld* World, TSubclassOf<ASkidCourier> CourierClass, TSubclassOf<ASkidGateMarker> MarkerClass);

	/**
	 * Binds the run to a skid. Call after the gun is set up, so the run's fixed-step handler runs after the gun's in each
	 * step. Idempotent: binding again replaces the old binding.
	 */
	void BindToSkid(ASkidPawn* Skid, USkidCombatComponent* Combat, ASkidPatrolPlayerController* Controller);

	/** Removes every binding made by BindToSkid. The courier stays spawned. */
	void UnbindFromSkid();

	/**
	 * Real-time work, called once per frame before the frame's fixed steps. A pending restart runs first, then the
	 * terminal timers advance. Counted in real seconds, with no timer manager.
	 */
	void AdvanceRealSeconds(float DeltaSeconds);

	/**
	 * Asks for a whole-run restart. Ignored when CanRetryNow() is false. The restart runs at the next frame boundary
	 * (AdvanceRealSeconds), never inside a fixed step. bImmediate runs it now, but only outside a step.
	 */
	void RequestRestart(bool bImmediate = false);

	/**
	 * Holds the run: while held, a fixed step does nothing (no courier, no clock, no terminal). The game mode holds the run
	 * for the length of each scene, so the briefing and debrief do not run the clock.
	 */
	void SetHeld(bool bHold) { bHeld = bHold; }
	bool IsHeld() const { return bHeld; }

	/** Test seam: one fixed step, the same handler the skid's movement calls. The skid itself does not move. */
	void StepForTest(float StepSeconds);

	/** True from ResultsDelaySeconds after the terminal transition, until the next restart. */
	UFUNCTION(BlueprintPure, Category = "Intercept")
	bool IsResultsVisible() const;

	/** True while the run is live, or after the results lockout has passed. */
	UFUNCTION(BlueprintPure, Category = "Intercept")
	bool CanRetryNow() const;

	UFUNCTION(BlueprintPure, Category = "Intercept")
	ESkidInterceptState GetState() const;

	/** Simulated seconds of the live run. Stops advancing at the terminal step. */
	UFUNCTION(BlueprintPure, Category = "Intercept")
	double GetSimSeconds() const { return SimSeconds; }

	UFUNCTION(BlueprintPure, Category = "Intercept")
	int32 GetRestartCount() const { return RestartCount; }

	UFUNCTION(BlueprintPure, Category = "Intercept")
	bool IsRestartPending() const { return bRestartPending; }

	/** Real seconds since the terminal transition. Zero while running. */
	double GetSecondsSinceTerminal() const { return SecondsSinceTerminal; }

	int64 GetLocalStep() const { return LocalStep; }

	/** The result of the terminal transition. Empty while running. */
	const FSkidMissionResult& GetResult() const { return Result; }

	/** The current objective instance. A restart replaces it. Null before InitRun. */
	const FSkidInterceptObjective* GetObjective() const { return Objective.Get(); }

	ASkidCourier* GetCourier() const { return Courier; }

	/** The false sign at the fork, one per run. Null before InitRun and after DestroyFalseSign. */
	ASkidFalseSign* GetFalseSign() const { return FalseSign.Get(); }

	/** Destroys the false sign. The game mode calls it when it replaces this run. */
	void DestroyFalseSign();
	const TArray<TObjectPtr<ASkidGateMarker>>& GetMarkers() const { return Markers; }
	const USkidCourierRoute* GetRoute() const { return Route; }
	bool IsBoundToSkid() const { return Skid.IsValid(); }
	bool HasRun() const { return bHasRun; }

private:
	void HandleFixedStep(float StepSeconds, int64 MovementStepIndex);
	void HandleTerminal();
	void HandleCourierStopped();
	void HandleGateCrossed();
	void HandleHullDestroyed();

	/**
	 * A rebuild, not a reset in place: the skid, hull, gun, courier, objective, counters and markers all start fresh.
	 * MakeNextMissionState is reserved for linked sorties and is never used for retry.
	 */
	void RestartRun();
	void ResetObjective();
	void ReconfigureMarkers();
	/** Rebuilds the sign from the route: its place, its true branch, and its flip cleared. */
	void ReconfigureFalseSign();
	bool FindStartTransform(FTransform& OutTransform) const;

	UPROPERTY(Transient)
	TObjectPtr<USkidCourierRoute> Route;

	UPROPERTY(Transient)
	TObjectPtr<ASkidCourier> Courier;

	UPROPERTY(Transient)
	TArray<TObjectPtr<ASkidGateMarker>> Markers;

	UPROPERTY(Transient)
	TObjectPtr<ASkidFalseSign> FalseSign;

	TUniquePtr<FSkidInterceptObjective> Objective;
	FSkidMissionResult Result;

	TWeakObjectPtr<UWorld> WorldRef;
	TWeakObjectPtr<ASkidPawn> Skid;
	TWeakObjectPtr<USkidCombatComponent> Combat;
	TWeakObjectPtr<USkidHullComponent> Hull;
	TWeakObjectPtr<USkidHoverMovementComponent> Movement;
	TWeakObjectPtr<ASkidPatrolPlayerController> Controller;
	FDelegateHandle StepHandle;
	FDelegateHandle HullHandle;

	float HoverZCm = 0.f;
	bool bHasRun = false;
	bool bHeld = false;
	bool bInStep = false;
	bool bRestartPending = false;
	int64 LocalStep = 0;
	double SimSeconds = 0.0;
	double SecondsSinceTerminal = 0.0;
	int32 RestartCount = 0;
};
