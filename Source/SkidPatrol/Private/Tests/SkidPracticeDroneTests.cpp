// Skid Patrol 2219

#include "Misc/AutomationTest.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "SkidGameTestWorld.h"
#include "SkidPracticeDrone.h"
#include "SkidPracticeDroneModel.h"
#include "SkidPatrolHUD.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	constexpr float ShotDamage = 8.f;

	/** Counts of each feedback event a sequence of hits produced. */
	struct FDroneTally
	{
		int32 ShieldHits = 0;
		int32 ArmourHits = 0;
		int32 Destroyed = 0;
		int32 Other = 0;

		void Add(TOptional<ESkidCombatFeedback> Feedback)
		{
			if (!Feedback.IsSet())
			{
				return;
			}
			switch (Feedback.GetValue())
			{
				case ESkidCombatFeedback::ShieldHit:
					++ShieldHits;
					break;
				case ESkidCombatFeedback::ArmourHit:
					++ArmourHits;
					break;
				case ESkidCombatFeedback::Destroyed:
					++Destroyed;
					break;
				default:
					++Other;
					break;
			}
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidDroneShieldThenArmour, "SkidPatrol.Weapons.Drone.ShieldThenArmour", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidDroneShieldThenArmour::RunTest(const FString& Parameters)
{
	FSkidPracticeDroneModel Drone;

	const TOptional<ESkidCombatFeedback> First = Drone.ApplyHit(ShotDamage);
	TestTrue(TEXT("first hit reports a shield hit"), First.IsSet() && First.GetValue() == ESkidCombatFeedback::ShieldHit);
	TestNearlyEqual(TEXT("shield drops to 112 after one hit"), Drone.Damage.Shield, 112.f, 1e-4f);

	for (int32 I = 2; I <= 15; ++I)
	{
		Drone.ApplyHit(ShotDamage);
	}
	TestNearlyEqual(TEXT("shield is empty after 15 hits"), Drone.Damage.Shield, 0.f, 1e-4f);
	TestNearlyEqual(TEXT("armour is untouched after the shield is gone"), Drone.Damage.Armour, 120.f, 1e-4f);
	TestFalse(TEXT("not destroyed yet"), Drone.IsDestroyed());

	const TOptional<ESkidCombatFeedback> Sixteenth = Drone.ApplyHit(ShotDamage);
	TestTrue(TEXT("the 16th hit reports an armour hit"), Sixteenth.IsSet() && Sixteenth.GetValue() == ESkidCombatFeedback::ArmourHit);
	TestNearlyEqual(TEXT("armour drops to 112"), Drone.Damage.Armour, 112.f, 1e-4f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidDroneShieldRegenAfterQuiet, "SkidPatrol.Weapons.Drone.ShieldRegenAfterQuiet", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidDroneShieldRegenAfterQuiet::RunTest(const FString& Parameters)
{
	FSkidPracticeDroneModel Drone;
	Drone.ApplyHit(40.f);
	TestNearlyEqual(TEXT("a 40 point hit leaves shield at 80"), Drone.Damage.Shield, 80.f, 1e-4f);

	// The 4 s regen delay has not elapsed, so nothing comes back yet.
	Drone.Step(3.5f);
	TestNearlyEqual(TEXT("no regen inside the 4 s delay"), Drone.Damage.Shield, 80.f, 1e-4f);

	// 1.5 s of the 2.0 s step is past the delay: 20 per second gives 30 back.
	Drone.Step(2.0f);
	TestTrue(FString::Printf(TEXT("shield regenerates after the quiet interval (%.2f)"), Drone.Damage.Shield),
		Drone.Damage.Shield > 80.f && Drone.Damage.Shield < 120.f);
	TestNearlyEqual(TEXT("shield regenerates to 110"), Drone.Damage.Shield, 110.f, 1e-3f);
	TestNearlyEqual(TEXT("armour is never regenerated"), Drone.Damage.Armour, 120.f, 1e-4f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidDroneDestroyedOnce, "SkidPatrol.Weapons.Drone.DestroyedOnce", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidDroneDestroyedOnce::RunTest(const FString& Parameters)
{
	FSkidPracticeDroneModel Drone;
	FDroneTally Tally;
	for (int32 Hit = 1; Hit <= 30; ++Hit)
	{
		Tally.Add(Drone.ApplyHit(ShotDamage));
	}
	TestEqual(TEXT("15 shield hits"), Tally.ShieldHits, 15);
	TestEqual(TEXT("14 armour hits"), Tally.ArmourHits, 14);
	TestEqual(TEXT("exactly one destroyed event on the killing hit"), Tally.Destroyed, 1);
	TestEqual(TEXT("no other events"), Tally.Other, 0);
	TestTrue(TEXT("drone is destroyed"), Drone.IsDestroyed());
	TestNearlyEqual(TEXT("wreck timer is 1 s"), Drone.WreckSecondsRemaining, 1.f, 1e-4f);

	// The wreck takes no further damage and raises nothing.
	FDroneTally After;
	for (int32 Hit = 0; Hit < 10; ++Hit)
	{
		After.Add(Drone.ApplyHit(ShotDamage));
	}
	TestEqual(TEXT("hits on the wreck raise no events"), After.ShieldHits + After.ArmourHits + After.Destroyed + After.Other, 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidDroneWreckTimer, "SkidPatrol.Weapons.Drone.WreckTimer", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidDroneWreckTimer::RunTest(const FString& Parameters)
{
	FSkidPracticeDroneModel Drone;
	for (int32 Hit = 0; Hit < 30; ++Hit)
	{
		Drone.ApplyHit(ShotDamage);
	}
	TestTrue(TEXT("the wreck is visible right after the kill"), Drone.IsWreckVisible());

	Drone.Step(0.5f);
	TestTrue(TEXT("the wreck is still visible at 0.5 s"), Drone.IsWreckVisible());

	Drone.Step(0.6f);
	TestFalse(TEXT("the wreck is gone after 1.1 s"), Drone.IsWreckVisible());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidDroneResetRearms, "SkidPatrol.Weapons.Drone.ResetRearms", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidDroneResetRearms::RunTest(const FString& Parameters)
{
	FSkidPracticeDroneModel Drone;

	FDroneTally FirstLife;
	for (int32 Hit = 0; Hit < 30; ++Hit)
	{
		FirstLife.Add(Drone.ApplyHit(ShotDamage));
	}
	TestEqual(TEXT("first life: one destroyed event"), FirstLife.Destroyed, 1);

	Drone.Reset();
	TestFalse(TEXT("reset clears destroyed"), Drone.IsDestroyed());
	TestNearlyEqual(TEXT("reset restores shield"), Drone.Damage.Shield, 120.f, 1e-4f);
	TestNearlyEqual(TEXT("reset restores armour"), Drone.Damage.Armour, 120.f, 1e-4f);
	TestNearlyEqual(TEXT("reset clears the wreck timer"), Drone.WreckSecondsRemaining, 0.f, 1e-4f);

	FDroneTally SecondLife;
	for (int32 Hit = 0; Hit < 30; ++Hit)
	{
		SecondLife.Add(Drone.ApplyHit(ShotDamage));
	}
	TestEqual(TEXT("second life: one destroyed event"), SecondLife.Destroyed, 1);
	TestEqual(TEXT("second life: 15 shield hits"), SecondLife.ShieldHits, 15);
	TestEqual(TEXT("second life: 14 armour hits"), SecondLife.ArmourHits, 14);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidDroneActorReset, "SkidPatrol.Weapons.Drone.ActorReset", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidDroneActorReset::RunTest(const FString& Parameters)
{
	FSkidGameWorld W;
	ASkidPracticeDrone* Drone = W.World->SpawnActor<ASkidPracticeDrone>(ASkidPracticeDrone::StaticClass(), FVector(0.f, 0.f, 200.f), FRotator::ZeroRotator);
	if (!TestNotNull(TEXT("drone spawned"), Drone))
	{
		return false;
	}

	int32 NativeEvents = 0;
	Drone->OnDroneDestroyedNative.AddLambda([&NativeEvents]()
		{ ++NativeEvents; });

	for (int32 Hit = 0; Hit < 30; ++Hit)
	{
		Drone->ReceiveShot(ShotDamage, FVector2D(1.f, 0.f));
	}
	TestTrue(TEXT("drone is destroyed"), Drone->IsDestroyed());
	TestEqual(TEXT("one native completion event for the kill"), NativeEvents, 1);
	TestTrue(TEXT("the wreck still collides"), Drone->GetActorEnableCollision());
	TestTrue(TEXT("visuals are live after the kill"), Drone->HasLiveVisuals());

	Drone->StepFixed(1.1f);
	TestFalse(TEXT("the wreck stops colliding once its timer ends"), Drone->GetActorEnableCollision());

	Drone->ResetDrone();
	TestNearlyEqual(TEXT("reset restores full shield"), Drone->GetDamageState().Shield, Drone->GetDamageSpec().MaxShield, 1e-4f);
	TestNearlyEqual(TEXT("reset restores full armour"), Drone->GetDamageState().Armour, Drone->GetDamageSpec().MaxArmour, 1e-4f);
	TestTrue(TEXT("reset restores collision"), Drone->GetActorEnableCollision());
	TestFalse(TEXT("reset clears the wreck"), Drone->IsDestroyed());
	TestFalse(TEXT("reset clears the hit visuals"), Drone->HasLiveVisuals());

	for (int32 Hit = 0; Hit < 30; ++Hit)
	{
		Drone->ReceiveShot(ShotDamage, FVector2D(1.f, 0.f));
	}
	TestEqual(TEXT("killing it again gives a second completion event"), NativeEvents, 2);
	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidDroneCustomSpecAdopted, "SkidPatrol.Weapons.Drone.CustomSpecAdopted", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidDroneCustomSpecAdopted::RunTest(const FString& Parameters)
{
	FSkidGameWorld W;
	if (!W.World->HasBegunPlay())
	{
		W.World->BeginPlay();
	}

	// Deferred spawn: the edited spec is in place before BeginPlay, as a placed or Blueprint drone would be.
	const FTransform Where(FVector(0.f, 0.f, 200.f));
	ASkidPracticeDrone* Drone = W.World->SpawnActorDeferred<ASkidPracticeDrone>(ASkidPracticeDrone::StaticClass(), Where);
	if (!TestNotNull(TEXT("drone spawned"), Drone))
	{
		return false;
	}
	Drone->DamageSpec.MaxShield = 80.f;
	Drone->DamageSpec.MaxArmour = 40.f;
	Drone->FinishSpawning(Where);
	// A bare test world may not dispatch BeginPlay to a late spawn, so dispatch it the way level load would.
	if (!Drone->HasActorBegunPlay())
	{
		Drone->DispatchBeginPlay();
	}
	TestTrue(TEXT("drone began play"), Drone->HasActorBegunPlay());

	TestNearlyEqual(TEXT("the model adopted the edited shield"), Drone->GetDamageSpec().MaxShield, 80.f, 1e-4f);
	TestNearlyEqual(TEXT("the model adopted the edited armour"), Drone->GetDamageSpec().MaxArmour, 40.f, 1e-4f);

	// One hit: the HUD shield bar must read the adopted maximum (72 of 80), not the default 120.
	Drone->ReceiveShot(ShotDamage, FVector2D(1.f, 0.f));
	TestNearlyEqual(TEXT("HUD shield bar reads the adopted maximum"), ASkidPatrolHUD::FillFraction(Drone->GetDamageState().Shield, Drone->GetDamageSpec().MaxShield), 0.9f, 1e-4f);

	// 80 shield and 40 armour at 8 per hit is 10 + 5 hits, so the kill comes on hit 15, and only once.
	int32 NativeEvents = 0;
	Drone->OnDroneDestroyedNative.AddLambda([&NativeEvents]()
		{ ++NativeEvents; });
	int32 Hits = 1;
	while (!Drone->IsDestroyed() && Hits < 100)
	{
		Drone->ReceiveShot(ShotDamage, FVector2D(1.f, 0.f));
		++Hits;
	}
	TestEqual(TEXT("the kill comes from the edited spec, on hit 15"), Hits, 15);
	TestEqual(TEXT("one completion event for the kill"), NativeEvents, 1);
	return true;
}

#endif
