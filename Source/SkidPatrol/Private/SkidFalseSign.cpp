// Skid Patrol 2219

#include "SkidFalseSign.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "SkidGateMarker.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	/** The branch the decoy points to: the one the courier is not on. */
	ESkidCourseBranch DecoyFor(ESkidCourseBranch TrueBranch)
	{
		return TrueBranch == ESkidCourseBranch::MainChannel ? ESkidCourseBranch::ServiceLane : ESkidCourseBranch::MainChannel;
	}

	/** How much larger the shape stands during the flash. Cosmetic. */
	constexpr float FlashScale = 1.3f;
}

ASkidFalseSign::ASkidFalseSign()
{
	// Visuals only. Tick is on just while the flash plays.
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;

	ShapeMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("ShapeMesh"));
	SetRootComponent(ShapeMesh);
	ShapeMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	ShapeMesh->SetGenerateOverlapEvents(false);

	ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderFinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	ConstructorHelpers::FObjectFinder<UStaticMesh> CubeFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));
	ConstructorHelpers::FObjectFinder<UStaticMesh> ConeFinder(TEXT("/Engine/BasicShapes/Cone.Cone"));
	RingMesh = CylinderFinder.Succeeded() ? CylinderFinder.Object : nullptr;
	ChevronMesh = CubeFinder.Succeeded() ? CubeFinder.Object : nullptr;
	ArrowMesh = ConeFinder.Succeeded() ? ConeFinder.Object : nullptr;
}

void ASkidFalseSign::Configure(ESkidCourseBranch InTrueBranch, const FTransform& At, float InFlipShare)
{
	TrueBranch = InTrueBranch;
	FlipShare = InFlipShare;
	bFlipped = false;
	FlipCount = 0;
	FlashAgeSeconds = 0.f;
	CurrentStyle = SkidWayfindingCues::SignCue();
	SetActorTransform(At, false, nullptr, ETeleportType::TeleportPhysics);
	ApplyPresentation();
	SetActorTickEnabled(false);
}

void ASkidFalseSign::SetProgress(float Progress)
{
	if (bFlipped || !FMath::IsFinite(Progress) || Progress < FlipShare)
	{
		return;
	}
	bFlipped = true;
	++FlipCount;
	FlashAgeSeconds = 0.f;
	CurrentStyle = SkidWayfindingCues::SignFlipCue();
	ApplyPresentation();
	SetActorTickEnabled(IsFlashing());
}

ESkidCourseBranch ASkidFalseSign::GetShownBranch() const
{
	return bFlipped ? TrueBranch : DecoyFor(TrueBranch);
}

bool ASkidFalseSign::IsFlashing() const
{
	return bFlipped && FlashAgeSeconds < CurrentStyle.FlashSeconds;
}

void ASkidFalseSign::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!bFlipped)
	{
		SetActorTickEnabled(false);
		return;
	}
	FlashAgeSeconds += FMath::Max(0.f, DeltaSeconds);
	const bool bFlash = IsFlashing();
	if (ShapeMesh)
	{
		ShapeMesh->SetRelativeScale3D(ScaleFor(CurrentStyle.Shape) * (bFlash ? FlashScale : 1.f));
	}
	if (!bFlash)
	{
		SetActorTickEnabled(false);
	}
}

void ASkidFalseSign::ApplyPresentation()
{
	if (!ShapeMesh)
	{
		return;
	}
	ShapeMesh->SetStaticMesh(MeshFor(CurrentStyle.Shape));
	ShapeMesh->SetRelativeRotation(FRotator(0.f, ASkidGateMarker::ChevronYawFor(GetShownBranch()), 0.f));
	ShapeMesh->SetRelativeScale3D(ScaleFor(CurrentStyle.Shape));
}

FVector ASkidFalseSign::ScaleFor(ESkidWayfindingShape Shape)
{
	// Basic shapes are 100 cm across; these put each shape at sign size.
	switch (Shape)
	{
		case ESkidWayfindingShape::Ring:
			return FVector(3.f, 3.f, 0.05f);
		case ESkidWayfindingShape::Chevron:
			return FVector(1.5f, 0.4f, 0.1f);
		case ESkidWayfindingShape::Arrow:
			return FVector(1.f, 1.f, 1.5f);
	}
	return FVector::OneVector;
}

UStaticMesh* ASkidFalseSign::MeshFor(ESkidWayfindingShape Shape) const
{
	switch (Shape)
	{
		case ESkidWayfindingShape::Ring:
			return RingMesh;
		case ESkidWayfindingShape::Chevron:
			return ChevronMesh;
		case ESkidWayfindingShape::Arrow:
			return ArrowMesh;
	}
	return ChevronMesh;
}
