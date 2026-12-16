// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "SkidCourseLanes.h"
#include "SkidShotTarget.generated.h"

/** What a shot target did with one hit. Ignored covers a wreck, or a target that could not take the shot. */
enum class ESkidShotOutcome : uint8
{
	Ignored,
	ShieldHit,
	ArmourHit,
	Destroyed
};

UINTERFACE(MinimalAPI, meta = (CannotImplementInterfaceInBlueprint))
class USkidShotTarget : public UInterface
{
	GENERATED_BODY()
};

/**
 * Anything the skid's gun can hit: the practice drone, and the intercept courier. Native only. The combat component
 * asks the target for its position, whether it can take a shot, and whether a lane rule applies to it.
 */
class SKIDPATROL_API ISkidShotTarget
{
	GENERATED_BODY()

public:
	virtual FVector2D GetShotTargetPositionCm() const = 0;
	virtual float GetShotTargetRadiusCm() const = 0;
	/** False when halted or wrecked. A target that cannot take a shot is passed over without a cue. */
	virtual bool CanReceiveShot() const = 0;
	/** Applies one hit. Direction is the shot's ground direction, used for visuals only. */
	virtual ESkidShotOutcome ReceiveShot(float Damage, FVector2D ShotDirection) = 0;

	/** True when a shot must share the lane rule (FSkidCourseLanes::ShotCounts) before it damages the target. */
	virtual bool IsLaneGated() const { return false; }
	/** The lane the target sits in, for the lane rule. Only read when IsLaneGated. */
	virtual int32 GetShotLane() const { return FSkidCourseLanes::NoLane; }
	/** The target's distance along the course, in cm, for the final-straight test. Only read when IsLaneGated. */
	virtual float GetShotLaneDistanceCm() const { return 0.f; }
};
