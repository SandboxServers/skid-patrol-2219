// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SkidCourierRouteFollower.h"
#include "SkidPracticeDroneModel.h"
#include "SkidShotTarget.h"
#include "SkidCourier.generated.h"

class UStaticMesh;
class UStaticMeshComponent;
class USphereComponent;
class USkidCourierRoute;

/** The lane cue the courier shows. LaneLocked before the final straight, ClearToFire from its start on. */
enum class ESkidLaneCue : uint8
{
	LaneLocked,
	ClearToFire
};

/**
 * The Choir courier the skid intercepts. It flies its route on the run's fixed step and takes shots as a shot target.
 * It has no shield regen, no AI and no dodging. Its own state is the damage model and the follower; the run component
 * owns the objective and decides when the run ends.
 *
 * Gameplay runs only from StepFixed and the combat's hits. Tick is visuals only (the lane cue pulse).
 */
UCLASS(Blueprintable)
class SKIDPATROL_API ASkidCourier : public AActor, public ISkidShotTarget
{
	GENERATED_BODY()

public:
	ASkidCourier();

	static constexpr float DefaultLaneLockedPulsePeriodSeconds = 1.2f;
	static constexpr float DefaultClearToFirePulsePeriodSeconds = 0.4f;

	/** Pulse period for the locked cue. Clear is faster, so the two read apart. Presentation only. */
	UPROPERTY(EditAnywhere, Category = "Courier", meta = (ClampMin = "0.01"))
	float LaneLockedPulsePeriodSeconds = DefaultLaneLockedPulsePeriodSeconds;

	/** Pulse period for the clear-to-fire cue. Presentation only. */
	UPROPERTY(EditAnywhere, Category = "Courier", meta = (ClampMin = "0.01"))
	float ClearToFirePulsePeriodSeconds = DefaultClearToFirePulsePeriodSeconds;

	/** Icon shown for the locked cue. Optional; the placeholder shape shows when unset. */
	UPROPERTY(EditAnywhere, Category = "Courier")
	TSoftObjectPtr<UStaticMesh> LaneLockedIconMesh;

	/** Icon shown for the clear-to-fire cue. Optional; the placeholder shape shows when unset. */
	UPROPERTY(EditAnywhere, Category = "Courier")
	TSoftObjectPtr<UStaticMesh> ClearToFireIconMesh;

	/**
	 * Puts the same actor back at the start of Route with full health, not halted, and both native events re-armed.
	 * The start is path index 0, which the route defines as StartLeadCm ahead of the skid's start. HoverZ is the skid's
	 * hover height, so the courier flies at the same height.
	 */
	void ResetCourier(const USkidCourierRoute& Route, float HoverZ);

	/**
	 * Advances the follower one fixed step and tests the gate. Called by the run component, never by Tick. A
	 * destroyed or halted courier does not move, and the gate is not tested while it is still.
	 */
	void StepFixed(float DeltaSeconds);

	/** Stops the courier where it is. Shots are ignored after this. The run component calls it when a run ends. */
	UFUNCTION(BlueprintCallable, Category = "Courier")
	void Halt();

	UFUNCTION(BlueprintPure, Category = "Courier")
	bool IsHalted() const { return bHalted; }

	/** True once the courier has been destroyed in this life. */
	UFUNCTION(BlueprintPure, Category = "Courier")
	bool IsStopped() const { return bStopped; }

	UFUNCTION(BlueprintPure, Category = "Courier")
	float GetDistanceCm() const { return Follower.GetDistanceCm(); }

	/** True once the courier's distance reaches the route's final straight. */
	UFUNCTION(BlueprintPure, Category = "Courier")
	bool IsOnFinalStraight() const;

	/** The current cue. Set on Tick from the distance. */
	ESkidLaneCue GetShownLaneCue() const { return ShownLaneCue; }

	/** Fires once per life, when the courier is destroyed. */
	FSimpleMulticastDelegate OnCourierStoppedNative;
	/** Fires once per life, when the courier's track crosses the gate segment. */
	FSimpleMulticastDelegate OnGateCrossedNative;

	/** LaneLocked before the final straight, ClearToFire at its start and after it. Pure. */
	static ESkidLaneCue LaneCueFor(float DistanceCm, float StraightStartCm);

	/** A steady pulse in [0,1] for a cue, periodic in Seconds. Pure. */
	static float LaneCuePulse(ESkidLaneCue Cue, double Seconds, double LockedPeriodSeconds = DefaultLaneLockedPulsePeriodSeconds, double ClearPeriodSeconds = DefaultClearToFirePulsePeriodSeconds);

	virtual void Tick(float DeltaSeconds) override;

	// ISkidShotTarget
	virtual FVector2D GetShotTargetPositionCm() const override;
	virtual float GetShotTargetRadiusCm() const override;
	virtual bool CanReceiveShot() const override;
	virtual ESkidShotOutcome ReceiveShot(float Damage, FVector2D ShotDirection) override;
	virtual bool IsLaneGated() const override { return true; }
	virtual int32 GetShotLane() const override;
	virtual float GetShotLaneDistanceCm() const override { return Follower.GetDistanceCm(); }

	/** The live damage model. Tests read it. */
	const FSkidPracticeDroneModel& GetModel() const { return Model; }

private:
	void Stop();
	void ApplyLaneCue(ESkidLaneCue Cue);

	UPROPERTY(VisibleAnywhere, Category = "Courier")
	TObjectPtr<USphereComponent> CollisionRoot;

	UPROPERTY(VisibleAnywhere, Category = "Courier")
	TObjectPtr<UStaticMeshComponent> BodyMesh;

	UPROPERTY(VisibleAnywhere, Category = "Courier")
	TObjectPtr<UStaticMeshComponent> LaneCueMesh;

	FSkidPracticeDroneModel Model;
	FSkidCourierRouteFollower Follower;
	TWeakObjectPtr<const USkidCourierRoute> Route;
	float HoverZCm = 0.f;
	bool bHalted = false;
	bool bStopped = false;
	bool bGateCrossed = false;
	float StraightStartCm = 0.f;
	ESkidLaneCue ShownLaneCue = ESkidLaneCue::LaneLocked;
	bool bCueShown = false;
	float VisualSeconds = 0.f;
};
