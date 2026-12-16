// Skid Patrol 2219

#include "SkidInterceptRun.h"
#include "SkidCombatComponent.h"
#include "SkidCourier.h"
#include "SkidFalseSign.h"
#include "SkidCourierRoute.h"
#include "SkidGateMarker.h"
#include "SkidHoverMovementComponent.h"
#include "SkidHullComponent.h"
#include "SkidPatrolPlayerController.h"
#include "SkidPawn.h"
#include "EngineUtils.h"
#include "Engine/World.h"
#include "GameFramework/PlayerStart.h"

DEFINE_LOG_CATEGORY_STATIC(LogSkidInterceptRun, Log, All);

namespace
{
	/** Absorbs float-to-double rounding when comparing real-time thresholds. */
	constexpr double TimeEpsilon = 1.e-6;

	/** The results screen never waits longer than this, whatever the asset says. The brief caps it at 0.5 s. */
	constexpr float MaxResultsDelaySeconds = 0.5f;

	/** The markers the course supports: one at the fork and one at the gate. */
	constexpr int32 MaxMarkers = 2;
}

bool USkidInterceptRun::InitRun(USkidCourierRoute* InRoute, UWorld* World, TSubclassOf<ASkidCourier> CourierClass, TSubclassOf<ASkidGateMarker> MarkerClass)
{
	if (!InRoute || !World)
	{
		UE_LOG(LogSkidInterceptRun, Error, TEXT("Intercept run needs a route and a world. No run was created."));
		return false;
	}

	FString Why;
	if (!InRoute->IsValidRoute(Why))
	{
		UE_LOG(LogSkidInterceptRun, Error, TEXT("Intercept route is invalid (%s). No run was created."), *Why);
		return false;
	}

	// A run replaced by a new InitRun leaves no sign behind.
	DestroyFalseSign();

	WorldRef = World;
	FTransform StartTransform;
	const bool bHasStart = FindStartTransform(StartTransform);
	HoverZCm = bHasStart ? StartTransform.GetLocation().Z : 0.f;

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	// The courier is spawned once per level and reused by every retry.
	const TSubclassOf<ASkidCourier> CourierToSpawn = CourierClass ? CourierClass : TSubclassOf<ASkidCourier>(ASkidCourier::StaticClass());
	ASkidCourier* NewCourier = World->SpawnActor<ASkidCourier>(CourierToSpawn.Get(), FVector::ZeroVector, FRotator::ZeroRotator, Params);
	if (!NewCourier)
	{
		UE_LOG(LogSkidInterceptRun, Error, TEXT("Intercept courier did not spawn. No run was created."));
		return false;
	}
	Route = InRoute;
	Courier = NewCourier;
	Courier->OnCourierStoppedNative.AddUObject(this, &USkidInterceptRun::HandleCourierStopped);
	Courier->OnGateCrossedNative.AddUObject(this, &USkidInterceptRun::HandleGateCrossed);
	Courier->ResetCourier(*Route, HoverZCm);

	// One marker at the fork, and a second at the gate when the route has two transforms. Both show the true branch.
	const TSubclassOf<ASkidGateMarker> MarkerToSpawn = MarkerClass ? MarkerClass : TSubclassOf<ASkidGateMarker>(ASkidGateMarker::StaticClass());
	Markers.Reset();
	const int32 MarkerCount = FMath::Min(Route->MarkerTransforms.Num(), MaxMarkers);
	for (int32 Index = 0; Index < MarkerCount; ++Index)
	{
		// Kept even when null, so Markers[i] always matches MarkerTransforms[i].
		Markers.Add(World->SpawnActor<ASkidGateMarker>(MarkerToSpawn.Get(), Route->MarkerTransforms[Index], Params));
	}

	// The false sign at the fork, placed from the route. Cosmetic: the run feeds it progress and it never touches the objective.
	FalseSign = World->SpawnActor<ASkidFalseSign>(ASkidFalseSign::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, Params);

	ResetObjective();
	LocalStep = 0;
	SimSeconds = 0.0;
	SecondsSinceTerminal = 0.0;
	RestartCount = 0;
	bRestartPending = false;
	Result = FSkidMissionResult();
	bHasRun = true;
	ReconfigureMarkers();
	ReconfigureFalseSign();
	return true;
}

void USkidInterceptRun::DestroyFalseSign()
{
	if (FalseSign)
	{
		FalseSign->Destroy();
		FalseSign = nullptr;
	}
}

