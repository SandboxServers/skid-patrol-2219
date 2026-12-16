// Skid Patrol 2219

#include "SkidHoverMovementComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Components/SphereComponent.h"
#include "Engine/World.h"
#include "CollisionQueryParams.h"
#include "Engine/EngineTypes.h"
#include "HAL/IConsoleManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogSkidHover, Log, All);
DEFINE_LOG_CATEGORY_STATIC(LogSkidMovement, Log, All);

namespace
{
	// A surface whose XY normal is this short is a floor or a ground marking, not a wall.
	constexpr float FlatNormalLimit = 0.3f;
	// Normals with a projected length under this are treated as zero (unit normals are 1).
	constexpr float IntoSurfaceTolerance = 0.01f;

	// Console override for the boost bleed. -1 (default) uses FSkidMovementParams::BoostBleedSeconds.
	TAutoConsoleVariable<float> CVarBoostBleedSeconds(
		TEXT("skid.Skid.BoostBleedSeconds"),
		-1.f,
		TEXT("Seconds for the boosted speed cap to bleed back to MaxSpeed after boost is released. -1 uses the skid's Params; 0 is abrupt."),
		ECVF_Default);

	float ResolveBoostBleed(float ParamsBleedSeconds)
	{
		const float Override = CVarBoostBleedSeconds.GetValueOnAnyThread();
		return Override >= 0.f ? Override : ParamsBleedSeconds;
	}
}

USkidHoverMovementComponent::USkidHoverMovementComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
}

void USkidHoverMovementComponent::BeginPlay()
{
	Super::BeginPlay();
	CaptureHoverPlane();
}

void USkidHoverMovementComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	AdvanceFrame(DeltaTime);
}

int32 USkidHoverMovementComponent::AdvanceFrame(float FrameSeconds)
{
	const int32 Steps = Clock.Advance(FrameSeconds);
	LastFrameStepCount = Steps;

	if (Clock.WasClampedLastFrame())
	{
		UE_LOG(LogSkidMovement, Warning, TEXT("sim catch-up clamped: %.0f ms discarded"), Clock.GetLastDiscardedSeconds() * 1000.0);
	}

	// Input is held for every step of the frame: it was sampled once, before this call.
	// Clock steps are numbered globally; this frame's steps are the last Steps of the running total.
	const int64 FirstStepIndex = Clock.GetTotalSteps() - Steps;
	for (int32 Index = 0; Index < Steps; ++Index)
	{
		StepSkid(static_cast<float>(FSkidFixedStepClock::StepSeconds));
		OnFixedStep.Broadcast(static_cast<float>(FSkidFixedStepClock::StepSeconds), FirstStepIndex + Index);
	}
	return Steps;
}

void USkidHoverMovementComponent::SetSkidInput(float Throttle, float Steer, bool bBoostDrift)
{
	HeldInput.Scheme = ESkidControlScheme::Classic;
	HeldInput.Throttle = FMath::Clamp(Throttle, -1.f, 1.f);
	HeldInput.Steer = FMath::Clamp(Steer, -1.f, 1.f);
	HeldInput.bBoostDrift = bBoostDrift;
	HeldInput.MoveIntent = FVector2D::ZeroVector;
}

void USkidHoverMovementComponent::SetModernInput(FVector2D WorldIntent, bool bBoostDrift)
{
	FVector2D Intent = WorldIntent;
	if (Intent.SizeSquared() > 1.f)
	{
		Intent = Intent.GetSafeNormal();
	}
	HeldInput.Scheme = ESkidControlScheme::Modern;
	HeldInput.Throttle = 0.f;
	HeldInput.Steer = 0.f;
	HeldInput.bBoostDrift = bBoostDrift;
	HeldInput.MoveIntent = Intent;
}

void USkidHoverMovementComponent::ClearHeldInput()
{
	HeldInput = FSkidMovementInput();
}

void USkidHoverMovementComponent::ResetInPlace()
{
	SkidState.Velocity = FVector2D::ZeroVector;
	SkidState.SpeedCap = 0.f;
	HeldInput = FSkidMovementInput();
	Clock.Reset();
	LastFrameStepCount = 0;
	SnapPresentationToSim();
}

