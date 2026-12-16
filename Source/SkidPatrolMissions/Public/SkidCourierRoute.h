// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "SkidCourierRoute.generated.h"

/** Which of the two player routes a lane is. */
UENUM(BlueprintType)
enum class ESkidCourseBranch : uint8
{
	MainChannel,
	ServiceLane
};

/**
 * Hand-authored binding for the courier's route, the fork and the gate. This is the single source for the fork and
 * gate positions; the false sign (issue 7) reuses it. Positions are 2D course coordinates in centimetres.
 */
UCLASS(BlueprintType)
class SKIDPATROLMISSIONS_API USkidCourierRoute : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	/** The courier's polyline. A spline bake is allowed in the editor; at runtime the path is points only. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Route")
	TArray<FVector2D> PathCm;

	/** The gate segment. "Crossed" means the courier's centre passes it. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Route")
	FVector2D GateA = FVector2D::ZeroVector;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Route")
	FVector2D GateB = FVector2D::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Route")
	FVector2D ForkCm = FVector2D::ZeroVector;

	/** The branch the courier flies. The gate marker reads this field. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Route")
	ESkidCourseBranch CourierBranch = ESkidCourseBranch::ServiceLane;

	/** Reference pilot paths, used to measure par and by the scripted tests. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Route")
	TArray<FVector2D> ServiceLanePlayerPathCm;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Route")
	TArray<FVector2D> MainChannelPlayerPathCm;

	/**
	 * Half-width in centimetres of a player lane. A shooter within this distance of a player-path polyline is in that
	 * lane; further out, in no lane. PROVISIONAL: 1500 (15 m), to be set on the authored route by playtest.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Route", meta = (ClampMin = "0"))
	float PlayerLaneHalfWidthCm = 1500.f;

	/**
	 * The courier's own lane centreline, used only by the authored separation check (at least 30 m from either player
	 * lane, provisional). Empty means PathCm is used. The courier's lane is its own geometry, never a player lane copy.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Route")
	TArray<FVector2D> CourierLaneCm;

	/** Indices into ServiceLanePlayerPathCm where the reference pilot holds boost-drift. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Route")
	int32 ServiceLaneDriftStartIndex = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Route")
	int32 ServiceLaneDriftEndIndex = 0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Route", meta = (ClampMin = "0"))
	float CruiseSpeedCmPerSec = 2000.f;
	/** How far ahead of the skid the courier starts. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Route", meta = (ClampMin = "0"))
	float StartLeadCm = 8000.f;

	/** Fork and gate markers. The default is one marker at the fork. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Route")
	TArray<FTransform> MarkerTransforms;

	/** Measured par in seconds, rounded up to a whole second. Zero means not yet measured, which is invalid. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Route", meta = (ClampMin = "0"))
	float ParSeconds = 0.f;

	/**
	 * Length of the final straight in centimetres, measured back from the path end. On the straight the courier can
	 * be shot from any lane (owner decision 2). The default is 350 m.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Route", meta = (ClampMin = "0"))
	float FinalStraightCm = 35000.f;

	/**
	 * Seconds the botched reference pilot stalls at the drift entry. PLACEHOLDER, pending playtest: 6.5 makes a botched
	 * service-lane run clear later than the clean run; below about 6 s it does not. Route data so it can be retuned here.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Route", meta = (ClampMin = "0"))
	float BotchedStallSeconds = 6.5f;

	/**
	 * Share of the approach to the fork (0 at the start, 1 at the fork) at which the false sign flips from the decoy
	 * branch to the true one. Must be above zero and below one. PROVISIONAL: 0.55, to be set by playtest.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Route", meta = (ClampMin = "0.01", ClampMax = "0.99"))
	float FalseSignFlipShare = 0.55f;

	/**
	 * The least time, in seconds, the flip must lead the fork when the skid flies at boost speed. Checked by tests
	 * against the boost speed. PROVISIONAL: 1.5 s.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Route", meta = (ClampMin = "0"))
	float FalseSignMinWarningSeconds = 1.5f;

	/**
	 * Lateral offset of the false sign from the fork, in centimetres, to the left of the path's direction at the fork.
	 * The default of 18 m keeps the sign outside a player lane (see PlayerLaneHalfWidthCm). PROVISIONAL.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Route")
	float FalseSignOffsetCm = 1800.f;

	/** Total length of PathCm in centimetres. */
	UFUNCTION(BlueprintPure, Category = "Route")
	float GetPathLengthCm() const;

	/** Distance along PathCm where the final straight starts: the path length less FinalStraightCm. */
	UFUNCTION(BlueprintPure, Category = "Route")
	float GetFinalStraightStartCm() const;

	/** Arc length along PathCm from its start to the point nearest ForkCm. Zero when the fork is at the start. */
	UFUNCTION(BlueprintPure, Category = "Route")
	float GetPathDistanceToForkCm() const;

	/**
	 * Approach progress for a point in course coordinates: its arc length along PathCm to the nearest path point, over
	 * the fork's arc length, clamped to [0,1]. When the fork has no arc length the result is 1 (already at the fork).
	 */
	float GetFalseSignProgress(FVector2D PositionCm) const;

	/**
	 * Seconds the flip leads the fork at SpeedCmPerSec: the unflipped share of the fork's arc length over the speed.
	 * Zero for a speed of zero or less.
	 */
	float GetFalseSignWarningSecondsAt(float SpeedCmPerSec) const;

	/**
	 * Where the false sign stands: at the fork, moved FalseSignOffsetCm to the left of the path's direction there, and
	 * turned to that direction. Z is zero (the floor).
	 */
	FTransform GetFalseSignTransform() const;

	/**
	 * Needs at least two points, a gate segment longer than zero, a final straight that is above zero and no longer
	 * than the path, a stall of zero or more, a player lane half-width above zero, a false sign flip share above zero
	 * and below one, zero to two markers, and par above zero. OutWhy names the first failure.
	 */
	bool IsValidRoute(FString& OutWhy) const;
};
