// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "SkidCourierRoute.h"
#include "SkidWayfindingCues.h"
#include "SkidGateMarker.generated.h"

class UStaticMeshComponent;

/**
 * A static, truthful marker at the fork and at the gate. It shows the courier's true branch as a chevron, with a
 * pulsing ring. It ticks visuals only: no collision, no gameplay state, no pointers into the run.
 */
UCLASS(Blueprintable)
class SKIDPATROL_API ASkidGateMarker : public AActor
{
	GENERATED_BODY()

public:
	ASkidGateMarker();

	/** Places the marker and turns its chevron toward the branch. Shows the courier's real branch, never a guess. */
	void Configure(ESkidCourseBranch Branch, const FTransform& At);

	/** A steady pulse in [0,1], periodic in Seconds. Pure. */
	static float PulseIntensity(double Seconds, double PeriodSeconds = SkidWayfindingCues::PulseCue().PulsePeriodSeconds);

	/** The chevron's yaw in degrees, relative to the marker. Pure. */
	static float ChevronYawFor(ESkidCourseBranch Branch);

	UFUNCTION(BlueprintPure, Category = "Marker")
	ESkidCourseBranch GetShownBranch() const { return ShownBranch; }

	/** The chevron's yaw as placed, in degrees. Tests read it. */
	float GetChevronYawDeg() const;

	/** Seconds between pulses of the ring. Defaults to the pulse cue's period. */
	UPROPERTY(EditAnywhere, Category = "Marker", meta = (ClampMin = "0.01"))
	float PulsePeriodSeconds = SkidWayfindingCues::PulseCue().PulsePeriodSeconds;

	virtual void Tick(float DeltaSeconds) override;

private:
	UPROPERTY(VisibleAnywhere, Category = "Marker")
	TObjectPtr<UStaticMeshComponent> ChevronMesh;

	UPROPERTY(VisibleAnywhere, Category = "Marker")
	TObjectPtr<UStaticMeshComponent> RingMesh;

	ESkidCourseBranch ShownBranch = ESkidCourseBranch::MainChannel;
	float VisualSeconds = 0.f;
};
