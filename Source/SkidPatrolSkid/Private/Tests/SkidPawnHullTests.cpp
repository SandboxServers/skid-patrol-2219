// Skid Patrol 2219

#include "Misc/AutomationTest.h"
#include "SkidTestWorld.h"
#include "SkidHullComponent.h"
#include "SkidHoverMovementComponent.h"
#include "EngineUtils.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	constexpr float HullTestStartZ = 200.f;
	constexpr float HullTestDt = 1.f / 120.f;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidPawnOwnsHull, "SkidPatrol.Skid.Pawn.OwnsHull", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidPawnOwnsHull::RunTest(const FString& Parameters)
{
	FSkidTestWorld W;
	ASkidPawn* Pawn = W.SpawnSkid(FVector(0.f, 0.f, HullTestStartZ), 0.f);
	if (!TestNotNull(TEXT("skid spawns"), Pawn))
	{
		return false;
	}

	int32 HullCount = 0;
	TInlineComponentArray<USkidHullComponent*> Hulls(Pawn);
	for (USkidHullComponent* Hull : Hulls)
	{
		++HullCount;
	}
	TestEqual(TEXT("one hull component on the pawn"), HullCount, 1);

	USkidHullComponent* Hull = Pawn->GetHull();
	if (!TestNotNull(TEXT("GetHull is non-null"), Hull))
	{
		return false;
	}
	TestEqual(TEXT("hull is the pawn's own component"), Hull->GetOwner(), static_cast<AActor*>(Pawn));
	TestEqual(TEXT("default spec: shield 100"), Hull->Spec.MaxShield, 100.f);
	TestEqual(TEXT("default spec: armour 100"), Hull->Spec.MaxArmour, 100.f);
	TestEqual(TEXT("starts with full shield"), Hull->GetState().Shield, 100.f);
	TestEqual(TEXT("starts with full armour"), Hull->GetState().Armour, 100.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidHullRegenOnFixedStep, "SkidPatrol.Skid.Hull.RegenOnFixedStep", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidHullRegenOnFixedStep::RunTest(const FString& Parameters)
{
	FSkidTestWorld W;
	ASkidPawn* Pawn = W.SpawnSkid(FVector(0.f, 0.f, HullTestStartZ), 0.f);
	if (!TestNotNull(TEXT("skid spawns"), Pawn))
	{
		return false;
	}
	USkidHullComponent* Hull = Pawn->GetHull();
	USkidHoverMovementComponent* Movement = Pawn->GetSkidMovement();
	if (!TestNotNull(TEXT("hull present"), Hull) || !TestNotNull(TEXT("movement present"), Movement))
	{
		return false;
	}

	Hull->ApplyDamage(30.f);
	TestEqual(TEXT("30 shield damage leaves 70"), Hull->GetState().Shield, 70.f);

	// Plain ticks of the actor do not run the hull. Only fixed steps do.
	Pawn->Tick(5.f);
	TestEqual(TEXT("a plain Tick does not regenerate shield"), Hull->GetState().Shield, 70.f);

	// Ten seconds of fixed steps: the regen delay (4 s) passes, then shield climbs at 20 per second.
	const int32 Frames = FMath::RoundToInt(10.f / HullTestDt);
	for (int32 I = 0; I < Frames; ++I)
	{
		Movement->AdvanceFrame(HullTestDt);
	}
	const float Shield = Hull->GetState().Shield;
	TestTrue(FString::Printf(TEXT("shield regenerates on fixed steps (got %.2f)"), Shield), Shield > 70.f);
	TestTrue(FString::Printf(TEXT("shield never passes its max (got %.2f)"), Shield), Shield <= 100.f + KINDA_SMALL_NUMBER);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidPawnResetToTransformSnaps, "SkidPatrol.Skid.Pawn.ResetToTransformSnaps", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidPawnResetToTransformSnaps::RunTest(const FString& Parameters)
{
	FSkidTestWorld W;
	ASkidPawn* Pawn = W.SpawnSkid(FVector(0.f, 0.f, HullTestStartZ), 0.f);
	if (!TestNotNull(TEXT("skid spawns"), Pawn))
	{
		return false;
	}
	USkidHoverMovementComponent* Movement = Pawn->GetSkidMovement();

	// Move the skid and leave it with velocity, held input and a boost.
	FSkidTestWorld::Drive(Pawn, 1.f, 0.5f, true, 1.5f, HullTestDt);
	Pawn->SetSkidInput(1.f, 0.f, true);
	TestTrue(TEXT("skid is moving before the reset"), Movement->GetSpeed() > 100.f);

	const FVector Target(1000.f, 500.f, HullTestStartZ);
	Pawn->ResetToTransform(FTransform(FRotator(0.f, 90.f, 0.f), Target));

	const FVector Location = Pawn->GetActorLocation();
	TestTrue(FString::Printf(TEXT("location X matches (%.2f)"), Location.X), FMath::IsNearlyEqual(Location.X, Target.X, 0.5f));
	TestTrue(FString::Printf(TEXT("location Y matches (%.2f)"), Location.Y), FMath::IsNearlyEqual(Location.Y, Target.Y, 0.5f));
	TestTrue(FString::Printf(TEXT("heading matches (%.2f)"), Movement->GetHeadingDeg()), FMath::IsNearlyEqual(Movement->GetHeadingDeg(), 90.f, 0.1f));
	TestTrue(TEXT("velocity is zero"), Movement->GetSkidVelocity().IsNearlyZero(0.01f));
	TestTrue(TEXT("heldmove intent is zero"), Movement->GetHeldMoveIntent().IsNearlyZero(0.0001f));
	TestFalse(TEXT("boost is released"), Movement->IsBoosting());

	// The visible pose is the new pose on the next frame. Nothing is interpolated from the old position.
	Movement->ClearHeldInput();
	Movement->AdvanceFrame(HullTestDt);
	const FVector Presented = Movement->GetPresentationLocation();
	TestTrue(FString::Printf(TEXT("presentation equals the new location (%.2f, %.2f)"), Presented.X, Presented.Y),
		FVector2D(Presented.X - Target.X, Presented.Y - Target.Y).Size() < 0.5f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidPawnResetToTransformBroadcasts, "SkidPatrol.Skid.Pawn.ResetToTransformBroadcasts", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidPawnResetToTransformBroadcasts::RunTest(const FString& Parameters)
{
	FSkidTestWorld W;
	ASkidPawn* Pawn = W.SpawnSkid(FVector(0.f, 0.f, HullTestStartZ), 0.f);
	if (!TestNotNull(TEXT("skid spawns"), Pawn))
	{
		return false;
	}

	int32 Broadcasts = 0;
	FDelegateHandle Handle = Pawn->OnResetToTransformNative.AddLambda([&Broadcasts]()
		{ ++Broadcasts; });
	Pawn->ResetToTransform(FTransform(FRotator::ZeroRotator, FVector(200.f, 0.f, HullTestStartZ)));
	Pawn->ResetToTransform(FTransform(FRotator::ZeroRotator, FVector(400.f, 0.f, HullTestStartZ)));
	TestEqual(TEXT("one broadcast per call"), Broadcasts, 2);
	TestEqual(TEXT("reset count follows the calls"), Pawn->ResetCount, 2);
	Pawn->OnResetToTransformNative.Remove(Handle);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidPawnRequestResetInPlace, "SkidPatrol.Skid.Pawn.RequestResetInPlace", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidPawnRequestResetInPlace::RunTest(const FString& Parameters)
{
	FSkidTestWorld W;
	ASkidPawn* Pawn = W.SpawnSkid(FVector(0.f, 0.f, HullTestStartZ), 30.f);
	if (!TestNotNull(TEXT("skid spawns"), Pawn))
	{
		return false;
	}
	USkidHoverMovementComponent* Movement = Pawn->GetSkidMovement();
	FSkidTestWorld::Drive(Pawn, 1.f, 0.f, false, 1.f, HullTestDt);
	const FVector Before = Pawn->GetActorLocation();
	const float HeadingBefore = Movement->GetHeadingDeg();
	TestTrue(TEXT("skid moved before the reset"), Movement->GetSpeed() > 100.f);

	Pawn->RequestReset();

	TestTrue(TEXT("location is kept"), Pawn->GetActorLocation().Equals(Before, 0.5f));
	TestTrue(FString::Printf(TEXT("heading is kept (%.2f)"), HeadingBefore), FMath::IsNearlyEqual(Movement->GetHeadingDeg(), HeadingBefore, 0.01f));
	TestTrue(TEXT("velocity is zeroed"), Movement->GetSkidVelocity().IsNearlyZero(0.01f));
	TestEqual(TEXT("reset count is one"), Pawn->ResetCount, 1);
	return true;
}

#endif
