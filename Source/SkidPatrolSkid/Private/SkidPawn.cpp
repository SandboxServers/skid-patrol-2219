// Skid Patrol 2219

#include "SkidPawn.h"
#include "SkidHoverMovementComponent.h"
#include "SkidHullComponent.h"
#include "Components/SceneComponent.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/StaticMesh.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	constexpr float HoverSphereRadius = 100.f;
	constexpr float ArrowLift = 40.f;
	constexpr float HeadLength = 25.f;
}

ASkidPawn::ASkidPawn()
{
	PrimaryActorTick.bCanEverTick = true;
	bUseControllerRotationYaw = false;

	CollisionRoot = CreateDefaultSubobject<USphereComponent>(TEXT("CollisionRoot"));
	CollisionRoot->InitSphereRadius(HoverSphereRadius);
	CollisionRoot->SetCollisionObjectType(ECC_Pawn);
	CollisionRoot->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	CollisionRoot->SetCollisionResponseToAllChannels(ECR_Block);
	CollisionRoot->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	CollisionRoot->SetSimulatePhysics(false);
	CollisionRoot->SetEnableGravity(false);
	CollisionRoot->CanCharacterStepUpOn = ECB_No;
	RootComponent = CollisionRoot;

	// The visible blockout follows the interpolated presentation pose, not the sim pose. Absolute transforms
	// keep the children from inheriting the sim root's transform a second time.
	VisualRoot = CreateDefaultSubobject<USceneComponent>(TEXT("VisualRoot"));
	VisualRoot->SetupAttachment(CollisionRoot);
	VisualRoot->SetUsingAbsoluteLocation(true);
	VisualRoot->SetUsingAbsoluteRotation(true);

	ConstructorHelpers::FObjectFinder<UStaticMesh> CubeMesh(TEXT("/Engine/BasicShapes/Cube.Cube"));
	ConstructorHelpers::FObjectFinder<UStaticMesh> ConeMesh(TEXT("/Engine/BasicShapes/Cone.Cone"));
	ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderMesh(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	ConstructorHelpers::FObjectFinder<UMaterialInterface> BaseMaterial(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));

	auto MakeVisual = [this, &BaseMaterial](const TCHAR* Name, UStaticMesh* Mesh) -> UStaticMeshComponent*
	{
		UStaticMeshComponent* Visual = CreateDefaultSubobject<UStaticMeshComponent>(Name);
		Visual->SetupAttachment(VisualRoot);
		Visual->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Visual->SetCanEverAffectNavigation(false);
		if (Mesh)
		{
			Visual->SetStaticMesh(Mesh);
		}
		if (BaseMaterial.Succeeded())
		{
			Visual->SetMaterial(0, BaseMaterial.Object);
		}
		return Visual;
	};

	// Body: 240 x 200 x 40 cm slab on the hover plane.
	Body = MakeVisual(TEXT("Body"), CubeMesh.Object);
	Body->SetRelativeScale3D(FVector(2.4f, 2.0f, 0.4f));

	// Nose taper: a cone lying along +X, base at the body front (x=120), tip at x=180. Total length 3 m.
	NoseTaper = MakeVisual(TEXT("NoseTaper"), ConeMesh.Object);
	NoseTaper->SetRelativeRotation(FRotator(90.f, 0.f, 0.f));
	NoseTaper->SetRelativeScale3D(FVector(2.0f, 2.0f, 0.6f));
	NoseTaper->SetRelativeLocation(FVector(150.f, 0.f, 0.f));

	// Nose marker: small orange cone at the front tip, always along heading. Heading is a wedge.
	NoseMarker = MakeVisual(TEXT("NoseMarker"), ConeMesh.Object);
	NoseMarker->SetRelativeRotation(FRotator(90.f, 0.f, 0.f));
	NoseMarker->SetRelativeScale3D(FVector(0.5f, 0.5f, 0.3f));
	NoseMarker->SetRelativeLocation(FVector(165.f, 0.f, 0.f));

	// Velocity arrow: world-space transform, set every tick, so it points along velocity and not heading.
	VelocityShaft = MakeVisual(TEXT("VelocityShaft"), CylinderMesh.Object);
	VelocityShaft->SetUsingAbsoluteLocation(true);
	VelocityShaft->SetUsingAbsoluteRotation(true);
	VelocityShaft->SetVisibility(false);

	VelocityHead = MakeVisual(TEXT("VelocityHead"), ConeMesh.Object);
	VelocityHead->SetUsingAbsoluteLocation(true);
	VelocityHead->SetUsingAbsoluteRotation(true);
	VelocityHead->SetVisibility(false);

	SkidMovement = CreateDefaultSubobject<USkidHoverMovementComponent>(TEXT("SkidMovement"));
	SkidMovement->SetUpdatedComponent(CollisionRoot);

	// The hull is a default subobject: one per skid, with the default spec (shield 100, armour 100).
	Hull = CreateDefaultSubobject<USkidHullComponent>(TEXT("Hull"));

	// Shield regen runs on the fixed step. Bound in the constructor rather than BeginPlay, so the hull steps before any
	// combat or run listener in every step, and so it also runs in transient worlds where BeginPlay is not dispatched.
	// The class default object never steps, so it does not bind.
	if (!HasAnyFlags(RF_ClassDefaultObject))
	{
		HullStepHandle = SkidMovement->OnFixedStep.AddLambda([this](float StepSeconds, int64 /*StepIndex*/)
		{
			if (Hull)
			{
				Hull->StepFixed(StepSeconds);
			}
		});
	}

	// Visuals read the pose after the movement component has run this frame's steps.
	PrimaryActorTick.AddPrerequisite(SkidMovement, SkidMovement->PrimaryComponentTick);
}

