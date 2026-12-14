// Skid Patrol 2219

#include "Misc/AutomationTest.h"
#include "SkidWeaponHeat.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidWeaponFireRate, "SkidPatrol.Weapons.Heat.FireRate", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidWeaponFireRate::RunTest(const FString& Parameters)
{
	const FSkidWeaponSpec Spec;
	FSkidWeaponHeat W;
	TestTrue(TEXT("first shot fires"), W.TryFire(Spec));
	TestFalse(TEXT("cannot fire again before the interval"), W.TryFire(Spec));
	W.Tick(Spec, Spec.FireInterval);
	TestTrue(TEXT("fires after the interval"), W.TryFire(Spec));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidWeaponOverheat, "SkidPatrol.Weapons.Heat.OverheatLocksUntilCool", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidWeaponOverheat::RunTest(const FString& Parameters)
{
	FSkidWeaponSpec Spec;
	Spec.FireInterval = 0.f;
	Spec.CoolPerSecond = 10.f;
	FSkidWeaponHeat W;
	int32 Shots = 0;
	while (W.TryFire(Spec) && Shots < 100)
	{
		++Shots;
	}
	TestEqual(TEXT("overheats after MaxHeat / HeatPerShot shots"), Shots, FMath::CeilToInt(Spec.MaxHeat / Spec.HeatPerShot));
	TestTrue(TEXT("overheated"), W.bOverheated);
	W.Tick(Spec, 1.f);
	TestFalse(TEXT("still locked while hot"), W.TryFire(Spec));
	W.Tick(Spec, 10.f);
	TestFalse(TEXT("unlocks once cooled to the restart level"), W.bOverheated);
	TestTrue(TEXT("fires again"), W.TryFire(Spec));
	return true;
}

#endif