void USkidInterceptRun::BindToSkid(ASkidPawn* InSkid, USkidCombatComponent* InCombat, ASkidPatrolPlayerController* InController)
{
	if (!bHasRun || !InSkid || !InCombat)
	{
		return;
	}
	UnbindFromSkid();

	Skid = InSkid;
	Combat = InCombat;
	Controller = InController;

	// The hull and the gun were bound earlier, so this handler runs after both in every fixed step.
	USkidHullComponent* SkidHull = InSkid->GetHull();
	Hull = SkidHull;
	if (SkidHull)
	{
		HullHandle = SkidHull->OnHullDestroyedNative.AddUObject(this, &USkidInterceptRun::HandleHullDestroyed);
	}

	USkidHoverMovementComponent* SkidMovement = InSkid->GetSkidMovement();
	Movement = SkidMovement;
	if (SkidMovement)
	{
		StepHandle = SkidMovement->OnFixedStep.AddUObject(this, &USkidInterceptRun::HandleFixedStep);
	}

	InCombat->RegisterTarget(Courier.Get());
	InCombat->SetLaneContext(Route.Get());

	// A fresh run takes the skid's real hover height, which is known once the pawn has begun play.
	if (SkidMovement && SkidMovement->IsHoverPlaneCaptured() && LocalStep == 0 && Objective && !Objective->IsTerminal())
	{
		HoverZCm = SkidMovement->GetHoverZ();
		Courier->ResetCourier(*Route, HoverZCm);
	}
}

void USkidInterceptRun::UnbindFromSkid()
{
	if (USkidHoverMovementComponent* SkidMovement = Movement.Get())
	{
		if (StepHandle.IsValid())
		{
			SkidMovement->OnFixedStep.Remove(StepHandle);
		}
	}
	if (USkidHullComponent* SkidHull = Hull.Get())
	{
		if (HullHandle.IsValid())
		{
			SkidHull->OnHullDestroyedNative.Remove(HullHandle);
		}
	}
	if (USkidCombatComponent* GunCombat = Combat.Get())
	{
		if (Courier)
		{
			GunCombat->UnregisterTarget(Courier.Get());
		}
		GunCombat->SetLaneContext(nullptr);
	}
	StepHandle.Reset();
	HullHandle.Reset();
	Skid.Reset();
	Combat.Reset();
	Hull.Reset();
	Movement.Reset();
	Controller.Reset();
}

void USkidInterceptRun::AdvanceRealSeconds(float DeltaSeconds)
{
	if (!bHasRun)
	{
		return;
	}
	// A pending restart runs first, so the new run starts clean before the real-time timers move on.
	if (bRestartPending)
	{
		RestartRun();
	}
	if (Objective && Objective->IsTerminal())
	{
		SecondsSinceTerminal += FMath::Max(0.f, DeltaSeconds);
	}
}

void USkidInterceptRun::RequestRestart(bool bImmediate)
{
	if (!bHasRun || !CanRetryNow())
	{
		return;
	}
	bRestartPending = true;
	// Never inside a step: a request made from a step waits for the next frame boundary.
	if (bImmediate && !bInStep)
	{
		RestartRun();
	}
}

void USkidInterceptRun::StepForTest(float StepSeconds)
{
	HandleFixedStep(StepSeconds, LocalStep);
}

bool USkidInterceptRun::IsResultsVisible() const
{
	const float Delay = FMath::Clamp(ResultsDelaySeconds, 0.f, MaxResultsDelaySeconds);
	return bHasRun && Objective && Objective->IsTerminal() && SecondsSinceTerminal + TimeEpsilon >= Delay;
}

bool USkidInterceptRun::CanRetryNow() const
{
	if (!bHasRun || !Objective)
	{
		return false;
	}
	if (!Objective->IsTerminal())
	{
		return true;
	}
	const float Delay = FMath::Clamp(ResultsDelaySeconds, 0.f, MaxResultsDelaySeconds);
	return SecondsSinceTerminal + TimeEpsilon >= Delay + FMath::Max(0.f, RetryLockoutAfterShownSeconds);
}

ESkidInterceptState USkidInterceptRun::GetState() const
{
	return Objective ? Objective->GetState() : ESkidInterceptState::Running;
}

void USkidInterceptRun::HandleFixedStep(float StepSeconds, int64 /*MovementStepIndex*/)
{
	// A held run takes no step at all: the courier, the clock and the objective all wait for the release.
	if (!bHasRun || !Objective || bInStep || bHeld)
	{
		return;
	}
	bInStep = true;

	// The hull stepped first (bound by the pawn) and the gun fired earlier in this step. The courier moves now, and its
	// gate and stop events, plus the hull's destruction, Raise into the objective while the step runs.
	if (Courier)
	{
		Courier->StepFixed(StepSeconds);
	}
	// The false sign reads the skid's approach to the fork. Cosmetic: it never changes the objective.
	if (FalseSign && Route)
	{
		if (ASkidPawn* SkidPawn = Skid.Get())
		{
			const FVector Position = SkidPawn->GetActorLocation();
			FalseSign->SetProgress(Route->GetFalseSignProgress(FVector2D(Position.X, Position.Y)));
		}
	}
	Objective->SettleStep(LocalStep);
	++LocalStep;
	// The clock stops at the terminal step: the result's seconds come from the objective's terminal step, and nothing after
	// it may move the clock the results screen reads.
	if (!Objective->IsTerminal())
	{
		SimSeconds += StepSeconds;
	}

	bInStep = false;
}

