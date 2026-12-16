// Skid Patrol 2219

#include "SkidCombatComponent.h"
#include "SkidPracticeDrone.h"
#include "SkidCourierRoute.h"
#include "SkidCourseLanes.h"
#include "SkidHoverMovementComponent.h"
#include "SkidPawn.h"
#include "SkidHitscan.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "CollisionQueryParams.h"
#include "WorldCollision.h"

namespace
{
	/** The feedback event a shot raises, if any. Ignored raises nothing. */
	TOptional<ESkidCombatFeedback> FeedbackFor(ESkidShotOutcome Outcome)
	{
		switch (Outcome)
		{
			case ESkidShotOutcome::ShieldHit:
				return ESkidCombatFeedback::ShieldHit;
			case ESkidShotOutcome::ArmourHit:
				return ESkidCombatFeedback::ArmourHit;
			case ESkidShotOutcome::Destroyed:
				return ESkidCombatFeedback::Destroyed;
			case ESkidShotOutcome::Ignored:
				break;
		}
		return TOptional<ESkidCombatFeedback>();
	}
}

USkidCombatComponent::USkidCombatComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

void USkidCombatComponent::SetFireHeld(bool bHeld)
{
	Trigger.SetHeld(bHeld);
	bFirstStepPending = true;
}

void USkidCombatComponent::LatchFireTap()
{
	Trigger.LatchTap();
}

void USkidCombatComponent::SetAimSource(bool bUseAimPointNow, FVector2D InAimPoint)
{
	bUseAimPoint = bUseAimPointNow;
	AimPoint = InAimPoint;
}

void USkidCombatComponent::SetLaneContext(const USkidCourierRoute* Route)
{
	LaneRoute = Route;
}

void USkidCombatComponent::RegisterTarget(TScriptInterface<ISkidShotTarget> Target)
{
	ISkidShotTarget* Interface = Target.GetInterface();
	if (!Interface)
	{
		return;
	}
	for (const TWeakInterfacePtr<ISkidShotTarget>& Existing : Targets)
	{
		if (Existing.GetObject() == Target.GetObject())
		{
			return;
		}
	}
	Targets.Add(Interface);
}

void USkidCombatComponent::UnregisterTarget(TScriptInterface<ISkidShotTarget> Target)
{
	Targets.RemoveAll([&Target](const TWeakInterfacePtr<ISkidShotTarget>& Existing)
		{ return !Existing.IsValid() || Existing.GetObject() == Target.GetObject(); });
}

void USkidCombatComponent::BindToStepSource(USkidHoverMovementComponent* Source)
{
	UnbindFromStepSource();
	if (!Source)
	{
		return;
	}
	StepSource = Source;
	StepHandle = Source->OnFixedStep.AddUObject(this, &USkidCombatComponent::HandleFixedStep);
}

void USkidCombatComponent::UnbindFromStepSource()
{
	if (USkidHoverMovementComponent* Source = StepSource.Get())
	{
		if (StepHandle.IsValid())
		{
			Source->OnFixedStep.Remove(StepHandle);
		}
	}
	StepHandle.Reset();
	StepSource.Reset();
}

void USkidCombatComponent::BindToPawnReset(ASkidPawn* Skid)
{
	if (ASkidPawn* Old = ResetSource.Get())
	{
		if (ResetHandle.IsValid())
		{
			Old->OnResetToTransformNative.Remove(ResetHandle);
		}
	}
	ResetHandle.Reset();
	ResetSource.Reset();
	if (!Skid)
	{
		return;
	}
	ResetSource = Skid;
	ResetHandle = Skid->OnResetToTransformNative.AddUObject(this, &USkidCombatComponent::HandlePawnReset);
}

void USkidCombatComponent::HandlePawnReset()
{
	// A moved skid must not fire on a press that belonged to its old place.
	Trigger.Reset();
	bFirstStepPending = false;
}

void USkidCombatComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (ASkidPawn* Old = ResetSource.Get())
	{
		if (ResetHandle.IsValid())
		{
			Old->OnResetToTransformNative.Remove(ResetHandle);
		}
	}
	ResetHandle.Reset();
	ResetSource.Reset();
	UnbindFromStepSource();
	Super::EndPlay(EndPlayReason);
}

void USkidCombatComponent::ResetCombat()
{
	Heat.Reset();
	Trigger.Reset();
	bFirstStepPending = false;
	ShotCount = 0;
	ShotBlockedCount = 0;
	BlockedCueCooldownSeconds = 0.f;
	ShotStepLog.Reset();
	LastShotHit.Reset();
	for (const TWeakInterfacePtr<ISkidShotTarget>& Target : Targets)
	{
		if (ASkidPracticeDrone* Drone = Cast<ASkidPracticeDrone>(Target.GetObject()))
		{
			Drone->ResetDrone();
		}
	}
	OnCombatReset.Broadcast();
}

