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
	/** A shooter outside both player lanes. Never equals CourierLane, so it never matches the courier. */
	static constexpr int32 NoLane = -1;

	/** The lane a player's branch runs in. */
	static int32 LaneForBranch(ESkidCourseBranch Branch);

	/**
	 * True when a shot may count: the shooter shares the courier's lane, or the courier is on the final straight
	 * (CourierDistanceCm at or past StraightStartCm). The 60 m range is checked elsewhere.
	 */
	static bool ShotCounts(int32 ShooterLane, int32 CourierLaneIndex, float CourierDistanceCm, float StraightStartCm);

	/**
	 * The lane a shooter is in, from its position. The nearest player-path polyline within the route's half-width gives
	 * its lane (ties go to the main channel). Outside both, NoLane. Before the fork the two polylines may coincide, so a
	 * shooter there is in a player lane, which never equals CourierLane.
	 */
	static int32 ClassifyShooterLane(FVector2D ShooterCm, const USkidCourierRoute& Route);

	/**
	 * The lane a skid is committed to, for the playtest record: MainChannel or ServiceLane, or NoLane when the skid is in
	 * neither player lane. A pure reading of ClassifyShooterLane, so it never returns CourierLane.
	 */
	static int32 CommittedBranch(FVector2D SkidCm, const USkidCourierRoute& Route);

	/** Shortest distance from P to the polyline Line. A single point is a degenerate polyline. Empty gives a very large distance. */
	static float DistanceToPolylineCm(FVector2D P, const TArray<FVector2D>& Line);

	/**
	 * Smallest distance from the courier's lane, sampled every metre of arc length up to the final-straight start, to
	 * either player centreline (error at most half a metre). Uses CourierLaneCm, or PathCm when that is empty. Returns
	 * zero when a polyline needed for the check is missing. Authoring-time check: not called per frame.
	 */
	static float MinLateralSeparationCm(const USkidCourierRoute& Route);
};
