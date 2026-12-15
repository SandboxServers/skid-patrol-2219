// Skid Patrol 2219

#include "SkidCombatComponent.h"
#include "SkidPracticeDrone.h"
#include "SkidHoverMovementComponent.h"
#include "SkidHitscan.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "CollisionQueryParams.h"
#include "WorldCollision.h"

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

void USkidCombatComponent::RegisterTarget(ASkidPracticeDrone* Target)
{
	if (!Target)
	{
		return;
	}
	for (const TWeakObjectPtr<ASkidPracticeDrone>& Existing : Targets)
	{
		if (Existing.Get() == Target)
		{
			return;
		}
	}
	Targets.Add(Target);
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

void USkidCombatComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	UnbindFromStepSource();
	Super::EndPlay(EndPlayReason);
}

void USkidCombatComponent::ResetCombat()
{
	Heat.Reset();
	Trigger.Reset();
	bFirstStepPending = false;
	ShotCount = 0;
	ShotStepLog.Reset();
	LastShotHit.Reset();
	for (const TWeakObjectPtr<ASkidPracticeDrone>& Target : Targets)
	{
		if (ASkidPracticeDrone* Drone = Target.Get())
		{
			Drone->ResetDrone();
		}
	}
	OnCombatReset.Broadcast();
}

void USkidCombatComponent::HandleFixedStep(float StepSeconds, int64 StepIndex)
{
	++StepsSeen;

	// Fallback placement: a drone spawned before the skid's hover plane was known sits at the PlayerStart height until
	// the first step that knows the plane. It is placed before this step's shot, so the shot meets it.
	if (StepSource.IsValid() && StepSource->IsHoverPlaneCaptured())
	{
		for (const TWeakObjectPtr<ASkidPracticeDrone>& Target : Targets)
		{
			if (ASkidPracticeDrone* Drone = Target.Get())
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

	for (const TWeakObjectPtr<ASkidPracticeDrone>& Target : Targets)
	{
		if (ASkidPracticeDrone* Drone = Target.Get())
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

	// Only the practice drone takes the shot. Other dynamic actors on the line are passed over, not hit, so a prop
	// or another pawn cannot absorb a shot meant for the drone.
	TArray<FHitResult> Hits;
	World->LineTraceMultiByObjectType(Hits, Start, End, ObjectParams, QueryParams);
	ASkidPracticeDrone* Drone = nullptr;
	for (const FHitResult& Candidate : Hits)
	{
		if (ASkidPracticeDrone* Found = Cast<ASkidPracticeDrone>(Candidate.GetActor()))
		{
			Drone = Found;
			break;
		}
	}
	LastShotHit = Drone;
	if (!Drone)
	{
		return;
	}
	const TOptional<ESkidCombatFeedback> Feedback = Drone->ReceiveShot(WeaponSpec.DamagePerHit, Dir);
	if (Feedback.IsSet())
	{
		Raise(Feedback.GetValue());
	}
}

void USkidCombatComponent::Raise(ESkidCombatFeedback Event)
{
	OnFeedbackNative.Broadcast(Event);
	OnFeedback.Broadcast(Event);
}
