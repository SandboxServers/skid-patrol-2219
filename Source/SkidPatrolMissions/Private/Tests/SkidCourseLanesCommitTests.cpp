// Skid Patrol 2219

#include "Misc/AutomationTest.h"
#include "SkidCourierRoute.h"
#include "SkidCourseLanes.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace SkidCommitTestSupport
{
	/** The same two-lane course as the classify tests: main channel on y = 0, service lane on y = 3,000 cm, 15 m half-width. */
	USkidCourierRoute* MakeRoute()
	{
		USkidCourierRoute* Route = NewObject<USkidCourierRoute>(GetTransientPackage());
		Route->AddToRoot();
		Route->PathCm = {FVector2D(0.f, 0.f), FVector2D(130000.f, 0.f)};
		Route->MainChannelPlayerPathCm = {FVector2D(0.f, 0.f), FVector2D(130000.f, 0.f)};
		Route->ServiceLanePlayerPathCm = {FVector2D(0.f, 3000.f), FVector2D(130000.f, 3000.f)};
		Route->PlayerLaneHalfWidthCm = 1500.f;
		Route->GateA = FVector2D(129000.f, -1500.f);
		Route->GateB = FVector2D(129000.f, 1500.f);
		Route->ParSeconds = 50.f;
		return Route;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCourseLanesCommitMainChannel, "SkidPatrol.Missions.Lanes.Commit.MainChannel", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCourseLanesCommitMainChannel::RunTest(const FString& Parameters)
{
	USkidCourierRoute* Route = SkidCommitTestSupport::MakeRoute();
	TestEqual(TEXT("a skid on the main channel is committed to main"),
		FSkidCourseLanes::CommittedBranch(FVector2D(50000.f, 0.f), *Route), FSkidCourseLanes::MainChannel);
	TestEqual(TEXT("a skid inside the main half-width is committed to main"),
		FSkidCourseLanes::CommittedBranch(FVector2D(50000.f, 1000.f), *Route), FSkidCourseLanes::MainChannel);
	TestEqual(TEXT("the lane edge tie goes to main, as in the classifier"),
		FSkidCourseLanes::CommittedBranch(FVector2D(50000.f, 1500.f), *Route), FSkidCourseLanes::MainChannel);
	Route->RemoveFromRoot();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCourseLanesCommitServiceLane, "SkidPatrol.Missions.Lanes.Commit.ServiceLane", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCourseLanesCommitServiceLane::RunTest(const FString& Parameters)
{
	USkidCourierRoute* Route = SkidCommitTestSupport::MakeRoute();
	TestEqual(TEXT("a skid on the service lane is committed to service"),
		FSkidCourseLanes::CommittedBranch(FVector2D(50000.f, 3000.f), *Route), FSkidCourseLanes::ServiceLane);
	TestEqual(TEXT("a skid inside the service half-width is committed to service"),
		FSkidCourseLanes::CommittedBranch(FVector2D(50000.f, 2000.f), *Route), FSkidCourseLanes::ServiceLane);
	Route->RemoveFromRoot();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCourseLanesCommitNone, "SkidPatrol.Missions.Lanes.Commit.None", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCourseLanesCommitNone::RunTest(const FString& Parameters)
{
	USkidCourierRoute* Route = SkidCommitTestSupport::MakeRoute();
	TestEqual(TEXT("beyond the service lane's edge is no commitment"),
		FSkidCourseLanes::CommittedBranch(FVector2D(50000.f, 6000.f), *Route), FSkidCourseLanes::NoLane);
	TestEqual(TEXT("well south of the main channel is no commitment"),
		FSkidCourseLanes::CommittedBranch(FVector2D(50000.f, -5000.f), *Route), FSkidCourseLanes::NoLane);
	TestNotEqual(TEXT("no commitment is never the courier's lane"),
		FSkidCourseLanes::CommittedBranch(FVector2D(50000.f, 6000.f), *Route), FSkidCourseLanes::CourierLane);
	Route->RemoveFromRoot();
	return true;
}

#endif
