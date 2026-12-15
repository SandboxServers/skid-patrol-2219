// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "SkidPawn.generated.h"

class USphereComponent;
class UStaticMeshComponent;
class UMaterialInstanceDynamic;
class USkidHoverMovementComponent;

/** The patrol skid: a 100 cm hover sphere, a cyan blockout, an orange nose marker and a separate velocity arrow. */
UCLASS()
class SKIDPATROLSKID_API ASkidPawn : public APawn
{
	GENERATED_BODY()

public:
	ASkidPawn();

	UFUNCTION(BlueprintPure, Category = "Skid")
	USkidHoverMovementComponent* GetSkidMovement() const { return SkidMovement; }

	/** Forwards held input to the movement component. Called from the player controller each tick. */
	UFUNCTION(BlueprintCallable, Category = "Skid")
	void SetSkidInput(float Throttle, float Steer, bool bBoostDrift);

	/** One reset per call. Resets in place: location and heading kept, velocity zeroed. */
	UFUNCTION(BlueprintCallable, Category = "Skid")
	void RequestReset();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Skid")
	int32 ResetCount = 0;

	UFUNCTION(BlueprintPure, Category = "Skid")
	float GetVelocityArrowLength() const;

	UFUNCTION(BlueprintPure, Category = "Skid")
	bool IsVelocityArrowVisible() const;

	/** Pure: arrow length in cm for a speed in cm/s. */
	static float ArrowLengthForSpeed(float SpeedCmPerSec);
	/** Pure: the arrow is hidden below this speed in cm/s. */
	static bool ArrowVisibleForSpeed(float SpeedCmPerSec);
	/** Pure: yaw in degrees of the arrow for a velocity. */
	static float ArrowYawForVelocity(FVector2D Velocity);

	static constexpr float ArrowMinSpeed = 50.f;
	static constexpr float ArrowBaseLength = 100.f;
	static constexpr float ArrowPerSpeed = 0.15f;

	static FLinearColor NoseColor() { return FLinearColor(1.f, 0.45f, 0.f); }
	static FLinearColor BodyColor() { return FLinearColor(0.f, 0.85f, 1.f); }
	static FLinearColor ArrowColor() { return FLinearColor(1.f, 0.f, 1.f); }

	virtual void Tick(float DeltaSeconds) override;

protected:
	virtual void BeginPlay() override;

private:
	void UpdateVelocityArrow();

	UPROPERTY(VisibleAnywhere, Category = "Skid")
	TObjectPtr<USphereComponent> CollisionRoot;

	UPROPERTY(VisibleAnywhere, Category = "Skid")
	TObjectPtr<UStaticMeshComponent> Body;

	UPROPERTY(VisibleAnywhere, Category = "Skid")
	TObjectPtr<UStaticMeshComponent> NoseTaper;

	UPROPERTY(VisibleAnywhere, Category = "Skid")
	TObjectPtr<UStaticMeshComponent> NoseMarker;

	UPROPERTY(VisibleAnywhere, Category = "Skid")
	TObjectPtr<UStaticMeshComponent> VelocityShaft;

	UPROPERTY(VisibleAnywhere, Category = "Skid")
	TObjectPtr<UStaticMeshComponent> VelocityHead;

	UPROPERTY(VisibleAnywhere, Category = "Skid")
	TObjectPtr<USkidHoverMovementComponent> SkidMovement;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> BodyMaterial;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> NoseMaterial;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> ArrowMaterial;
};
