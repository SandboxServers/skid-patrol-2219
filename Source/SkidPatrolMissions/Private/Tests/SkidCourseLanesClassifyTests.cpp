// Skid Patrol 2219

#include "Misc/AutomationTest.h"
#include "SkidCourierRoute.h"
#include "SkidCourseLanes.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace SkidLaneClassifyTestSupport
{
	/**
	 * A 1,300 m course along +X. The main channel runs on y = 0 and the service lane on y = 3,000 cm (30 m apart), so
	 * the half-width of 1,500 cm (15 m) puts a shooter at y = 1,500 exactly on both lanes' edge: a tie.
	 */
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCourseLanesClassifyMainChannel, "SkidPatrol.Missions.CourseLanes.ClassifyMainChannel", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCourseLanesClassifyMainChannel::RunTest(const FString& Parameters)
{
	USkidCourierRoute* Route = SkidLaneClassifyTestSupport::MakeRoute();
	TestEqual(TEXT("a shooter on the main channel is in lane 0"),
		FSkidCourseLanes::ClassifyShooterLane(FVector2D(50000.f, 0.f), *Route), FSkidCourseLanes::MainChannel);
	TestEqual(TEXT("a shooter a metre off the main channel is still in lane 0"),
		FSkidCourseLanes::ClassifyShooterLane(FVector2D(50000.f, 100.f), *Route), FSkidCourseLanes::MainChannel);
	TestEqual(TEXT("a tie on the lane edge goes to the main channel"),
		FSkidCourseLanes::ClassifyShooterLane(FVector2D(50000.f, 1500.f), *Route), FSkidCourseLanes::MainChannel);
	Route->RemoveFromRoot();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCourseLanesClassifyServiceLane, "SkidPatrol.Missions.CourseLanes.ClassifyServiceLane", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCourseLanesClassifyServiceLane::RunTest(const FString& Parameters)
{
	USkidCourierRoute* Route = SkidLaneClassifyTestSupport::MakeRoute();
	TestEqual(TEXT("a shooter on the service lane is in lane 2"),
		FSkidCourseLanes::ClassifyShooterLane(FVector2D(50000.f, 3000.f), *Route), FSkidCourseLanes::ServiceLane);
	TestEqual(TEXT("a shooter inside the service half-width is in lane 2"),
		FSkidCourseLanes::ClassifyShooterLane(FVector2D(50000.f, 2000.f), *Route), FSkidCourseLanes::ServiceLane);
	Route->RemoveFromRoot();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCourseLanesClassifyOutsideIsNoLane, "SkidPatrol.Missions.CourseLanes.ClassifyOutsideIsNoLane", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCourseLanesClassifyOutsideIsNoLane::RunTest(const FString& Parameters)
{
	USkidCourierRoute* Route = SkidLaneClassifyTestSupport::MakeRoute();
	TestEqual(TEXT("beyond the service lane's edge is no lane"),
		FSkidCourseLanes::ClassifyShooterLane(FVector2D(50000.f, 6000.f), *Route), FSkidCourseLanes::NoLane);
	TestEqual(TEXT("well south of the main channel is no lane"),
		FSkidCourseLanes::ClassifyShooterLane(FVector2D(50000.f, -5000.f), *Route), FSkidCourseLanes::NoLane);
	TestNotEqual(TEXT("no lane never matches the courier's lane"),
		FSkidCourseLanes::ClassifyShooterLane(FVector2D(50000.f, 6000.f), *Route), FSkidCourseLanes::CourierLane);
	Route->RemoveFromRoot();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCourseLanesDistanceToPolyline, "SkidPatrol.Missions.CourseLanes.DistanceToPolyline", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCourseLanesDistanceToPolyline::RunTest(const FString& Parameters)
{
	const TArray<FVector2D> Segment = {FVector2D(0.f, 0.f), FVector2D(10.f, 0.f)};
	TestEqual(TEXT("a point above the middle is measured straight down"),
		FSkidCourseLanes::DistanceToPolylineCm(FVector2D(5.f, 5.f), Segment), 5.f, 1e-3f);
	TestEqual(TEXT("a point past the end is measured to the end"),
		FSkidCourseLanes::DistanceToPolylineCm(FVector2D(13.f, 4.f), Segment), 5.f, 1e-3f);
	TestEqual(TEXT("a single point is a degenerate polyline"),
		FSkidCourseLanes::DistanceToPolylineCm(FVector2D(3.f, 4.f), {FVector2D(0.f, 0.f)}), 5.f, 1e-3f);
	TestEqual(TEXT("the nearer segment of a bent polyline wins"),
		FSkidCourseLanes::DistanceToPolylineCm(FVector2D(12.f, 2.f), {FVector2D(0.f, 0.f), FVector2D(10.f, 0.f), FVector2D(10.f, 10.f)}), 2.f, 1e-3f);
	TestTrue(TEXT("an empty polyline is infinitely far"),
		FSkidCourseLanes::DistanceToPolylineCm(FVector2D(0.f, 0.f), {}) > 1e9f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCourseLanesSeparation, "SkidPatrol.Missions.CourseLanes.Separation", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCourseLanesSeparation::RunTest(const FString& Parameters)
{
	USkidCourierRoute* Route = SkidLaneClassifyTestSupport::MakeRoute();

	// The default courier lane is PathCm, which runs on the main channel: no separation.
	TestEqual(TEXT("a courier on the main channel has no separation"), FSkidCourseLanes::MinLateralSeparationCm(*Route), 0.f, 1.f);

	// A courier lane 15 m north of the main channel and 12 m north of the service lane, on the approach to the straight.
	Route->CourierLaneCm = {FVector2D(0.f, 15000.f), FVector2D(130000.f, 15000.f)};
	TestEqual(TEXT("separation is the nearest player lane, 12 m"), FSkidCourseLanes::MinLateralSeparationCm(*Route), 12000.f, 1.f);

	// The courier sits on the service lane for the final straight only: the check stops at the straight start.
	Route->CourierLaneCm = {FVector2D(0.f, 15000.f), FVector2D(95000.f, 15000.f), FVector2D(95000.f, 3000.f), FVector2D(130000.f, 3000.f)};
	TestEqual(TEXT("the straight is not checked, so the approach sets the separation"), FSkidCourseLanes::MinLateralSeparationCm(*Route), 12000.f, 1.f);

	// A courier that dips onto the service lane before the straight is caught between samples too.
	Route->CourierLaneCm = {FVector2D(0.f, 15000.f), FVector2D(50000.f, 3000.f), FVector2D(90000.f, 15000.f)};
	TestEqual(TEXT("a dip onto the service lane sets the separation to zero"), FSkidCourseLanes::MinLateralSeparationCm(*Route), 0.f, 1.f);

	Route->RemoveFromRoot();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCourierRouteLaneValidity, "SkidPatrol.Missions.Route.LaneValidity", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCourierRouteLaneValidity::RunTest(const FString& Parameters)
{
	USkidCourierRoute* Route = SkidLaneClassifyTestSupport::MakeRoute();
	FString Why;
	TestTrue(TEXT("a route with a 15 m half-width is valid"), Route->IsValidRoute(Why));

	Route->PlayerLaneHalfWidthCm = 0.f;
	TestFalse(TEXT("a zero half-width is rejected"), Route->IsValidRoute(Why));
	TestFalse(TEXT("the half-width rejection gives a reason"), Why.IsEmpty());

	Route->PlayerLaneHalfWidthCm = -10.f;
	TestFalse(TEXT("a negative half-width is rejected"), Route->IsValidRoute(Why));

	Route->PlayerLaneHalfWidthCm = 1500.f;
	Route->MarkerTransforms.SetNum(2);
	TestTrue(TEXT("two markers (fork and gate) are valid"), Route->IsValidRoute(Why));

	Route->MarkerTransforms.SetNum(3);
	TestFalse(TEXT("three markers are rejected"), Route->IsValidRoute(Why));

	Route->RemoveFromRoot();
	return true;
}

#endif