void USkidHoverMovementComponent::ResetToPose(FVector2D LocationCm, float HeadingDeg)
{
	SkidState.Velocity = FVector2D::ZeroVector;
	SkidState.SpeedCap = 0.f;
	SkidState.HeadingDeg = FRotator::NormalizeAxis(HeadingDeg);
	HeldInput = FSkidMovementInput();
	Clock.Reset();
	LastFrameStepCount = 0;
	LastHitCount = 0;
	LastContactNormals.Reset();

	if (UpdatedComponent)
	{
		const float Z = bHoverPlaneCaptured ? HoverZ : UpdatedComponent->GetComponentLocation().Z;
		UpdatedComponent->SetWorldLocationAndRotation(FVector(LocationCm.X, LocationCm.Y, Z), FRotator(0.f, SkidState.HeadingDeg, 0.f).Quaternion(), false, nullptr, ETeleportType::TeleportPhysics);
	}
	SnapPresentationToSim();
}

void USkidHoverMovementComponent::SetSkidVelocity(FVector2D NewVelocity)
{
	SkidState.Velocity = NewVelocity;
}

void USkidHoverMovementComponent::SetSkidHeadingDeg(float NewHeadingDeg)
{
	SkidState.HeadingDeg = FRotator::NormalizeAxis(NewHeadingDeg);
	if (UpdatedComponent)
	{
		UpdatedComponent->SetWorldRotation(FRotator(0.f, SkidState.HeadingDeg, 0.f).Quaternion(), false, nullptr, ETeleportType::TeleportPhysics);
	}
	SnapPresentationToSim();
}

FVector USkidHoverMovementComponent::GetPresentationLocation() const
{
	const float Alpha = static_cast<float>(FMath::Clamp(Clock.GetAlpha(), 0.0, 1.0));
	return FMath::Lerp(PrevSimLocation, SimLocation, Alpha);
}

float USkidHoverMovementComponent::GetPresentationHeadingDeg() const
{
	const float Alpha = static_cast<float>(FMath::Clamp(Clock.GetAlpha(), 0.0, 1.0));
	return FRotator::NormalizeAxis(PrevSimHeadingDeg + FRotator::NormalizeAxis(SimHeadingDeg - PrevSimHeadingDeg) * Alpha);
}

void USkidHoverMovementComponent::SnapPresentationToSim()
{
	if (UpdatedComponent)
	{
		SimLocation = UpdatedComponent->GetComponentLocation();
	}
	SimHeadingDeg = SkidState.HeadingDeg;
	PrevSimLocation = SimLocation;
	PrevSimHeadingDeg = SimHeadingDeg;
}

void USkidHoverMovementComponent::CaptureHoverPlane()
{
	USceneComponent* Root = UpdatedComponent;
	if (!Root || bHoverPlaneCaptured)
	{
		return;
	}

	float Radius = 100.f;
	if (const USphereComponent* Sphere = Cast<USphereComponent>(Root))
	{
		Radius = Sphere->GetScaledSphereRadius();
	}

	const FVector Start = Root->GetComponentLocation();
	float Z = Start.Z;

	if (const UWorld* World = GetWorld())
	{
		FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(SkidHoverFloor), false, GetOwner());
		FHitResult Hit;
		const FVector End = Start - FVector(0.f, 0.f, 100000.f);
		if (World->LineTraceSingleByChannel(Hit, Start, End, ECC_WorldStatic, QueryParams))
		{
			const float Needed = Radius + MinGroundClearance;
			const float Clearance = Start.Z - Hit.Location.Z;
			if (Clearance < Needed)
			{
				Z = Hit.Location.Z + Needed;
				UE_LOG(LogSkidHover, Warning, TEXT("Hover Z lifted from %.1f to %.1f: the ground was %.1f cm under the sphere, need %.1f."), Start.Z, Z, Clearance, Needed);
			}
		}
	}

	HoverZ = Z;
	bHoverPlaneCaptured = true;

	// Plane constraint documents the hover plane for any engine code that reads it.
	bConstrainToPlane = true;
	SetPlaneConstraintNormal(FVector::UpVector);
	SetPlaneConstraintOrigin(FVector(0.f, 0.f, HoverZ));

	if (!FMath::IsNearlyEqual(Start.Z, HoverZ))
	{
		Root->SetWorldLocation(FVector(Start.X, Start.Y, HoverZ), false, nullptr, ETeleportType::TeleportPhysics);
	}
	SnapPresentationToSim();
}

FVector2D USkidHoverMovementComponent::RemoveIntoSurfaceComponents(FVector2D V, const TArray<FVector2D>& Normals)
{
	// Two passes: removing one surface's into-component can push V back into another.
	for (int32 Pass = 0; Pass < 2; ++Pass)
	{
		for (const FVector2D& N : Normals)
		{
			const float Into = FVector2D::DotProduct(V, N);
			if (Into < 0.f)
			{
				V -= Into * N;
			}
		}
	}
	for (const FVector2D& N : Normals)
	{
		if (FVector2D::DotProduct(V, N) < -IntoSurfaceTolerance)
		{
			// Still pressed into a surface after resolving: a corner. No bounce, so stop.
			return FVector2D::ZeroVector;
		}
	}
	return V;
}

