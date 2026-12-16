// Skid Patrol 2219

#include "SkidCourier.h"
#include "SkidCourierRoute.h"
#include "SkidCourseLanes.h"
#include "SkidInterceptSim.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	constexpr float CourierRadiusCm = 100.f;
	constexpr float CueHoverCm = 200.f;
	constexpr float CuePulseScaleRange = 0.5f;
	const double TwoPi = 6.283185307179586;
}

ASkidCourier::ASkidCourier()
{
	// Visuals only: the lane cue pulses on Tick. Gameplay never runs from Tick.
	PrimaryActorTick.bCanEverTick = true;

	Model.Init(FSkidInterceptSim::CourierDamageSpec());

	CollisionRoot = CreateDefaultSubobject<USphereComponent>(TEXT("CollisionRoot"));
	CollisionRoot->InitSphereRadius(CourierRadiusCm);
	CollisionRoot->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	CollisionRoot->SetCollisionObjectType(ECC_WorldDynamic);
	CollisionRoot->SetCollisionResponseToAllChannels(ECR_Block);
	RootComponent = CollisionRoot;

	ConstructorHelpers::FObjectFinder<UStaticMesh> SphereMesh(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	BodyMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BodyMesh"));
	BodyMesh->SetupAttachment(CollisionRoot);
	BodyMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	if (SphereMesh.Succeeded())
	{
		BodyMesh->SetStaticMesh(SphereMesh.Object);
		BodyMesh->SetRelativeScale3D(FVector(CourierRadiusCm / 50.f));
	}

	LaneCueMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("LaneCueMesh"));
	LaneCueMesh->SetupAttachment(CollisionRoot);
	LaneCueMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	LaneCueMesh->SetRelativeLocation(FVector(0.f, 0.f, CueHoverCm));
	if (SphereMesh.Succeeded())
	{
		LaneCueMesh->SetStaticMesh(SphereMesh.Object);
		LaneCueMesh->SetRelativeScale3D(FVector(0.3f));
	}
}

void ASkidCourier::ResetCourier(const USkidCourierRoute& InRoute, float HoverZ)
{
	Route = &InRoute;
	StraightStartCm = InRoute.GetFinalStraightStartCm();
	HoverZCm = HoverZ;
	Follower.Init(InRoute.PathCm, InRoute.CruiseSpeedCmPerSec);
	Model.Init(FSkidInterceptSim::CourierDamageSpec());
	bHalted = false;
	bStopped = false;
	bGateCrossed = false;
	bCueShown = false;
	VisualSeconds = 0.f;

	const FVector2D Position = Follower.GetPosition();
	SetActorLocation(FVector(Position.X, Position.Y, HoverZCm), false, nullptr, ETeleportType::TeleportPhysics);
	ApplyLaneCue(LaneCueFor(Follower.GetDistanceCm(), StraightStartCm));
}

void ASkidCourier::StepFixed(float DeltaSeconds)
{
	const USkidCourierRoute* Current = Route.Get();
	if (!Current)
	{
		return;
	}

	Model.Step(DeltaSeconds);
	if (bHalted)
	{
		return;
	}

	const FVector2D Previous = Follower.GetPosition();
	Follower.Step(DeltaSeconds);
	const FVector2D Current2D = Follower.GetPosition();
	SetActorLocation(FVector(Current2D.X, Current2D.Y, HoverZCm), false, nullptr, ETeleportType::TeleportPhysics);

	if (!bGateCrossed && FSkidCourierRouteFollower::CrossedSegment(Previous, Current2D, Current->GateA, Current->GateB))
	{
		bGateCrossed = true;
		OnGateCrossedNative.Broadcast();
	}
}

void ASkidCourier::Halt()
{
	bHalted = true;
	Follower.Halt();
}

void ASkidCourier::Stop()
{
	Follower.Halt();
	if (!bStopped)
	{
		bStopped = true;
		OnCourierStoppedNative.Broadcast();
	}
}

bool ASkidCourier::IsOnFinalStraight() const
{
	return Route.IsValid() && Follower.GetDistanceCm() >= StraightStartCm;
}

int32 ASkidCourier::GetShotLane() const
{
	return FSkidCourseLanes::CourierLane;
}

FVector2D ASkidCourier::GetShotTargetPositionCm() const
{
	return Follower.GetPosition();
}

float ASkidCourier::GetShotTargetRadiusCm() const
{
	return CollisionRoot ? CollisionRoot->GetScaledSphereRadius() : CourierRadiusCm;
}

bool ASkidCourier::CanReceiveShot() const
{
	return !bHalted && !Model.IsDestroyed();
}

ESkidShotOutcome ASkidCourier::ReceiveShot(float Damage, FVector2D ShotDirection)
{
	if (!CanReceiveShot())
	{
		return ESkidShotOutcome::Ignored;
	}

	const TOptional<ESkidCombatFeedback> Feedback = Model.ApplyHit(Damage);
	if (!Feedback.IsSet())
	{
		return ESkidShotOutcome::Ignored;
	}
	switch (Feedback.GetValue())
	{
	case ESkidCombatFeedback::ShieldHit:
		return ESkidShotOutcome::ShieldHit;
	case ESkidCombatFeedback::ArmourHit:
		return ESkidShotOutcome::ArmourHit;
	case ESkidCombatFeedback::Destroyed:
		Stop();
		return ESkidShotOutcome::Destroyed;
	default:
		return ESkidShotOutcome::Ignored;
	}
}

ESkidLaneCue ASkidCourier::LaneCueFor(float DistanceCm, float StraightStartCm)
{
	return DistanceCm >= StraightStartCm ? ESkidLaneCue::ClearToFire : ESkidLaneCue::LaneLocked;
}

float ASkidCourier::LaneCuePulse(ESkidLaneCue Cue, double Seconds, double LockedPeriodSeconds, double ClearPeriodSeconds)
{
	const double Period = Cue == ESkidLaneCue::ClearToFire ? ClearPeriodSeconds : LockedPeriodSeconds;
	if (!(Period > 0.0) || !FMath::IsFinite(Seconds))
	{
		return 1.f;
	}
	const double Phase = FMath::Fmod(Seconds, Period) / Period;
	return static_cast<float>(0.5 + 0.5 * FMath::Sin(TwoPi * Phase));
}

void ASkidCourier::ApplyLaneCue(ESkidLaneCue Cue)
{
	if (bCueShown && Cue == ShownLaneCue)
	{
		return;
	}
	ShownLaneCue = Cue;
	bCueShown = true;
	if (LaneCueMesh)
	{
		const TSoftObjectPtr<UStaticMesh>& Icon = Cue == ESkidLaneCue::ClearToFire ? ClearToFireIconMesh : LaneLockedIconMesh;
		if (!Icon.IsNull())
		{
			LaneCueMesh->SetStaticMesh(Icon.LoadSynchronous());
		}
	}
}

void ASkidCourier::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	// Presentation only: the cue and its pulse. Nothing here changes the course, the damage or the objective.
	VisualSeconds += DeltaSeconds;
	ApplyLaneCue(LaneCueFor(Follower.GetDistanceCm(), StraightStartCm));
	if (LaneCueMesh)
	{
		const float Pulse = LaneCuePulse(ShownLaneCue, VisualSeconds, LaneLockedPulsePeriodSeconds, ClearToFirePulsePeriodSeconds);
		LaneCueMesh->SetRelativeScale3D(FVector(0.3f * (1.f - CuePulseScaleRange + CuePulseScaleRange * Pulse)));
	}
}
