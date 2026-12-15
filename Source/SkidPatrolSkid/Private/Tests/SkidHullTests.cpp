// Skid Patrol 2219

#include "Misc/AutomationTest.h"
#include "SkidHullComponent.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidHullArmourLostFraction, "SkidPatrol.Skid.Hull.ArmourLostFraction", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidHullArmourLostFraction::RunTest(const FString& Parameters)
{
	USkidHullComponent* Hull = NewObject<USkidHullComponent>(GetTransientPackage());
	Hull->AddToRoot();

	TestEqual(TEXT("a fresh hull has lost nothing"), Hull->GetArmourLostFraction(), 0.f);

	Hull->ApplyDamage(100.f);
	TestEqual(TEXT("shield damage counts as zero armour lost"), Hull->GetArmourLostFraction(), 0.f);

	Hull->ApplyDamage(60.f);
	TestEqual(TEXT("60 of 100 armour gives 0.6"), Hull->GetArmourLostFraction(), 0.6f);

	Hull->ApplyDamage(1000.f);
	TestEqual(TEXT("fully lost is 1"), Hull->GetArmourLostFraction(), 1.f);
	TestTrue(TEXT("never above 1"), Hull->GetArmourLostFraction() <= 1.f);

	Hull->RemoveFromRoot();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidHullDestroyedOnce, "SkidPatrol.Skid.Hull.DestroyedOnce", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidHullDestroyedOnce::RunTest(const FString& Parameters)
{
	USkidHullComponent* Hull = NewObject<USkidHullComponent>(GetTransientPackage());
	Hull->AddToRoot();
	int32 Fired = 0;
	Hull->OnHullDestroyedNative.AddLambda([&Fired]()
		{ ++Fired; });

	Hull->ApplyDamage(80.f);
	Hull->ApplyDamage(80.f);
	TestEqual(TEXT("two hits leave the skid alive"), Fired, 0);
	TestFalse(TEXT("not destroyed yet"), Hull->IsDestroyed());

	Hull->ApplyDamage(80.f);
	TestTrue(TEXT("third hit destroys"), Hull->IsDestroyed());
	TestEqual(TEXT("the delegate fired once"), Fired, 1);

	Hull->ApplyDamage(80.f);
	Hull->ApplyDamage(80.f);
	TestEqual(TEXT("further damage does not fire it again"), Fired, 1);
	TestEqual(TEXT("armour stays at zero"), Hull->GetState().Armour, 0.f);

	Hull->RemoveFromRoot();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidHullResetIsInitialState, "SkidPatrol.Skid.Hull.ResetIsInitialState", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidHullResetIsInitialState::RunTest(const FString& Parameters)
{
	USkidHullComponent* Hull = NewObject<USkidHullComponent>(GetTransientPackage());
	Hull->AddToRoot();
	int32 Fired = 0;
	Hull->OnHullDestroyedNative.AddLambda([&Fired]()
		{ ++Fired; });

	Hull->ApplyDamage(80.f);
	Hull->ApplyDamage(80.f);
	Hull->ApplyDamage(80.f);
	Hull->bInvulnerable = true;
	Hull->ResetHull();

	const FSkidDamageState Expected = FSkidDamageModel::MakeInitialState(Hull->Spec);
	const FSkidDamageState& Actual = Hull->GetState();
	TestEqual(TEXT("shield is full"), Actual.Shield, Expected.Shield);
	TestEqual(TEXT("armour is full"), Actual.Armour, Expected.Armour);
	TestEqual(TEXT("timer is back to regen-ready"), Actual.SecondsSinceLastHit, Expected.SecondsSinceLastHit);
	TestEqual(TEXT("not destroyed"), Actual.bDestroyed, Expected.bDestroyed);
	TestFalse(TEXT("reset clears invulnerability"), Hull->bInvulnerable);

	// A fresh life can be destroyed again, and fires once more.
	Hull->ApplyDamage(80.f);
	Hull->ApplyDamage(80.f);
	Hull->ApplyDamage(80.f);
	TestEqual(TEXT("a new life fires once"), Fired, 2);

	Hull->RemoveFromRoot();
	return true;
}

#endif