void ASkidPawn::BeginPlay()
{
	Super::BeginPlay();

	// Dynamic instances are created at runtime and never saved.
	if (Body)
	{
		BodyMaterial = Body->CreateAndSetMaterialInstanceDynamic(0);
		if (BodyMaterial)
		{
			BodyMaterial->SetVectorParameterValue(TEXT("Color"), BodyColor());
		}
	}
	if (NoseMarker)
	{
		NoseMaterial = NoseMarker->CreateAndSetMaterialInstanceDynamic(0);
		if (NoseMaterial)
		{
			NoseMaterial->SetVectorParameterValue(TEXT("Color"), NoseColor());
		}
	}
	if (VelocityShaft)
	{
		ArrowMaterial = VelocityShaft->CreateAndSetMaterialInstanceDynamic(0);
		if (ArrowMaterial)
		{
			ArrowMaterial->SetVectorParameterValue(TEXT("Color"), ArrowColor());
		}
	}
	if (NoseTaper)
	{
		if (UMaterialInstanceDynamic* Dyn = NoseTaper->CreateAndSetMaterialInstanceDynamic(0))
		{
			Dyn->SetVectorParameterValue(TEXT("Color"), BodyColor());
		}
	}
	if (VelocityHead)
	{
		if (UMaterialInstanceDynamic* Dyn = VelocityHead->CreateAndSetMaterialInstanceDynamic(0))
		{
			Dyn->SetVectorParameterValue(TEXT("Color"), ArrowColor());
		}
	}
}

void ASkidPawn::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (SkidMovement && HullStepHandle.IsValid())
	{
		SkidMovement->OnFixedStep.Remove(HullStepHandle);
	}
	HullStepHandle.Reset();
	Super::EndPlay(EndPlayReason);
}

void ASkidPawn::SetSkidInput(float Throttle, float Steer, bool bBoostDrift)
{
	if (SkidMovement)
	{
		SkidMovement->SetSkidInput(Throttle, Steer, bBoostDrift);
	}
}

void ASkidPawn::SetModernInput(FVector2D WorldIntent, bool bBoostDrift)
{
	if (SkidMovement)
	{
		SkidMovement->SetModernInput(WorldIntent, bBoostDrift);
	}
}