void USkidHoverMovementComponent::StepSkid(float DeltaSeconds)
{
	LastHitCount = 0;
	LastContactNormals.Reset();

	USceneComponent* Root = UpdatedComponent;
	if (!Root || !(DeltaSeconds > 0.f))
	{
		return;
	}
	if (!bHoverPlaneCaptured)
	{
		CaptureHoverPlane();
	}

	// The pose the visible interpolation starts from is the one before this step.
	PrevSimLocation = SimLocation;
	PrevSimHeadingDeg = SimHeadingDeg;

	FSkidMovementParams StepParams = Params;
	StepParams.BoostBleedSeconds = ResolveBoostBleed(Params.BoostBleedSeconds);
	SkidState = FSkidMovementModel::Step(SkidState, HeldInput, StepParams, DeltaSeconds);

	// Heading never sweeps: the sphere is rotation-invariant, so turning cannot push into a wall.
	const FQuat Rotation = FRotator(0.f, SkidState.HeadingDeg, 0.f).Quaternion();
	Root->SetWorldRotation(Rotation, false, nullptr, ETeleportType::TeleportPhysics);

	UPrimitiveComponent* Prim = Cast<UPrimitiveComponent>(Root);
	TArray<UPrimitiveComponent*> Ignored;

	FVector Remaining(SkidState.Velocity.X * DeltaSeconds, SkidState.Velocity.Y * DeltaSeconds, 0.f);
	const int32 MaxPasses = FMath::Clamp(MaxSlideIterations, 1, 8);

	for (int32 Pass = 0; Pass < MaxPasses; ++Pass)
	{
		if (FMath::Square(Remaining.X) + FMath::Square(Remaining.Y) < KINDA_SMALL_NUMBER)
		{
			break;
		}

		FHitResult Hit;
		SafeMoveUpdatedComponent(Remaining, Rotation, /*bSweep*/ true, Hit);
		if (!Hit.bBlockingHit)
		{
			Remaining = FVector::ZeroVector;
			break;
		}

		++LastHitCount;
		const float Time = FMath::Clamp(Hit.Time, 0.f, 1.f);
		const FVector Left = Remaining * (1.f - Time);

		FVector2D N2(Hit.Normal.X, Hit.Normal.Y);
		const float FlatLength = N2.Size();
		if (FlatLength < FlatNormalLimit)
		{
			// Floor or ground marking: never a wall. Let the move pass over it for the rest of this step.
			if (!bWarnedFlatHit)
			{
				bWarnedFlatHit = true;
				UE_LOG(LogSkidHover, Warning, TEXT("Skid hit a flat surface (%s); ignoring it for the move. Check the course collision."), *GetNameSafe(Hit.GetComponent()));
			}
			if (Prim && Hit.GetComponent())
			{
				Prim->IgnoreComponentWhenMoving(Hit.GetComponent(), true);
				Ignored.AddUnique(Hit.GetComponent());
			}
			Remaining = Left;
			continue;
		}

		const FVector2D N = N2 / FlatLength;
		LastContactNormals.AddUnique(N);

		// Slide: remove the into-surface part of what is left of the move.
		FVector2D Rest2(Left.X, Left.Y);
		const float Into = FVector2D::DotProduct(Rest2, N);
		if (Into < 0.f)
		{
			Rest2 -= Into * N;
		}
		Remaining = FVector(Rest2.X, Rest2.Y, 0.f);
	}

	for (UPrimitiveComponent* Comp : Ignored)
	{
		Prim->IgnoreComponentWhenMoving(Comp, false);
	}

	// Write back: no velocity may point into any surface touched this step.
	SkidState.Velocity = RemoveIntoSurfaceComponents(SkidState.Velocity, LastContactNormals);

	// Z guard: penetration resolution could nudge Z. Set it back with a teleport.
	const FVector Loc = Root->GetComponentLocation();
	if (!FMath::IsNearlyEqual(Loc.Z, HoverZ, 0.001f))
	{
		Root->SetWorldLocation(FVector(Loc.X, Loc.Y, HoverZ), false, nullptr, ETeleportType::TeleportPhysics);
	}

	// The authoritative sim pose for this step.
	SimLocation = Root->GetComponentLocation();
	SimHeadingDeg = SkidState.HeadingDeg;
}
