// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"
#include "SkidCourierRoute.h"

/**
 * The intercept's lane rule (owner decisions 1 and 2). The courier flies its own lane, apart from both player lanes, so
 * a player can only hit it on the final straight unless the player shares its lane. Pure: no actors, no world.
 *
 * The range check is separate and is not part of this rule.
 */
struct SKIDPATROLMISSIONS_API FSkidCourseLanes
{
	static constexpr int32 MainChannel = 0;
	static constexpr int32 CourierLane = 1;
	static constexpr int32 ServiceLane = 2;

	/** The lane a player's branch runs in. */
	static int32 LaneForBranch(ESkidCourseBranch Branch);

	/**
	 * True when a shot may count: the shooter shares the courier's lane, or the courier is on the final straight
	 * (CourierDistanceCm at or past StraightStartCm). The 60 m range is checked elsewhere.
	 */
	static bool ShotCounts(int32 ShooterLane, int32 CourierLaneIndex, float CourierDistanceCm, float StraightStartCm);
};
