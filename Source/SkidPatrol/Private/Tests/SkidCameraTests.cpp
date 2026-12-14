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

#endif
