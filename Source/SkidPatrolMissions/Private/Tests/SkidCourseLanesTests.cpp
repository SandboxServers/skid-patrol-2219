// Skid Patrol 2219

#include "Misc/AutomationTest.h"
#include "SkidCourseLanes.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace SkidCourseLanesTestSupport
{
	/** Final-straight start for the 1,300 m course: 130,000 cm less the 35,000 cm straight. */
	constexpr float StraightStartCm = 95000.f;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCourseLanesBranchMapping, "SkidPatrol.Missions.CourseLanes.BranchMapping", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCourseLanesBranchMapping::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("main channel runs in lane 0"), FSkidCourseLanes::LaneForBranch(ESkidCourseBranch::MainChannel), 0);
	TestEqual(TEXT("service lane runs in lane 2"), FSkidCourseLanes::LaneForBranch(ESkidCourseBranch::ServiceLane), 2);
	TestTrue(TEXT("the courier's lane is apart from both player lanes"),
		FSkidCourseLanes::CourierLane != FSkidCourseLanes::MainChannel && FSkidCourseLanes::CourierLane != FSkidCourseLanes::ServiceLane);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCourseLanesSameLane, "SkidPatrol.Missions.CourseLanes.SameLane", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCourseLanesSameLane::RunTest(const FString& Parameters)
{
	// A shooter that shares the courier's lane counts at any distance, before the straight included.
	TestTrue(TEXT("same lane counts far from the straight"),
		FSkidCourseLanes::ShotCounts(FSkidCourseLanes::CourierLane, FSkidCourseLanes::CourierLane, 10000.f, SkidCourseLanesTestSupport::StraightStartCm));
	TestTrue(TEXT("same lane counts at the start"),
		FSkidCourseLanes::ShotCounts(FSkidCourseLanes::CourierLane, FSkidCourseLanes::CourierLane, 0.f, SkidCourseLanesTestSupport::StraightStartCm));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCourseLanesAdjacentLaneInRange, "SkidPatrol.Missions.CourseLanes.AdjacentLaneInRange", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCourseLanesAdjacentLaneInRange::RunTest(const FString& Parameters)
{
	// Both player lanes are adjacent to the courier's. Being within range does not make a shot count before the straight.
	TestFalse(TEXT("service lane in range does not count before the straight"),
		FSkidCourseLanes::ShotCounts(FSkidCourseLanes::ServiceLane, FSkidCourseLanes::CourierLane, 90000.f, SkidCourseLanesTestSupport::StraightStartCm));
	TestFalse(TEXT("main channel in range does not count just before the straight"),
		FSkidCourseLanes::ShotCounts(FSkidCourseLanes::MainChannel, FSkidCourseLanes::CourierLane, 94999.f, SkidCourseLanesTestSupport::StraightStartCm));
	TestFalse(TEXT("main channel does not count at the start"),
		FSkidCourseLanes::ShotCounts(FSkidCourseLanes::MainChannel, FSkidCourseLanes::CourierLane, 0.f, SkidCourseLanesTestSupport::StraightStartCm));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCourseLanesFinalStraight, "SkidPatrol.Missions.CourseLanes.FinalStraight", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCourseLanesFinalStraight::RunTest(const FString& Parameters)
{
	// On the straight every lane counts, and the start of the straight itself is on it.
	TestTrue(TEXT("service lane counts at the straight start"),
		FSkidCourseLanes::ShotCounts(FSkidCourseLanes::ServiceLane, FSkidCourseLanes::CourierLane, SkidCourseLanesTestSupport::StraightStartCm, SkidCourseLanesTestSupport::StraightStartCm));
	TestTrue(TEXT("main channel counts at the path end"),
		FSkidCourseLanes::ShotCounts(FSkidCourseLanes::MainChannel, FSkidCourseLanes::CourierLane, 130000.f, SkidCourseLanesTestSupport::StraightStartCm));
	return true;
}

#endif
