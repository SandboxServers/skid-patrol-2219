// Skid Patrol 2219

#include "SkidCourseLanes.h"

int32 FSkidCourseLanes::LaneForBranch(ESkidCourseBranch Branch)
{
	return Branch == ESkidCourseBranch::MainChannel ? MainChannel : ServiceLane;
}

bool FSkidCourseLanes::ShotCounts(int32 ShooterLane, int32 CourierLaneIndex, float CourierDistanceCm, float StraightStartCm)
{
	if (ShooterLane == CourierLaneIndex)
	{
		return true;
	}
	return CourierDistanceCm >= StraightStartCm;
}