void USkidCombatComponent::HandleFixedStep(float StepSeconds, int64 StepIndex)
{
	++StepsSeen;
	BlockedCueCooldownSeconds = FMath::Max(0.f, BlockedCueCooldownSeconds - StepSeconds);

	// Fallback placement: a drone spawned before the skid's hover plane was known sits at the PlayerStart height until
	// the first step that knows the plane. It is placed before this step's shot, so the shot meets it.
	if (StepSource.IsValid() && StepSource->IsHoverPlaneCaptured())
	{
		for (const TWeakInterfacePtr<ISkidShotTarget>& Target : Targets)
		{
			if (ASkidPracticeDrone* Drone = Cast<ASkidPracticeDrone>(Target.GetObject()))
			{
				if (!Drone->IsPlacedAtHover())
				{
					Drone->PlaceAtHover(StepSource->GetHoverZ());
				}
			}
		}
	}

	// The tap latch counts on the first step of a frame only; later steps in that frame see the held state.
	const bool bFirstOfFrame = bFirstStepPending;
	bFirstStepPending = false;
	const bool bWantFire = Trigger.ConsumeForStep(bFirstOfFrame);

	const FSkidWeaponStepResult Result = Heat.Step(WeaponSpec, StepSeconds, bWantFire);
	if (Result.bFired)
	{
		Raise(ESkidCombatFeedback::ShotFired);
		FireShot(StepIndex);
	}
	if (Result.bOverheatedThisStep)
	{
		Raise(ESkidCombatFeedback::Overheat);
	}
	if (Result.bReadyThisStep)
	{
		Raise(ESkidCombatFeedback::WeaponReady);
	}

	for (const TWeakInterfacePtr<ISkidShotTarget>& Target : Targets)
	{
		if (ASkidPracticeDrone* Drone = Cast<ASkidPracticeDrone>(Target.GetObject()))
		{
			Drone->StepFixed(StepSeconds);
		}
	}
}

void USkidCombatComponent::FireShot(int64 StepIndex)
{
	++ShotCount;
	if (ShotStepLog.Num() < MaxShotLogEntries)
	{
		ShotStepLog.Add(StepIndex);
	}

	AActor* Owner = GetOwner();
	UWorld* World = GetWorld();
	if (!Owner || !World)
	{
		LastShotHit.Reset();
		return;
	}

	// Heading is the fallback for a zero aim, and is the Classic aim.
	const float HeadingDeg = StepSource.IsValid() ? StepSource->GetHeadingDeg() : 0.f;
	const float HeadingRad = FMath::DegreesToRadians(HeadingDeg);
	const FVector2D Heading(FMath::Cos(HeadingRad), FMath::Sin(HeadingRad));

	const FVector Origin = Owner->GetActorLocation();
	const FVector2D Raw = bUseAimPoint ? AimPoint - FVector2D(Origin.X, Origin.Y) : Heading;
	const FVector2D Dir = FSkidHitscan::AimOnHoverPlane(Raw, Heading);

	FVector Start = FVector::ZeroVector;
	FVector End = FVector::ZeroVector;
	FSkidHitscan::ShotSegment(Origin, Dir, WeaponSpec.RangeCm, Start, End);

	FCollisionObjectQueryParams ObjectParams;
	ObjectParams.AddObjectTypesToQuery(ECC_WorldDynamic);
	FCollisionQueryParams QueryParams(FName(TEXT("SkidPracticeShot")), false);
	QueryParams.AddIgnoredActor(Owner);

	// Only a shot target takes the shot. Other dynamic actors on the line are passed over, not hit, so a prop or
	// another pawn cannot absorb a shot meant for a target. The trace is already limited to the weapon's range.
	TArray<FHitResult> Hits;
	World->LineTraceMultiByObjectType(Hits, Start, End, ObjectParams, QueryParams);
	ISkidShotTarget* Target = nullptr;
	for (const FHitResult& Candidate : Hits)
	{
		if (ISkidShotTarget* Found = Cast<ISkidShotTarget>(Candidate.GetActor()))
		{
			Target = Found;
			LastShotHit = Candidate.GetActor();
			break;
		}
	}
	if (!Target)
	{
		LastShotHit.Reset();
		return;
	}
	if (!Target->CanReceiveShot())
	{
		return;
	}

	// The lane rule applies only to a gated target, and only when a course is set. Practice has no course.
	if (Target->IsLaneGated())
	{
		if (const USkidCourierRoute* Route = LaneRoute.Get())
		{
			const FVector2D Shooter(Origin.X, Origin.Y);
			const int32 ShooterLane = FSkidCourseLanes::ClassifyShooterLane(Shooter, *Route);
			if (!FSkidCourseLanes::ShotCounts(ShooterLane, Target->GetShotLane(), Target->GetShotLaneDistanceCm(), Route->GetFinalStraightStartCm()))
			{
				RaiseShotBlocked();
				return;
			}
		}
	}

	const TOptional<ESkidCombatFeedback> Feedback = FeedbackFor(Target->ReceiveShot(WeaponSpec.DamagePerHit, Dir));
	if (Feedback.IsSet())
	{
		Raise(Feedback.GetValue());
	}
}

void USkidCombatComponent::RaiseShotBlocked()
{
	++ShotBlockedCount;
	if (BlockedCueCooldownSeconds > 0.f)
	{
		return;
	}
	BlockedCueCooldownSeconds = ShotBlockedMinIntervalSeconds;
	Raise(ESkidCombatFeedback::ShotBlocked);
}

void USkidCombatComponent::Raise(ESkidCombatFeedback Event)
{
	OnFeedbackNative.Broadcast(Event);
	OnFeedback.Broadcast(Event);
}
