// Skid Patrol 2219

#include "Misc/AutomationTest.h"
#include "SkidCourierRoute.h"
#include "SkidCourierRouteFollower.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace SkidRouteTestSupport
{
	/** A 1,300 m straight course, in centimetres, along +X. */
	TArray<FVector2D> SyntheticCourse()
	{
		return {FVector2D(0.f, 0.f), FVector2D(130000.f, 0.f)};
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCourierFollowerSpeed, "SkidPatrol.Missions.Route.FollowerSpeed", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCourierFollowerSpeed::RunTest(const FString& Parameters)
{
	const int32 Rates[4] = {30, 60, 120, 144};
	for (int32 Rate : Rates)
	{
		FSkidCourierRouteFollower Follower;
		Follower.Init(SkidRouteTestSupport::SyntheticCourse(), 2000.f);

		const float Dt = 1.f / Rate;
		int32 Steps = 0;
		while (Follower.GetDistanceCm() < 130000.f && Steps < 100000)
		{
			Follower.Step(Dt);
			++Steps;
		}
		const double Seconds = static_cast<double>(Steps) / Rate;
		TestTrue(FString::Printf(TEXT("%d FPS: reaches the end in 65 s within one step"), Rate), FMath::Abs(Seconds - 65.0) <= 1.0 / Rate + 1e-4);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCourierGateCrossing, "SkidPatrol.Missions.Route.GateCrossing", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCourierGateCrossing::RunTest(const FString& Parameters)
{
	const FVector2D GateA(-500.f, 0.f);
	const FVector2D GateB(500.f, 0.f);

	TestTrue(TEXT("a centre that passes through the gate crosses"), FSkidCourierRouteFollower::CrossedSegment(FVector2D(0.f, -10.f), FVector2D(0.f, 10.f), GateA, GateB));
	TestFalse(TEXT("a near miss beside the gate end does not cross"), FSkidCourierRouteFollower::CrossedSegment(FVector2D(600.f, -10.f), FVector2D(600.f, 10.f), GateA, GateB));
	TestFalse(TEXT("travel along the gate line does not cross"), FSkidCourierRouteFollower::CrossedSegment(FVector2D(-100.f, 0.f), FVector2D(100.f, 0.f), GateA, GateB));
	TestFalse(TEXT("a segment that stays on one side does not cross"), FSkidCourierRouteFollower::CrossedSegment(FVector2D(0.f, 10.f), FVector2D(0.f, 20.f), GateA, GateB));

	// Crossing counts once when the step lands exactly on the line, and the next step from that point does not count again.
	TestTrue(TEXT("a step that lands on the line counts"), FSkidCourierRouteFollower::CrossedSegment(FVector2D(0.f, -10.f), FVector2D(0.f, 0.f), GateA, GateB));
	TestFalse(TEXT("the following step from the line does not count again"), FSkidCourierRouteFollower::CrossedSegment(FVector2D(0.f, 0.f), FVector2D(0.f, 10.f), GateA, GateB));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCourierRouteValidity, "SkidPatrol.Missions.Route.Validity", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCourierRouteValidity::RunTest(const FString& Parameters)
{
	USkidCourierRoute* Route = NewObject<USkidCourierRoute>(GetTransientPackage());
	Route->AddToRoot();

	FString Why;
	Route->PathCm = SkidRouteTestSupport::SyntheticCourse();
	Route->GateA = FVector2D(129000.f, -1500.f);
	Route->GateB = FVector2D(129000.f, 1500.f);
	Route->ParSeconds = 50.f;
	TestTrue(TEXT("a complete route is valid"), Route->IsValidRoute(Why));

	Route->PathCm.Reset();
	TestFalse(TEXT("an empty path is rejected"), Route->IsValidRoute(Why));
	TestFalse(TEXT("the reason is given"), Why.IsEmpty());

	Route->PathCm = SkidRouteTestSupport::SyntheticCourse();
	Route->GateB = Route->GateA;
	TestFalse(TEXT("a zero gate is rejected"), Route->IsValidRoute(Why));

	Route->GateB = FVector2D(129000.f, 1500.f);
	Route->ParSeconds = 0.f;
	TestFalse(TEXT("par of zero is rejected"), Route->IsValidRoute(Why));

	Route->ParSeconds = -5.f;
	TestFalse(TEXT("negative par is rejected"), Route->IsValidRoute(Why));

	TestEqual(TEXT("path length sums the segments"), Route->GetPathLengthCm(), 130000.f);

	Route->RemoveFromRoot();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCourierFinalStraight, "SkidPatrol.Missions.Route.FinalStraight", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCourierFinalStraight::RunTest(const FString& Parameters)
{
	USkidCourierRoute* Route = NewObject<USkidCourierRoute>(GetTransientPackage());
	Route->AddToRoot();

	Route->PathCm = SkidRouteTestSupport::SyntheticCourse();
	Route->GateA = FVector2D(129000.f, -1500.f);
	Route->GateB = FVector2D(129000.f, 1500.f);
	Route->ParSeconds = 50.f;

	TestEqual(TEXT("the default straight is 350 m"), Route->FinalStraightCm, 35000.f);
	TestEqual(TEXT("the straight starts at 950 m on a 1,300 m course"), Route->GetFinalStraightStartCm(), 95000.f);

	FString Why;
	Route->FinalStraightCm = 0.f;
	TestFalse(TEXT("a zero straight is rejected"), Route->IsValidRoute(Why));
	TestFalse(TEXT("the zero straight gives a reason"), Why.IsEmpty());

	Route->FinalStraightCm = 130001.f;
	TestFalse(TEXT("a straight longer than the path is rejected"), Route->IsValidRoute(Why));

	Route->FinalStraightCm = 130000.f;
	TestTrue(TEXT("a straight equal to the whole path is valid"), Route->IsValidRoute(Why));

	Route->FinalStraightCm = 35000.f;
	Route->BotchedStallSeconds = -1.f;
	TestFalse(TEXT("a negative botch stall is rejected"), Route->IsValidRoute(Why));

	Route->BotchedStallSeconds = 6.5f;
	TestTrue(TEXT("the placeholder stall is valid"), Route->IsValidRoute(Why));

	Route->RemoveFromRoot();
	return true;
}

#endif
