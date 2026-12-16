// Skid Patrol 2219

#include "Misc/AutomationTest.h"
#include "SkidCourier.h"
#include "SkidCourierRoute.h"
#include "SkidGameTestWorld.h"
#include "SkidGateMarker.h"
#include "Engine/World.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidGateMarkerShowsCourierBranch, "SkidPatrol.Game.GateMarker.ShowsCourierBranch", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidGateMarkerShowsCourierBranch::RunTest(const FString& Parameters)
{
	TestNotEqual(TEXT("the two branches point their chevrons differently"), ASkidGateMarker::ChevronYawFor(ESkidCourseBranch::MainChannel), ASkidGateMarker::ChevronYawFor(ESkidCourseBranch::ServiceLane));

	FSkidGameWorld W;
	ASkidGateMarker* Marker = W.World->SpawnActor<ASkidGateMarker>();
	if (!TestNotNull(TEXT("marker spawned"), Marker))
	{
		return false;
	}

	Marker->Configure(ESkidCourseBranch::MainChannel, FTransform(FVector(5000.f, 0.f, 0.f)));
	TestEqual(TEXT("a main-channel marker shows the main channel"), Marker->GetShownBranch(), ESkidCourseBranch::MainChannel);
	TestTrue(TEXT("a main-channel chevron matches its yaw"), FMath::IsNearlyEqual(Marker->GetChevronYawDeg(), ASkidGateMarker::ChevronYawFor(ESkidCourseBranch::MainChannel), 0.1f));

	Marker->Configure(ESkidCourseBranch::ServiceLane, FTransform(FVector(5000.f, 0.f, 0.f)));
	TestEqual(TEXT("a service-lane marker shows the service lane"), Marker->GetShownBranch(), ESkidCourseBranch::ServiceLane);
	TestTrue(TEXT("a service-lane chevron matches its yaw"), FMath::IsNearlyEqual(Marker->GetChevronYawDeg(), ASkidGateMarker::ChevronYawFor(ESkidCourseBranch::ServiceLane), 0.1f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidGateMarkerPulsePeriodic, "SkidPatrol.Game.GateMarker.PulsePeriodic", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidGateMarkerPulsePeriodic::RunTest(const FString& Parameters)
{
	const double Period = 0.8;
	TestTrue(TEXT("the pulse repeats on its period"), FMath::IsNearlyEqual(ASkidGateMarker::PulseIntensity(0.25, Period), ASkidGateMarker::PulseIntensity(0.25 + Period, Period), 1e-4f));
	TestTrue(TEXT("the pulse repeats over many periods"), FMath::IsNearlyEqual(ASkidGateMarker::PulseIntensity(0.1, Period), ASkidGateMarker::PulseIntensity(0.1 + 5.0 * Period, Period), 1e-3f));
	for (int32 Step = 0; Step < 64; ++Step)
	{
		const float Value = ASkidGateMarker::PulseIntensity(Step * 0.0173, Period);
		TestTrue(TEXT("the pulse stays in [0,1]"), Value >= 0.f && Value <= 1.f);
	}
	TestTrue(TEXT("an invalid period reads as full intensity, not a crash"), FMath::IsNearlyEqual(ASkidGateMarker::PulseIntensity(0.5, 0.0), 1.f, 1e-6f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidGateMarkerNoGameplayEffect, "SkidPatrol.Game.GateMarker.NoGameplayEffect", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidGateMarkerNoGameplayEffect::RunTest(const FString& Parameters)
{
	FSkidGameWorld W;
	USkidCourierRoute* Route = NewObject<USkidCourierRoute>(GetTransientPackage());
	Route->AddToRoot();
	Route->PathCm = {FVector2D(0.f, 0.f), FVector2D(130000.f, 0.f)};
	Route->GateA = FVector2D(5000.f, -500.f);
	Route->GateB = FVector2D(5000.f, 500.f);

	ASkidCourier* Courier = W.World->SpawnActor<ASkidCourier>();
	ASkidGateMarker* Marker = W.World->SpawnActor<ASkidGateMarker>();
	if (!TestNotNull(TEXT("courier spawned"), Courier) || !TestNotNull(TEXT("marker spawned"), Marker))
	{
		Route->RemoveFromRoot();
		return false;
	}
	Courier->ResetCourier(*Route, 0.f);
	Marker->Configure(ESkidCourseBranch::ServiceLane, FTransform(FVector(5000.f, 0.f, 0.f)));

	const float DistanceBefore = Courier->GetDistanceCm();
	const float ShieldBefore = Courier->GetModel().Damage.Shield;
	const ESkidCourseBranch BranchBefore = Marker->GetShownBranch();

	// Ten seconds of visual ticks on the marker must not move the courier, change its damage or change the branch shown.
	for (int32 Frame = 0; Frame < 600; ++Frame)
	{
		Marker->Tick(1.f / 60.f);
	}

	TestEqual(TEXT("marker ticks do not move the courier"), Courier->GetDistanceCm(), DistanceBefore);
	TestEqual(TEXT("marker ticks do not change the courier's shield"), Courier->GetModel().Damage.Shield, ShieldBefore);
	TestEqual(TEXT("marker ticks do not change the branch shown"), Marker->GetShownBranch(), BranchBefore);
	TestTrue(TEXT("the courier still takes shots"), Courier->CanReceiveShot());

	Route->RemoveFromRoot();
	return true;
}

#endif
