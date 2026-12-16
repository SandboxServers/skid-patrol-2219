// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SkidDamageModel.h"
#include "SkidCombatFeedback.h"
#include "SkidPracticeDroneModel.h"
#include "SkidShotTarget.h"
#include "SkidPracticeDrone.generated.h"

class USphereComponent;
class UStaticMeshComponent;
class UMaterialInstanceDynamic;

/**
 * A stationary practice target with placeholder shapes. Gameplay lives in FSkidPracticeDroneModel; this actor adds
 * the collision, the hit visuals and the completion event. Visual timers advance in Tick and never touch gameplay.
 */
UCLASS()
class SKIDPATROL_API ASkidPracticeDrone : public AActor, public ISkidShotTarget
{
	GENERATED_BODY()

public:
	ASkidPracticeDrone();

	/** Shield and armour tuning. Applied on reset. */
	UPROPERTY(EditAnywhere, Category = "Drone")
	FSkidDamageSpec DamageSpec;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Drone")
	FSkidPracticeDroneModel Model;

	/** Fires once per life, on the killing hit. Issue 5's mission runtime binds here. */
	UPROPERTY(BlueprintAssignable, Category = "Drone")
	FOnDroneDestroyed OnDroneDestroyed;

	/** Native twin of OnDroneDestroyed, for tests and C++ listeners. */
	FSimpleMulticastDelegate OnDroneDestroyedNative;

	const FSkidDamageState& GetDamageState() const { return Model.Damage; }

	UFUNCTION(BlueprintPure, Category = "Drone")
	bool IsDestroyed() const { return Model.IsDestroyed(); }

	UFUNCTION(BlueprintPure, Category = "Drone")
	float GetWreckSecondsRemaining() const { return Model.WreckSecondsRemaining; }

	/** Applies one hit and raises its visual. Ignored for a hit on the wreck. Not lane-gated. */
	virtual ESkidShotOutcome ReceiveShot(float Damage, FVector2D ShotDirection) override;
	virtual FVector2D GetShotTargetPositionCm() const override;
	virtual float GetShotTargetRadiusCm() const override;
	virtual bool CanReceiveShot() const override;

	/** Advances the gameplay state by one fixed step. */
	void StepFixed(float DeltaSeconds);

	/** Fresh life and cleared visuals. The same actor is reused, so ten resets still leave one drone. */
	UFUNCTION(BlueprintCallable, Category = "Drone")
	void ResetDrone();

	/** True while any hit visual is still playing. */
	bool HasLiveVisuals() const;
	/** Current body offset from the kick-back, in cm. At most 10 cm. */
	float GetKickOffsetCm() const;

	virtual void Tick(float DeltaSeconds) override;
	virtual void BeginPlay() override;
	virtual void PostLoad() override;
#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif

	/**
	 * Copies DamageSpec into the model and starts a fresh life. Runs at load, edit and BeginPlay, so a placed or
	 * Blueprint drone with an edited DamageSpec uses that spec from the first hit.
	 */
	void AdoptDamageSpec();

	/** The spec the model is using. The HUD and tests read this, never DamageSpec directly. */
	const FSkidDamageSpec& GetDamageSpec() const { return Model.Spec; }

	/** Moves the drone to the skid's hover height, keeping its X and Y. Marks the drone placed. */
	void PlaceAtHover(float HoverZ);

	/** True once PlaceAtHover has run for this drone. Used to place a drone spawned before the hover plane was known. */
	bool IsPlacedAtHover() const { return bPlacedAtHover; }

private:
	void ApplyVisibility();
	void UpdateVisuals(float DeltaSeconds);
	void ClearVisuals();

	UPROPERTY(VisibleAnywhere, Category = "Drone")
	TObjectPtr<USphereComponent> CollisionRoot;
	UPROPERTY(VisibleAnywhere, Category = "Drone")
	TObjectPtr<UStaticMeshComponent> BodyMesh;
	UPROPERTY(VisibleAnywhere, Category = "Drone")
	TObjectPtr<UStaticMeshComponent> ShieldMesh;
	UPROPERTY(VisibleAnywhere, Category = "Drone")
	TObjectPtr<UStaticMeshComponent> RippleMesh;
	UPROPERTY(VisibleAnywhere, Category = "Drone")
	TObjectPtr<UStaticMeshComponent> SparkMesh;
	UPROPERTY(VisibleAnywhere, Category = "Drone")
	TObjectPtr<UStaticMeshComponent> BurstMesh;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> BodyMaterial;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> ShieldMaterial;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> RippleMaterial;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> SparkMaterial;
	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> BurstMaterial;

	// Presentation timers, in seconds remaining. Never read by gameplay.
	float FlashSeconds = 0.f;
	float RippleSeconds = 0.f;
	float SparkSeconds = 0.f;
	float BurstSeconds = 0.f;
	float KickSeconds = 0.f;
	FLinearColor FlashColor = FLinearColor::White;
	FVector2D KickDirection = FVector2D(1.f, 0.f);
	float KickOffsetCm = 0.f;
	bool bPlacedAtHover = false;
};
