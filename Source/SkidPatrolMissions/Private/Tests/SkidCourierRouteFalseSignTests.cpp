// Skid Patrol 2219

#include "Misc/AutomationTest.h"
#include "SkidCourierRoute.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace SkidFalseSignRouteTestSupport
{
	/** A 1,300 m straight course along +X with the fork 300 m in, and a gate at the end. Caller must RemoveFromRoot. */
	USkidCourierRoute* MakeForkRoute()
	{
		USkidCourierRoute* Route = NewObject<USkidCourierRoute>(GetTransientPackage());
		Route->AddToRoot();
		Route->PathCm = {FVector2D(0.f, 0.f), FVector2D(130000.f, 0.f)};
		Route->GateA = FVector2D(129000.f, -1500.f);
		Route->GateB = FVector2D(129000.f, 1500.f);
		Route->ForkCm = FVector2D(30000.f, 0.f);
		Route->ParSeconds = 50.f;
		return Route;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCourierRouteFalseSignTransformFromFork, "SkidPatrol.Missions.CourierRoute.FalseSignTransformFromFork", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCourierRouteFalseSignTransformFromFork::RunTest(const FString& Parameters)
{
	USkidCourierRoute* Route = SkidFalseSignRouteTestSupport::MakeForkRoute();

	const FVector Sign = Route->GetFalseSignTransform().GetLocation();
	TestTrue(TEXT("the sign's x is at the fork's x"), FMath::IsNearlyEqual(Sign.X, 30000.f, 0.5f));
	TestTrue(TEXT("the sign sits the default offset to the left of the path at the fork"), FMath::IsNearlyEqual(Sign.Y, Route->FalseSignOffsetCm, 0.5f));
	TestTrue(TEXT("the sign stands on the floor"), FMath::IsNearlyEqual(Sign.Z, 0.f, 0.5f));
	TestTrue(TEXT("the sign faces along the path at the fork"), FMath::IsNearlyEqual(Route->GetFalseSignTransform().Rotator().Yaw, 0.f, 0.1f));

	TestTrue(TEXT("the fork is 300 m along the path"), FMath::IsNearlyEqual(Route->GetPathDistanceToForkCm(), 30000.f, 0.5f));
	TestTrue(TEXT("progress is zero at the start"), FMath::IsNearlyEqual(Route->GetFalseSignProgress(FVector2D(0.f, 0.f)), 0.f, 1e-5f));
	TestTrue(TEXT("progress is one-half at 150 m"), FMath::IsNearlyEqual(Route->GetFalseSignProgress(FVector2D(15000.f, 0.f)), 0.5f, 1e-5f));
	TestTrue(TEXT("progress is one at the fork and clamps past it"), FMath::IsNearlyEqual(Route->GetFalseSignProgress(FVector2D(90000.f, 0.f)), 1.f, 1e-5f));

	Route->FalseSignOffsetCm = 0.f;
	TestTrue(TEXT("a zero offset puts the sign on the path at the fork"), FMath::IsNearlyEqual(Route->GetFalseSignTransform().GetLocation().Y, 0.f, 0.5f));

	Route->RemoveFromRoot();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCourierRouteFlipShareValidated, "SkidPatrol.Missions.CourierRoute.FlipShareValidated", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCourierRouteFlipShareValidated::RunTest(const FString& Parameters)
{
	USkidCourierRoute* Route = SkidFalseSignRouteTestSupport::MakeForkRoute();
	FString Why;

	TestTrue(TEXT("the default share of 0.55 is valid"), Route->IsValidRoute(Why));
	TestTrue(TEXT("the default share is 0.55"), FMath::IsNearlyEqual(Route->FalseSignFlipShare, 0.55f, 1e-6f));

	Route->FalseSignFlipShare = 0.f;
	TestFalse(TEXT("a share of zero is rejected"), Route->IsValidRoute(Why));
	TestFalse(TEXT("the zero share gives a reason"), Why.IsEmpty());

	Route->FalseSignFlipShare = 1.f;
	TestFalse(TEXT("a share of one is rejected: the sign would never warn"), Route->IsValidRoute(Why));

	Route->FalseSignFlipShare = -0.2f;
	TestFalse(TEXT("a negative share is rejected"), Route->IsValidRoute(Why));

	Route->FalseSignFlipShare = 1.5f;
	TestFalse(TEXT("a share above one is rejected"), Route->IsValidRoute(Why));

	Route->FalseSignFlipShare = 0.01f;
	TestTrue(TEXT("a small positive share is valid"), Route->IsValidRoute(Why));

	Route->RemoveFromRoot();
	return true;
}

#endif
