// Skid Patrol 2219

#include "SkidPracticeDrone.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	constexpr float DroneRadius = 100.f;
	constexpr float HitFlashSeconds = 0.08f;
	constexpr float RippleDurationSeconds = 0.3f;
	constexpr float SparkDurationSeconds = 0.15f;
	constexpr float KickDurationSeconds = 0.1f;
	constexpr float KickMaxCm = 10.f;
	constexpr float BurstDurationSeconds = 0.5f;

	const FLinearColor BodyColor(0.35f, 0.35f, 0.4f);
	const FLinearColor ShieldHitColor(0.7f, 1.f, 1.f);
	const FLinearColor ArmourHitColor(1.f, 0.55f, 0.15f);
	const FLinearColor RippleColor(0.4f, 0.95f, 1.f);
	const FLinearColor SparkColor(1.f, 0.9f, 0.5f);
	const FLinearColor BurstColor(1.f, 0.8f, 0.4f);

	UMaterialInstanceDynamic* ResolveDynamic(UStaticMeshComponent* Mesh, TObjectPtr<UMaterialInstanceDynamic>& Slot)
	{
		if (!Slot && Mesh)
		{
			Slot = Mesh->CreateAndSetMaterialInstanceDynamic(0);
		}
		return Slot;
	}

	void SetColor(UMaterialInstanceDynamic* Material, const FLinearColor& Color)
	{
		if (Material)
		{
			Material->SetVectorParameterValue(TEXT("Color"), Color);
		}
	}
}

ASkidPracticeDrone::ASkidPracticeDrone()
{
	PrimaryActorTick.bCanEverTick = true;
	DamageSpec = FSkidPracticeDroneModel::DefaultSpec();
	Model.Init(DamageSpec);

	// Collision is a world-dynamic sphere that blocks everything, so the gun's object trace can find it.
	CollisionRoot = CreateDefaultSubobject<USphereComponent>(TEXT("CollisionRoot"));
	CollisionRoot->InitSphereRadius(DroneRadius);
	CollisionRoot->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	CollisionRoot->SetCollisionObjectType(ECC_WorldDynamic);
	CollisionRoot->SetCollisionResponseToAllChannels(ECR_Block);
	RootComponent = CollisionRoot;

	ConstructorHelpers::FObjectFinder<UStaticMesh> SphereMesh(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderMesh(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	ConstructorHelpers::FObjectFinder<UMaterialInterface> BaseMaterial(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));

	auto MakeVisual = [this, &BaseMaterial](const TCHAR* Name, UStaticMesh* Mesh) -> UStaticMeshComponent*
	{
		UStaticMeshComponent* Visual = CreateDefaultSubobject<UStaticMeshComponent>(Name);
		Visual->SetupAttachment(CollisionRoot);
		Visual->SetCollisionEnabled(ECollisionEnabled::NoCollision);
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

	// Basic sphere has radius 50, so scale 2 gives the 100 cm collision radius.
	BodyMesh = MakeVisual(TEXT("BodyMesh"), SphereMesh.Object);
	BodyMesh->SetRelativeScale3D(FVector(2.f));

	ShieldMesh = MakeVisual(TEXT("ShieldMesh"), SphereMesh.Object);
	ShieldMesh->SetRelativeScale3D(FVector(2.4f));

	// A flat cylinder reads as a ring when it expands.
	RippleMesh = MakeVisual(TEXT("RippleMesh"), CylinderMesh.Object);
	RippleMesh->SetRelativeScale3D(FVector(2.f, 2.f, 0.02f));
	RippleMesh->SetVisibility(false);

	SparkMesh = MakeVisual(TEXT("SparkMesh"), SphereMesh.Object);
	SparkMesh->SetRelativeScale3D(FVector(0.4f));
	SparkMesh->SetRelativeLocation(FVector(90.f, 0.f, 0.f));
	SparkMesh->SetVisibility(false);

	BurstMesh = MakeVisual(TEXT("BurstMesh"), SphereMesh.Object);
	BurstMesh->SetRelativeScale3D(FVector(2.f));
	BurstMesh->SetVisibility(false);
}

FVector2D ASkidPracticeDrone::GetShotTargetPositionCm() const
{
	const FVector Location = GetActorLocation();
	return FVector2D(Location.X, Location.Y);
}

float ASkidPracticeDrone::GetShotTargetRadiusCm() const
{
	return CollisionRoot ? CollisionRoot->GetScaledSphereRadius() : 0.f;
}

bool ASkidPracticeDrone::CanReceiveShot() const
{
	return !Model.IsDestroyed();
}

ESkidShotOutcome ASkidPracticeDrone::ReceiveShot(float Damage, FVector2D ShotDirection)
{
	const TOptional<ESkidCombatFeedback> Feedback = Model.ApplyHit(Damage);
	if (!Feedback.IsSet())
	{
		return ESkidShotOutcome::Ignored;
	}

	const FVector2D Dir = ShotDirection.IsNearlyZero() ? FVector2D(1.f, 0.f) : ShotDirection.GetSafeNormal();
	switch (Feedback.GetValue())
	{
	case ESkidCombatFeedback::ShieldHit:
		FlashSeconds = HitFlashSeconds;
		FlashColor = ShieldHitColor;
		RippleSeconds = RippleDurationSeconds;
		break;
	case ESkidCombatFeedback::ArmourHit:
		FlashSeconds = HitFlashSeconds;
		FlashColor = ArmourHitColor;
		SparkSeconds = SparkDurationSeconds;
		KickSeconds = KickDurationSeconds;
		KickDirection = Dir;
		break;
	case ESkidCombatFeedback::Destroyed:
		BurstSeconds = BurstDurationSeconds;
		OnDroneDestroyed.Broadcast();
		OnDroneDestroyedNative.Broadcast();
		break;
	default:
		break;
	}

	ApplyVisibility();
	switch (Feedback.GetValue())
	{
	case ESkidCombatFeedback::ShieldHit:
		return ESkidShotOutcome::ShieldHit;
	case ESkidCombatFeedback::ArmourHit:
		return ESkidShotOutcome::ArmourHit;
	case ESkidCombatFeedback::Destroyed:
		return ESkidShotOutcome::Destroyed;
	default:
		return ESkidShotOutcome::Ignored;
	}
}

void ASkidPracticeDrone::StepFixed(float DeltaSeconds)
{
	Model.Step(DeltaSeconds);
	ApplyVisibility();
}

void ASkidPracticeDrone::BeginPlay()
{
	Super::BeginPlay();
	AdoptDamageSpec();
}

void ASkidPracticeDrone::PostLoad()
{
	Super::PostLoad();
	AdoptDamageSpec();
}

#if WITH_EDITOR
void ASkidPracticeDrone::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);
	AdoptDamageSpec();
}
#endif