FVector ASkidPawn::GetPresentationLocation() const
{
	return SkidMovement ? SkidMovement->GetPresentationLocation() : GetActorLocation();
}

void ASkidPawn::RequestReset()
{
	if (SkidMovement)
	{
		SkidMovement->ResetInPlace();
	}
	++ResetCount;
}

void ASkidPawn::ResetToTransform(const FTransform& Transform)
{
	const FVector Location = Transform.GetLocation();
	const float HeadingDeg = Transform.Rotator().Yaw;
	SetActorLocation(Location, false, nullptr, ETeleportType::TeleportPhysics);
	if (SkidMovement)
	{
		SkidMovement->ResetToPose(FVector2D(Location.X, Location.Y), HeadingDeg);
	}
	if (VisualRoot && SkidMovement)
	{
		VisualRoot->SetWorldLocationAndRotation(SkidMovement->GetPresentationLocation(), FRotator(0.f, SkidMovement->GetPresentationHeadingDeg(), 0.f));
	}
	++ResetCount;
	OnResetToTransformNative.Broadcast();
}

float ASkidPawn::ArrowLengthForSpeed(float SpeedCmPerSec)
{
	return ArrowBaseLength + ArrowPerSpeed * FMath::Max(0.f, SpeedCmPerSec);
}

bool ASkidPawn::ArrowVisibleForSpeed(float SpeedCmPerSec)
{
	return SpeedCmPerSec >= ArrowMinSpeed;
}

float ASkidPawn::ArrowYawForVelocity(FVector2D Velocity)
{
	return FMath::RadiansToDegrees(FMath::Atan2(Velocity.Y, Velocity.X));
}

float ASkidPawn::GetVelocityArrowLength() const
{
	return ArrowLengthForSpeed(SkidMovement ? SkidMovement->GetSpeed() : 0.f);
}

bool ASkidPawn::IsVelocityArrowVisible() const
{
	return ArrowVisibleForSpeed(SkidMovement ? SkidMovement->GetSpeed() : 0.f);
}

void ASkidPawn::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (VisualRoot && SkidMovement)
	{
		VisualRoot->SetWorldLocationAndRotation(SkidMovement->GetPresentationLocation(), FRotator(0.f, SkidMovement->GetPresentationHeadingDeg(), 0.f));
	}
	UpdateVelocityArrow();
}

void ASkidPawn::UpdateVelocityArrow()
{
	if (!SkidMovement || !VelocityShaft || !VelocityHead)
	{
		return;
	}

	const FVector2D Velocity = SkidMovement->GetSkidVelocity();
	const float Speed = Velocity.Size();
	const bool bVisible = ArrowVisibleForSpeed(Speed);
	VelocityShaft->SetVisibility(bVisible);
	VelocityHead->SetVisibility(bVisible);
	if (!bVisible)
	{
		return;
	}

	const float Length = ArrowLengthForSpeed(Speed);
	const float Yaw = ArrowYawForVelocity(Velocity);
	const FVector Dir(FMath::Cos(FMath::DegreesToRadians(Yaw)), FMath::Sin(FMath::DegreesToRadians(Yaw)), 0.f);
	const FVector Base = GetPresentationLocation() + FVector(0.f, 0.f, ArrowLift);
	const FRotator ArrowRotation(90.f, Yaw, 0.f);

	// Cylinder and cone are 100 cm tall on their local Z; pitch 90 lays them along +X, yaw points them along velocity.
	VelocityShaft->SetWorldLocationAndRotation(Base + Dir * (Length * 0.5f), ArrowRotation);
	VelocityShaft->SetWorldScale3D(FVector(0.08f, 0.08f, Length / 100.f));
	VelocityHead->SetWorldLocationAndRotation(Base + Dir * (Length + HeadLength * 0.5f), ArrowRotation);
	VelocityHead->SetWorldScale3D(FVector(0.25f, 0.25f, HeadLength / 100.f));
}
