// Skid Patrol 2219

#include "SkidGateMarker.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	/** Placeholder yaw for the service-lane cut, relative to the marker. The authored marker transform sets the real heading. */
	constexpr float ServiceLaneChevronYawDeg = 35.f;
	const double GateMarkerTwoPi = 6.283185307179586;
}

ASkidGateMarker::ASkidGateMarker()
{
	// Visuals only, so Tick is on and does nothing gameplay-related.
	PrimaryActorTick.bCanEverTick = true;
	SetRootComponent(CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Root")));

	ConstructorHelpers::FObjectFinder<UStaticMesh> CubeMesh(TEXT("/Engine/BasicShapes/Cube.Cube"));
	ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderMesh(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));

	ChevronMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("ChevronMesh"));
	ChevronMesh->SetupAttachment(GetRootComponent());
	ChevronMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	if (CubeMesh.Succeeded())
	{
		ChevronMesh->SetStaticMesh(CubeMesh.Object);
		ChevronMesh->SetRelativeScale3D(FVector(1.5f, 0.4f, 0.1f));
	}

	RingMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("RingMesh"));
	RingMesh->SetupAttachment(GetRootComponent());
	RingMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	if (CylinderMesh.Succeeded())
	{
		RingMesh->SetStaticMesh(CylinderMesh.Object);
		RingMesh->SetRelativeScale3D(FVector(3.f, 3.f, 0.05f));
	}
}

void ASkidGateMarker::Configure(ESkidCourseBranch Branch, const FTransform& At)
{
	ShownBranch = Branch;
	SetActorTransform(At, false, nullptr, ETeleportType::TeleportPhysics);
	if (ChevronMesh)
	{
		ChevronMesh->SetRelativeRotation(FRotator(0.f, ChevronYawFor(Branch), 0.f));
	}
}

float ASkidGateMarker::GetChevronYawDeg() const
{
	return ChevronMesh ? ChevronMesh->GetRelativeRotation().Yaw : 0.f;
}

float ASkidGateMarker::PulseIntensity(double Seconds, double PeriodSeconds)
{
	if (!(PeriodSeconds > 0.0) || !FMath::IsFinite(Seconds))
	{
		return 1.f;
	}
	const double Phase = FMath::Fmod(Seconds, PeriodSeconds) / PeriodSeconds;
	return static_cast<float>(0.5 + 0.5 * FMath::Sin(GateMarkerTwoPi * Phase));
}

float ASkidGateMarker::ChevronYawFor(ESkidCourseBranch Branch)
{
	switch (Branch)
	{
		case ESkidCourseBranch::MainChannel:
			return 0.f;
		case ESkidCourseBranch::ServiceLane:
			return ServiceLaneChevronYawDeg;
	}
	return 0.f;
}

void ASkidGateMarker::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	VisualSeconds += DeltaSeconds;
	if (RingMesh)
	{
		const float Pulse = PulseIntensity(VisualSeconds, PulsePeriodSeconds);
		RingMesh->SetRelativeScale3D(FVector(3.f * (0.8f + 0.2f * Pulse), 3.f * (0.8f + 0.2f * Pulse), 0.05f));
	}
}
