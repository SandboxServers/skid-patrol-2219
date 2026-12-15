// Skid Patrol 2219

#include "Misc/AutomationTest.h"
#include "SkidPatrolCameraManager.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCameraTilt, "SkidPatrol.Game.Camera.TiltWithinDesign", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCameraTilt::RunTest(const FString& Parameters)
{
	const FVector Target(1000.f, 500.f, 0.f);
	for (float Asked : {0.f, 12.f, 45.f})
	{
		const FMinimalViewInfo View = ASkidPatrolCameraManager::ComputeView(Target, Asked, 2600.f, 70.f);
		const float OffVertical = 90.f + View.Rotation.Pitch;
		TestTrue(FString::Printf(TEXT("tilt %.0f clamps into 10-15 (got %.2f)"), Asked, OffVertical), OffVertical >= 10.f - KINDA_SMALL_NUMBER && OffVertical <= 15.f + KINDA_SMALL_NUMBER);
		TestEqual(TEXT("camera height"), View.Location.Z, 2600.0);
		// The look ray must hit the ground at the target.
		const FVector Dir = View.Rotation.Vector();
		const FVector Hit = View.Location + Dir * (-View.Location.Z / Dir.Z);
		TestTrue(TEXT("camera looks at the target"), Hit.Equals(Target, 1.f));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCameraLookAhead, "SkidPatrol.Game.Camera.LookAheadFollowsVelocity", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCameraLookAhead::RunTest(const FString& Parameters)
{
	const FVector2D Lead = ASkidPatrolCameraManager::ComputeLookAheadOffset(FVector2D(1000.0, 0.0), 0.25f, 600.f);
	TestNearlyEqual(TEXT("1000 cm/s leads 250 cm at 0.25 s"), Lead.X, 250.0, 1e-3);
	TestNearlyEqual(TEXT("no sideways lead on a straight run"), Lead.Y, 0.0, 1e-3);

	const FVector2D Capped = ASkidPatrolCameraManager::ComputeLookAheadOffset(FVector2D(4000.0, 0.0), 0.25f, 600.f);
	TestNearlyEqual(TEXT("lead is capped at 600 cm"), Capped.X, 600.0, 1e-3);
	TestNearlyEqual(TEXT("capped lead has no sideways part"), Capped.Y, 0.0, 1e-3);

	const FVector2D Still = ASkidPatrolCameraManager::ComputeLookAheadOffset(FVector2D::ZeroVector, 0.25f, 600.f);
	TestTrue(TEXT("zero velocity gives zero lead"), Still.IsNearlyZero());

	const FVector2D Down = ASkidPatrolCameraManager::ComputeLookAheadOffset(FVector2D(0.0, -1000.0), 0.25f, 600.f);
	TestNearlyEqual(TEXT("lead points where the skid moves (Y)"), Down.Y, -250.0, 1e-3);
	TestNearlyEqual(TEXT("lead points where the skid moves (X)"), Down.X, 0.0, 1e-3);

	const FVector2D Diagonal = ASkidPatrolCameraManager::ComputeLookAheadOffset(FVector2D(600.0, 800.0), 0.25f, 600.f);
	TestNearlyEqual(TEXT("diagonal lead keeps the velocity direction (X)"), Diagonal.X, 150.0, 1e-3);
	TestNearlyEqual(TEXT("diagonal lead keeps the velocity direction (Y)"), Diagonal.Y, 200.0, 1e-3);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCameraTopGroundDistance, "SkidPatrol.Game.Camera.TopGroundDistance", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCameraTopGroundDistance::RunTest(const FString& Parameters)
{
	const FVector Target(0.f, 0.f, 0.f);
	const FMinimalViewInfo View = ASkidPatrolCameraManager::ComputeView(Target, 12.f, 2600.f, 90.f);

	// Helper-computed reference values for the 12-degree tilt, 2600 cm height and 90-degree horizontal FOV.
	const float Wide = ASkidPatrolCameraManager::TopOfScreenGroundDistance(View, 16.f / 9.f, Target, 0.f);
	const float Ultra = ASkidPatrolCameraManager::TopOfScreenGroundDistance(View, 32.f / 9.f, Target, 0.f);
	TestTrue(FString::Printf(TEXT("16:9 top edge reaches the ground (%.1f cm)"), Wide), Wide > 0.f);
	TestTrue(FString::Printf(TEXT("32:9 top edge reaches the ground (%.1f cm)"), Ultra), Ultra > 0.f);
	TestTrue(FString::Printf(TEXT("wider aspect sees less ground at the top (%.1f < %.1f)"), Ultra, Wide), Ultra < Wide);
	TestTrue(FString::Printf(TEXT("16:9 is about 1737 cm (%.1f)"), Wide), FMath::Abs(Wide - 1737.f) < 10.f);
	TestTrue(FString::Printf(TEXT("32:9 is about 813 cm (%.1f)"), Ultra), FMath::Abs(Ultra - 813.f) < 10.f);

	// Tilt 0 cannot come from ComputeView (it clamps to 10-15), so build a straight-down view by hand.
	FMinimalViewInfo Down;
	Down.Location = FVector(0.f, 0.f, 2600.f);
	Down.Rotation = FRotator(-90.f, 0.f, 0.f);
	Down.FOV = 90.f;
	// Straight down, the top edge's ground distance is height * tan(vFOV/2). tan(vFOV/2) = tan(hFOV/2) / aspect = 1 / (16/9).
	const float Analytic = 2600.f * 9.f / 16.f;
	const float Straight = ASkidPatrolCameraManager::TopOfScreenGroundDistance(Down, 16.f / 9.f, Target, 0.f);
	TestTrue(FString::Printf(TEXT("straight down matches 2600 * tan(vFOV/2) within 1 cm (%.2f vs %.2f)"), Straight, Analytic), FMath::Abs(Straight - Analytic) < 1.f);
	TestTrue(FString::Printf(TEXT("straight down at 16:9 is 1462.5 cm (%.2f)"), Straight), FMath::Abs(Straight - 1462.5f) < 1.f);

	// A level view never meets the ground, and a non-positive aspect is rejected.
	FMinimalViewInfo Level = Down;
	Level.Rotation = FRotator(0.f, 0.f, 0.f);
	TestEqual(TEXT("a level view returns -1"), ASkidPatrolCameraManager::TopOfScreenGroundDistance(Level, 16.f / 9.f, Target, 0.f), -1.f);
	TestEqual(TEXT("zero aspect returns -1"), ASkidPatrolCameraManager::TopOfScreenGroundDistance(Down, 0.f, Target, 0.f), -1.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCameraTopGroundDistanceLookAhead, "SkidPatrol.Game.Camera.TopGroundDistanceLookAhead", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCameraTopGroundDistanceLookAhead::RunTest(const FString& Parameters)
{
	// The distance is measured from the skid, so a camera target that leads the skid reaches further ahead of it.
	const FVector Skid(0.f, 0.f, 0.f);
	const float Aspects[] = {16.f / 9.f, 32.f / 9.f};
	const TCHAR* AspectNames[] = {TEXT("16:9"), TEXT("32:9")};
	const float Speeds[] = {0.f, 3600.f};

	for (int32 A = 0; A < 2; ++A)
	{
		for (const float Speed : Speeds)
		{
			const FVector2D Lead = ASkidPatrolCameraManager::ComputeLookAheadOffset(FVector2D(Speed, 0.f), 0.25f, 600.f);
			const FMinimalViewInfo Fixed = ASkidPatrolCameraManager::ComputeView(Skid, 12.f, 2600.f, 90.f);
			const FMinimalViewInfo Led = ASkidPatrolCameraManager::ComputeView(Skid + FVector(Lead.X, Lead.Y, 0.f), 12.f, 2600.f, 90.f);
			const float FixedCm = ASkidPatrolCameraManager::TopOfScreenGroundDistance(Fixed, Aspects[A], Skid, 0.f);
			const float LedCm = ASkidPatrolCameraManager::TopOfScreenGroundDistance(Led, Aspects[A], Skid, 0.f);

			// Recorded in docs/milestones/M1-tuning.md.
			UE_LOG(LogTemp, Display, TEXT("TopGroundDistanceLookAhead aspect=%s speed=%.0f fixed_top_ground_cm=%.0f lookahead_top_ground_cm=%.0f fixed_warn_s=%.2f lookahead_warn_s=%.2f"),
				AspectNames[A], Speed, FixedCm, LedCm, FixedCm / 3600.f, LedCm / 3600.f);

			if (Speed > 0.f)
			{
				TestTrue(FString::Printf(TEXT("%s at %.0f cm/s: look-ahead reaches further than fixed (%.0f > %.0f)"), AspectNames[A], Speed, LedCm, FixedCm), LedCm > FixedCm + 500.f);
				TestTrue(FString::Printf(TEXT("%s at %.0f cm/s: the gain is the 600 cm lead (%.0f)"), AspectNames[A], Speed, LedCm - FixedCm), FMath::Abs((LedCm - FixedCm) - 600.f) < 1.f);
			}
			else
			{
				TestTrue(FString::Printf(TEXT("%s at rest: no lead, same distance"), AspectNames[A]), FMath::Abs(LedCm - FixedCm) < 1.f);
			}
		}
	}
	return true;
}

#endif