void ASkidPracticeDrone::AdoptDamageSpec()
{
	Model.Init(DamageSpec);
	ApplyVisibility();
}

void ASkidPracticeDrone::PlaceAtHover(float HoverZ)
{
	const FVector Here = GetActorLocation();
	SetActorLocation(FVector(Here.X, Here.Y, HoverZ));
	bPlacedAtHover = true;
}

void ASkidPracticeDrone::ResetDrone()
{
	AdoptDamageSpec();
	ClearVisuals();
	ApplyVisibility();
}

bool ASkidPracticeDrone::HasLiveVisuals() const
{
	return FlashSeconds > 0.f || RippleSeconds > 0.f || SparkSeconds > 0.f || BurstSeconds > 0.f || KickSeconds > 0.f || KickOffsetCm != 0.f;
}

float ASkidPracticeDrone::GetKickOffsetCm() const
{
	return KickOffsetCm;
}

void ASkidPracticeDrone::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	UpdateVisuals(DeltaSeconds);
}

void ASkidPracticeDrone::ApplyVisibility()
{
	// The wreck is visible for WreckSeconds after the kill, then the drone is gone and takes no hits.
	const bool bShown = !Model.IsDestroyed() || Model.IsWreckVisible();
	const bool bShieldUp = bShown && Model.Damage.Shield > 0.f;
	if (BodyMesh)
	{
		BodyMesh->SetVisibility(bShown);
	}
	if (ShieldMesh)
	{
		ShieldMesh->SetVisibility(bShieldUp);
	}
	SetActorEnableCollision(bShown);
}

void ASkidPracticeDrone::UpdateVisuals(float DeltaSeconds)
{
	FlashSeconds = FMath::Max(0.f, FlashSeconds - DeltaSeconds);
	RippleSeconds = FMath::Max(0.f, RippleSeconds - DeltaSeconds);
	SparkSeconds = FMath::Max(0.f, SparkSeconds - DeltaSeconds);
	BurstSeconds = FMath::Max(0.f, BurstSeconds - DeltaSeconds);
	KickSeconds = FMath::Max(0.f, KickSeconds - DeltaSeconds);

	// Body flashes toward the hit's colour, then returns to its base colour.
	const float FlashAlpha = FlashSeconds / HitFlashSeconds;
	SetColor(ResolveDynamic(BodyMesh, BodyMaterial), FMath::Lerp(BodyColor, FlashColor, FlashAlpha));

	// Shield ripple: expands from the shell and fades.
	if (RippleMesh)
	{
		const float RippleT = 1.f - RippleSeconds / RippleDurationSeconds;
		RippleMesh->SetVisibility(RippleSeconds > 0.f);
		RippleMesh->SetRelativeScale3D(FVector(2.f + 2.f * RippleT, 2.f + 2.f * RippleT, 0.02f));
		SetColor(ResolveDynamic(RippleMesh, RippleMaterial), RippleColor);
	}

	// Armour sparks sit at the impact side and last a short time.
	if (SparkMesh)
	{
		SparkMesh->SetVisibility(SparkSeconds > 0.f);
		SetColor(ResolveDynamic(SparkMesh, SparkMaterial), SparkColor);
	}

	// Destruction burst: expands and fades over its duration.
	if (BurstMesh)
	{
		const float BurstT = 1.f - BurstSeconds / BurstDurationSeconds;
		BurstMesh->SetVisibility(BurstSeconds > 0.f);
		BurstMesh->SetRelativeScale3D(FVector(2.f + 3.f * BurstT));
		SetColor(ResolveDynamic(BurstMesh, BurstMaterial), BurstColor);
	}

	// Kick-back: at most 10 cm, decaying to zero over the kick duration.
	KickOffsetCm = KickMaxCm * (KickSeconds / KickDurationSeconds);
	if (BodyMesh)
	{
		const FVector Offset(KickDirection.X * KickOffsetCm, KickDirection.Y * KickOffsetCm, 0.f);
		BodyMesh->SetRelativeLocation(Offset);
	}
}

void ASkidPracticeDrone::ClearVisuals()
{
	FlashSeconds = 0.f;
	RippleSeconds = 0.f;
	SparkSeconds = 0.f;
	BurstSeconds = 0.f;
	KickSeconds = 0.f;
	KickOffsetCm = 0.f;
	KickDirection = FVector2D(1.f, 0.f);
	FlashColor = FLinearColor::White;
	UpdateVisuals(0.f);
}
