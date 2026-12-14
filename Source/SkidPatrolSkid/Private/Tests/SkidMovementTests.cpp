// Skid Patrol 2219

#include "Misc/AutomationTest.h"
#include "SkidMovementModel.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	FSkidMovementState Run(FSkidMovementState S, const FSkidMovementInput& In, const FSkidMovementParams& P, float Seconds)
	{
		const float Dt = 1.f / 60.f;
		for (float T = 0.f; T < Seconds; T += Dt)
		{
			S = FSkidMovementModel::Step(S, In, P, Dt);
		}
		return S;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidMovementThrust, "SkidPatrol.Skid.Movement.ThrustAndCap", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidMovementThrust::RunTest(const FString& Parameters)
{
	const FSkidMovementParams P;
	FSkidMovementInput Full;
	Full.Throttle = 1.f;
	const FSkidMovementState After1s = Run({}, Full, P, 1.f);
	TestTrue(TEXT("accelerates forward (+X)"), After1s.Velocity.X > 1000.f);
	TestTrue(TEXT("no sideways drift going straight"), FMath::Abs(After1s.Velocity.Y) < 1.f);
	const FSkidMovementState After10s = Run({}, Full, P, 10.f);
	TestTrue(TEXT("speed capped at MaxSpeed"), After10s.Velocity.Size() <= P.MaxSpeed + 0.5f);
	Full.bBoostDrift = true;
	const FSkidMovementState Boosted = Run({}, Full, P, 10.f);
	TestTrue(TEXT("boost raises the cap"), Boosted.Velocity.Size() > P.MaxSpeed + 1.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidMovementDrift, "SkidPatrol.Skid.Movement.DriftKeepsSlide", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidMovementDrift::RunTest(const FString& Parameters)
{
	const FSkidMovementParams P;
	FSkidMovementState Moving;
	Moving.Velocity = FVector2D(2000.f, 0.f);
	FSkidMovementInput Turn;
	Turn.Steer = 1.f;
	const FSkidMovementState Planted = Run(Moving, Turn, P, 0.4f);
	Turn.bBoostDrift = true;
	const FSkidMovementState Drifting = Run(Moving, Turn, P, 0.4f);
	const auto Slide = [](const FSkidMovementState& S)
	{
		const FVector2D Fwd = FSkidMovementModel::Forward(S.HeadingDeg);
		return FMath::Abs(FVector2D::CrossProduct(Fwd, S.Velocity));
	};
	TestTrue(TEXT("boost-drift keeps more sideways slide than a planted turn"), Slide(Drifting) > Slide(Planted) * 2.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidMovementCoast, "SkidPatrol.Skid.Movement.CoastAndZeroDelta", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidMovementCoast::RunTest(const FString& Parameters)
{
	const FSkidMovementParams P;
	FSkidMovementState Moving;
	Moving.Velocity = FVector2D(1000.f, 0.f);
	const FSkidMovementState Coasted = Run(Moving, {}, P, 2.f);
	TestTrue(TEXT("coasting slows down"), Coasted.Velocity.Size() < 200.f);
	const FSkidMovementState Same = FSkidMovementModel::Step(Moving, {}, P, 0.f);
	TestEqual(TEXT("zero delta changes nothing"), Same.Velocity, Moving.Velocity);
	return true;
}

#endif