void USkidInterceptRun::HandleTerminal()
{
	// Runs once, inside SettleStep, on the single terminal transition.
	if (Courier)
	{
		Courier->Halt();
	}
	if (USkidHullComponent* SkidHull = Hull.Get())
	{
		SkidHull->bInvulnerable = true;
	}
	if (ASkidPatrolPlayerController* PC = Controller.Get())
	{
		PC->SetGameplayInputLocked(true);
	}
	const float ArmourLost = Hull.IsValid() ? Hull->GetArmourLostFraction() : 0.f;
	Result = Objective->GetResult(FSkidInterceptRunStats::FromRoute(Route.Get(), ArmourLost));
	SecondsSinceTerminal = 0.0;
}

void USkidInterceptRun::HandleCourierStopped()
{
	if (Objective)
	{
		Objective->Raise(ESkidInterceptEvent::CourierStopped, SimSeconds);
	}
}

void USkidInterceptRun::HandleGateCrossed()
{
	if (Objective)
	{
		Objective->Raise(ESkidInterceptEvent::GateCrossed, SimSeconds);
	}
}

void USkidInterceptRun::HandleHullDestroyed()
{
	if (Objective)
	{
		Objective->Raise(ESkidInterceptEvent::PlayerDestroyed, SimSeconds);
	}
}

void USkidInterceptRun::RestartRun()
{
	bRestartPending = false;

	// 1. The skid goes to the first PlayerStart. Its hover height is kept, so it sits on the same plane as before.
	if (ASkidPawn* SkidPawn = Skid.Get())
	{
		FTransform Target = SkidPawn->GetActorTransform();
		FTransform StartTransform;
		if (FindStartTransform(StartTransform))
		{
			Target = StartTransform;
		}
		const USkidHoverMovementComponent* SkidMovement = SkidPawn->GetSkidMovement();
		if (SkidMovement && SkidMovement->IsHoverPlaneCaptured())
		{
			FVector Location = Target.GetLocation();
			Location.Z = SkidMovement->GetHoverZ();
			Target.SetLocation(Location);
		}
		SkidPawn->ResetToTransform(Target);
	}

	// 2. Hull: a fresh state from the spec (ResetHull also clears invulnerability).
	if (USkidHullComponent* SkidHull = Hull.Get())
	{
		SkidHull->ResetHull();
	}

	// 3. Gun: heat and overheat clear.
	if (USkidCombatComponent* GunCombat = Combat.Get())
	{
		GunCombat->ResetCombat();
	}

	// 4. Courier: the same actor, back at its start with full health.
	if (Courier && Route)
	{
		Courier->ResetCourier(*Route, HoverZCm);
	}

	// 5. A new objective instance. The old one is dropped, so its counters and delegates go with it.
	ResetObjective();

	// 6. Clocks and counters.
	LocalStep = 0;
	SimSeconds = 0.0;
	SecondsSinceTerminal = 0.0;
	Result = FSkidMissionResult();

	// 7. Input comes back; the markers show the route again, and the false sign is rebuilt unflipped.
	if (ASkidPatrolPlayerController* PC = Controller.Get())
	{
		PC->SetGameplayInputLocked(false);
	}
	ReconfigureMarkers();
	ReconfigureFalseSign();

	// 8. Counted for tests.
	++RestartCount;
}

void USkidInterceptRun::ResetObjective()
{
	Objective = MakeUnique<FSkidInterceptObjective>();
	Objective->OnCompleted().AddUObject(this, &USkidInterceptRun::HandleTerminal);
}

void USkidInterceptRun::ReconfigureMarkers()
{
	if (!Route)
	{
		return;
	}
	for (int32 Index = 0; Index < Markers.Num(); ++Index)
	{
		ASkidGateMarker* Marker = Markers[Index].Get();
		if (Marker && Route->MarkerTransforms.IsValidIndex(Index))
		{
			Marker->Configure(Route->CourierBranch, Route->MarkerTransforms[Index]);
		}
	}
}

void USkidInterceptRun::ReconfigureFalseSign()
{
	if (Route && FalseSign)
	{
		FalseSign->Configure(Route->CourierBranch, Route->GetFalseSignTransform(), Route->FalseSignFlipShare);
	}
}

bool USkidInterceptRun::FindStartTransform(FTransform& OutTransform) const
{
	UWorld* World = WorldRef.Get();
	if (!World)
	{
		return false;
	}
	for (TActorIterator<APlayerStart> It(World); It; ++It)
	{
		OutTransform = It->GetActorTransform();
		return true;
	}
	return false;
}
