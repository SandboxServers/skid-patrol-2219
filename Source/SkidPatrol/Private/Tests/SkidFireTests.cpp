// Skid Patrol 2219

#include "Misc/AutomationTest.h"
#include "EngineUtils.h"
#include "Engine/World.h"
#include "InputCoreTypes.h"
#include "SkidCombatComponent.h"
#include "SkidCombatFeedbackPresenter.h"
#include "SkidGameTestWorld.h"
#include "SkidHoverMovementComponent.h"
#include "SkidPatrolHUD.h"
#include "SkidPatrolPlayerController.h"
#include "SkidPawn.h"
#include "SkidPracticeDrone.h"
#include "SkidWeaponHeat.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	constexpr float FireStartZ = 200.f;
	constexpr int32 MaxFireFrames = 3600;

	/** Counts every feedback event the combat component raises. */
	struct FFireTally
	{
		int32 ShotFired = 0;
		int32 ShieldHit = 0;
		int32 ArmourHit = 0;
		int32 Overheat = 0;
		int32 WeaponReady = 0;
		int32 Destroyed = 0;

		void Add(ESkidCombatFeedback Event)
		{
			switch (Event)
			{
				case ESkidCombatFeedback::ShotFired:
					++ShotFired;
					break;
				case ESkidCombatFeedback::ShieldHit:
					++ShieldHit;
					break;
				case ESkidCombatFeedback::ArmourHit:
					++ArmourHit;
					break;
				case ESkidCombatFeedback::Overheat:
					++Overheat;
					break;
				case ESkidCombatFeedback::WeaponReady:
					++WeaponReady;
					break;
				case ESkidCombatFeedback::Destroyed:
					++Destroyed;
					break;
				default:
					break;
			}
		}
	};

	bool StartFireWorld(FSkidGameWorld& W)
	{
		W.SpawnFloor();
		W.SpawnPlayerStart(FVector(0.f, 0.f, FireStartZ));
		return W.Start();
	}

	int32 CountDrones(UWorld* World)
	{
		int32 Count = 0;
		for (TActorIterator<ASkidPracticeDrone> It(World); It; ++It)
		{
			++Count;
		}
		return Count;
	}

	ASkidPracticeDrone* FindDrone(UWorld* World)
	{
		for (TActorIterator<ASkidPracticeDrone> It(World); It; ++It)
		{
			return *It;
		}
		return nullptr;
	}

	/** Nine actions, fire with two bindings (value plus Started), one other binding each, one mapping context. */
	bool FireBindingsIntact(FAutomationTestBase& Test, const ASkidPatrolPlayerController& PC, const TCHAR* Stage)
	{
		const TArray<UInputAction*> Actions = PC.GetSkidActions();
		bool bOk = Test.TestEqual(FString::Printf(TEXT("%s: nine skid actions"), Stage), Actions.Num(), 9);
		for (const UInputAction* Action : Actions)
		{
			const int32 Expected = Action == PC.GetFireAction() ? 2 : 1;
			bOk &= Test.TestEqual(FString::Printf(TEXT("%s: expected bindings per action"), Stage), PC.CountBindingsFor(Action), Expected);
		}
		bOk &= Test.TestEqual(FString::Printf(TEXT("%s: one mapping context active"), Stage), PC.CountActiveMappingContexts(), 1);
		return bOk;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidFireFeedbackDistinct, "SkidPatrol.Game.Fire.FeedbackDistinct", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidFireFeedbackDistinct::RunTest(const FString& Parameters)
{
	FFireTally Tally;
	FSkidGameWorld W;
	if (!TestTrue(TEXT("game mode spawned a controller with a pawn"), StartFireWorld(W)))
	{
		return false;
	}
	USkidCombatComponent* Combat = W.Controller->GetCombat();
	if (!TestNotNull(TEXT("combat component present"), Combat))
	{
		return false;
	}
	Combat->OnFeedbackNative.AddLambda([&Tally](ESkidCombatFeedback Event)
		{ Tally.Add(Event); });

	ASkidPracticeDrone* Drone = FindDrone(W.World);
	if (!TestNotNull(TEXT("practice drone in the world"), Drone))
	{
		return false;
	}

	W.SetKey(EKeys::SpaceBar, true);
	int32 Frames = 0;
	while (!Drone->IsDestroyed() && Frames < MaxFireFrames)
	{
		W.Tick(1);
		++Frames;
	}
	W.SetKey(EKeys::SpaceBar, false);

	TestTrue(FString::Printf(TEXT("drone destroyed within %d frames"), MaxFireFrames), Drone->IsDestroyed());
	TestEqual(TEXT("15 shield hits"), Tally.ShieldHit, 15);
	TestEqual(TEXT("14 armour hits"), Tally.ArmourHit, 14);
	TestEqual(TEXT("one destroyed event"), Tally.Destroyed, 1);
	TestTrue(TEXT("at least one overheat over the kill"), Tally.Overheat >= 1);
	TestTrue(FString::Printf(TEXT("at least 30 shots (%d)"), Tally.ShotFired), Tally.ShotFired >= 30);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidFireTraceIgnoresOwner, "SkidPatrol.Game.Fire.TraceIgnoresOwner", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidFireTraceIgnoresOwner::RunTest(const FString& Parameters)
{
	FSkidGameWorld W;
	if (!TestTrue(TEXT("game mode spawned a controller with a pawn"), StartFireWorld(W)))
	{
		return false;
	}
	ASkidPatrolPlayerController* PC = W.Controller;
	ASkidPawn* Skid = Cast<ASkidPawn>(PC->GetPawn());
	USkidCombatComponent* Combat = PC->GetCombat();
	ASkidPracticeDrone* Drone = FindDrone(W.World);
	if (!TestNotNull(TEXT("skid pawn"), Skid) || !TestNotNull(TEXT("combat component"), Combat) || !TestNotNull(TEXT("drone"), Drone))
	{
		return false;
	}
	Skid->GetSkidMovement()->SetSkidHeadingDeg(0.f);

	// One tick of fire, then release. Under 0.12 s, so exactly one shot.
	W.SetKey(EKeys::SpaceBar, true);
	W.Tick(1);
	W.SetKey(EKeys::SpaceBar, false);
	W.Tick(1);

	TestEqual(TEXT("one shot for a one-tick press"), Combat->GetShotCount(), 1);
	TestTrue(TEXT("the shot hits the drone, not the skid that fired it"), Combat->GetLastShotHit() == Drone);
	TestNearlyEqual(TEXT("the drone takes one hit (shield 112)"), Drone->GetDamageState().Shield, 112.f, 1e-3f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidFireSharedStep, "SkidPatrol.Game.Fire.SharedStep", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidFireSharedStep::RunTest(const FString& Parameters)
{
	FSkidGameWorld W;
	if (!TestTrue(TEXT("game mode spawned a controller with a pawn"), StartFireWorld(W)))
	{
		return false;
	}
	ASkidPawn* Skid = Cast<ASkidPawn>(W.Controller->GetPawn());
	USkidCombatComponent* Combat = W.Controller->GetCombat();
	if (!TestNotNull(TEXT("skid pawn"), Skid) || !TestNotNull(TEXT("combat component"), Combat))
	{
		return false;
	}
	const USkidHoverMovementComponent* Move = Skid->GetSkidMovement();

	const int64 CombatBefore = Combat->GetStepsSeen();
	const int64 ClockBefore = Move->GetClock().GetTotalSteps();
	W.Tick(60);
	const int64 CombatDelta = Combat->GetStepsSeen() - CombatBefore;
	const int64 ClockDelta = Move->GetClock().GetTotalSteps() - ClockBefore;

	TestTrue(FString::Printf(TEXT("the clock advanced (%lld steps)"), ClockDelta), ClockDelta > 0);
	TestEqual(TEXT("combat and movement share one step count"), CombatDelta, ClockDelta);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidFireResetClearsAll, "SkidPatrol.Game.Fire.ResetClearsAll", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidFireResetClearsAll::RunTest(const FString& Parameters)
{
	FSkidGameWorld W;
	if (!TestTrue(TEXT("game mode spawned a controller with a pawn"), StartFireWorld(W)))
	{
		return false;
	}
	ASkidPatrolPlayerController* PC = W.Controller;
	USkidCombatComponent* Combat = PC->GetCombat();
	ASkidPracticeDrone* Drone = FindDrone(W.World);
	if (!TestNotNull(TEXT("combat component"), Combat) || !TestNotNull(TEXT("drone"), Drone))
	{
		return false;
	}

	W.SetKey(EKeys::SpaceBar, true);
	W.Tick(60);
	W.SetKey(EKeys::SpaceBar, false);
	W.Tick(1);
	TestTrue(TEXT("firing left heat on the gun"), Combat->GetHeat().Heat > 0.f);
	TestTrue(TEXT("the drone took damage before the reset"), Drone->GetDamageState().Shield < Drone->GetDamageSpec().MaxShield);

	W.SetKey(EKeys::R, true);
	W.Tick(1);
	W.SetKey(EKeys::R, false);
	W.Tick(1);

	TestTrue(FString::Printf(TEXT("reset clears heat (%.5f)"), Combat->GetHeat().Heat), FMath::Abs(Combat->GetHeat().Heat) < 1e-3f);
	TestFalse(TEXT("reset clears the overheat lock"), Combat->GetHeat().bOverheated);
	TestNearlyEqual(TEXT("reset restores drone shield"), Drone->GetDamageState().Shield, Drone->GetDamageSpec().MaxShield, 1e-3f);
	TestNearlyEqual(TEXT("reset restores drone armour"), Drone->GetDamageState().Armour, Drone->GetDamageSpec().MaxArmour, 1e-3f);
	TestEqual(TEXT("still one drone after reset"), CountDrones(W.World), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidFireOneDroneSpawned, "SkidPatrol.Game.Fire.OneDroneSpawned", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidFireOneDroneSpawned::RunTest(const FString& Parameters)
{
	FSkidGameWorld W;
	if (!TestTrue(TEXT("game mode spawned a controller with a pawn"), StartFireWorld(W)))
	{
		return false;
	}
	TestEqual(TEXT("one practice drone after start"), CountDrones(W.World), 1);

	// The drone sits at the skid's hover height, so the shot line meets its collision.
	ASkidPracticeDrone* Drone = FindDrone(W.World);
	ASkidPawn* Skid = Cast<ASkidPawn>(W.Controller->GetPawn());
	if (TestNotNull(TEXT("drone"), Drone) && TestNotNull(TEXT("skid"), Skid))
	{
		TestTrue(TEXT("hover plane captured"), Skid->GetSkidMovement()->IsHoverPlaneCaptured());
		TestNearlyEqual(TEXT("drone sits at hover height"), static_cast<float>(Drone->GetActorLocation().Z), Skid->GetSkidMovement()->GetHoverZ(), 1.f);
	}

	W.SetKey(EKeys::R, true);
	W.Tick(1);
	W.SetKey(EKeys::R, false);
	W.Tick(1);
	TestEqual(TEXT("one practice drone after reset"), CountDrones(W.World), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidFireFeedbackPulses, "SkidPatrol.Game.Fire.FeedbackPulses", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidFireFeedbackPulses::RunTest(const FString& Parameters)
{
	FSkidGameWorld W;
	if (!TestTrue(TEXT("game mode spawned a controller with a pawn"), StartFireWorld(W)))
	{
		return false;
	}
	USkidCombatComponent* Combat = W.Controller->GetCombat();
	USkidCombatFeedbackPresenter* Presenter = W.Controller->GetPawn() ? W.Controller->GetPawn()->FindComponentByClass<USkidCombatFeedbackPresenter>() : nullptr;
	if (!TestNotNull(TEXT("combat component"), Combat) || !TestNotNull(TEXT("feedback presenter"), Presenter))
	{
		return false;
	}

	W.SetKey(EKeys::SpaceBar, true);
	int32 Frames = 0;
	while (!Combat->GetHeat().bOverheated && Frames < MaxFireFrames)
	{
		W.Tick(1);
		++Frames;
	}
	TestTrue(TEXT("holding fire overheats the gun"), Combat->GetHeat().bOverheated);
	TestTrue(TEXT("the overheat flashes the heat bar"), Presenter->GetOverheatFlashSeconds() > 0.f);

	// Release, let the gun cool to the restart level, and the lock clears with a ready tick.
	W.SetKey(EKeys::SpaceBar, false);
	Frames = 0;
	while (Combat->GetHeat().bOverheated && Frames < MaxFireFrames)
	{
		W.Tick(1);
		++Frames;
	}
	TestFalse(TEXT("the gun unlocks once cooled"), Combat->GetHeat().bOverheated);
	TestTrue(TEXT("the ready tick shows when the lock clears"), Presenter->GetReadyTickSeconds() > 0.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidFireHudReadsLiveState, "SkidPatrol.Game.Fire.HudReadsLiveState", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidFireHudReadsLiveState::RunTest(const FString& Parameters)
{
	FSkidGameWorld W;
	if (!TestTrue(TEXT("game mode spawned a controller with a pawn"), StartFireWorld(W)))
	{
		return false;
	}
	USkidCombatComponent* Combat = W.Controller->GetCombat();
	ASkidPracticeDrone* Drone = FindDrone(W.World);
	if (!TestNotNull(TEXT("combat component"), Combat) || !TestNotNull(TEXT("drone"), Drone))
	{
		return false;
	}

	W.SetKey(EKeys::SpaceBar, true);
	W.Tick(20);
	W.SetKey(EKeys::SpaceBar, false);
	W.Tick(1);

	const FSkidWeaponHeat& Heat = Combat->GetHeat();
	const FSkidWeaponSpec& Spec = Combat->GetSpec();
	TestTrue(TEXT("the gun is warm after firing"), Heat.Heat > 0.f);
	TestNearlyEqual(TEXT("heat bar fill is heat over max"), ASkidPatrolHUD::HeatFill(Heat, Spec), Heat.Heat / Spec.MaxHeat, 1e-5f);
	TestNearlyEqual(TEXT("restart notch sits at 40 percent"), ASkidPatrolHUD::RestartNotch(Spec), 0.4f, 1e-6f);

	const float ShieldFill = ASkidPatrolHUD::FillFraction(Drone->GetDamageState().Shield, Drone->GetDamageSpec().MaxShield);
	TestTrue(FString::Printf(TEXT("drone shield bar drops after hits (%.3f)"), ShieldFill), ShieldFill < 1.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidFireHudOverheatText, "SkidPatrol.Game.Fire.HudOverheatText", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidFireHudOverheatText::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("1.23 s rounds up to 1.3 s"), ASkidPatrolHUD::FormatOverheat(true, 1.23f), FString(TEXT("OVERHEAT  READY IN 1.3 s")));
	TestEqual(TEXT("an exact 1.2 s stays 1.2 s"), ASkidPatrolHUD::FormatOverheat(true, 1.2f), FString(TEXT("OVERHEAT  READY IN 1.2 s")));
	TestEqual(TEXT("no text when the weapon is not locked"), ASkidPatrolHUD::FormatOverheat(false, 1.2f), FString());
	TestEqual(TEXT("no text when the ready time is zero"), ASkidPatrolHUD::FormatOverheat(true, 0.f), FString());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidFireHudDroneDown, "SkidPatrol.Game.Fire.HudDroneDown", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidFireHudDroneDown::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("wreck up shows DRONE DOWN"), ASkidPatrolHUD::DroneStatusText(0.5f), FString(TEXT("DRONE DOWN")));
	TestEqual(TEXT("no wreck shows nothing"), ASkidPatrolHUD::DroneStatusText(0.f), FString());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidFireInputBinding, "SkidPatrol.Game.Fire.InputBinding", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidFireInputBinding::RunTest(const FString& Parameters)
{
	FSkidGameWorld W;
	if (!TestTrue(TEXT("game mode spawned a controller with a pawn"), StartFireWorld(W)))
	{
		return false;
	}
	const ASkidPatrolPlayerController& PC = *W.Controller;
	TestNotNull(TEXT("fire action exists"), PC.GetFireAction());
	FireBindingsIntact(*this, PC, TEXT("fire input"));
	return true;
}

#endif
