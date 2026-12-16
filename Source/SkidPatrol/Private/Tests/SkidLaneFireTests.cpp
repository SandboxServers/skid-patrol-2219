// Skid Patrol 2219

#include "Misc/AutomationTest.h"
#include "EngineUtils.h"
#include "Engine/World.h"
#include "InputCoreTypes.h"
#include "SkidCombatComponent.h"
#include "SkidCourier.h"
#include "SkidCourierRoute.h"
#include "SkidGameTestWorld.h"
#include "SkidPatrolPlayerController.h"
#include "SkidPawn.h"
#include "SkidPracticeDrone.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	constexpr float LaneFireStartZ = 200.f;
	constexpr float MainLaneY = 0.f;
	constexpr float ServiceLaneY = -5000.f;
	/** Off the fire line, so the practice drone never takes a lane test's shots. */
	const FVector DroneParkedAt(20000.f, -30000.f, LaneFireStartZ);
	constexpr float HoldSeconds = 2.f;

	/**
	 * A two-lane course: the main channel on y = 0, the service lane on y = -5000, and the courier flying +X from StartX
	 * on CourierY. FinalStraightCm sets where the final straight starts: the length less FinalStraightCm.
	 */
	struct FLaneCourse
	{
		USkidCourierRoute* Route = nullptr;

		FLaneCourse(float StartX, float CourierY, float FinalStraightCm)
		{
			Route = NewObject<USkidCourierRoute>(GetTransientPackage());
			Route->AddToRoot();
			Route->MainChannelPlayerPathCm = {FVector2D(0.f, MainLaneY), FVector2D(130000.f, MainLaneY)};
			Route->ServiceLanePlayerPathCm = {FVector2D(0.f, ServiceLaneY), FVector2D(130000.f, ServiceLaneY)};
			Route->PathCm = {FVector2D(StartX, CourierY), FVector2D(130000.f, CourierY)};
			Route->PlayerLaneHalfWidthCm = 1500.f;
			Route->FinalStraightCm = FinalStraightCm;
		}

		~FLaneCourse()
		{
			if (Route)
			{
				Route->RemoveFromRoot();
			}
		}
	};

	/** What a hold of the fire key produced, counted from the combat's own feedback. */
	struct FLaneFireTally
	{
		int32 ShieldHits = 0;
		int32 ArmourHits = 0;
		int32 Destroyed = 0;
		int32 ShotBlocked = 0;
		/** Simulated time of each ShotBlocked cue. */
		TArray<double> ShotBlockedAt;
	};

	/**
	 * Parks the skid at ShooterY facing +X, parks the drone off the line, sets the lane context, and optionally spawns
	 * a courier at the start of Route that the combat registers as a target. Returns false if the fire world fails.
	 */
	bool SetUpLaneFire(FSkidGameWorld& W, const USkidCourierRoute& Route, float ShooterY, bool bSpawnCourier, ASkidCourier*& OutCourier, USkidCombatComponent*& OutCombat)
	{
		W.SpawnFloor();
		W.SpawnPlayerStart(FVector(0.f, 0.f, LaneFireStartZ));
		if (!W.Start())
		{
			return false;
		}

		ASkidPawn* Skid = Cast<ASkidPawn>(W.Controller->GetPawn());
		OutCombat = W.Controller->GetCombat();
		if (!Skid || !OutCombat)
		{
			return false;
		}
		Skid->SetActorLocation(FVector(0.f, ShooterY, LaneFireStartZ), false, nullptr, ETeleportType::TeleportPhysics);

		for (TActorIterator<ASkidPracticeDrone> It(W.World); It; ++It)
		{
			(*It)->SetActorLocation(DroneParkedAt, false, nullptr, ETeleportType::TeleportPhysics);
		}

		OutCombat->SetLaneContext(&Route);
		if (bSpawnCourier)
		{
			OutCourier = W.World->SpawnActor<ASkidCourier>();
			if (!OutCourier)
			{
				return false;
			}
			OutCourier->ResetCourier(Route, LaneFireStartZ);
			OutCombat->RegisterTarget(OutCourier);
		}
		return true;
	}

	/** Holds fire for HoldSeconds at Rate frames per second and tallies the combat's feedback. */
	void HoldFire(FSkidGameWorld& W, USkidCombatComponent& Combat, FLaneFireTally& Tally, int32 Rate)
	{
		double Now = 0.0;
		Combat.OnFeedbackNative.AddLambda([&Tally, &Now](ESkidCombatFeedback Event)
			{
				switch (Event)
				{
					case ESkidCombatFeedback::ShieldHit:
						++Tally.ShieldHits;
						break;
					case ESkidCombatFeedback::ArmourHit:
						++Tally.ArmourHits;
						break;
					case ESkidCombatFeedback::Destroyed:
						++Tally.Destroyed;
						break;
					case ESkidCombatFeedback::ShotBlocked:
						++Tally.ShotBlocked;
						Tally.ShotBlockedAt.Add(Now);
						break;
					default:
						break;
				} });

		const float Dt = 1.f / Rate;
		const int32 Frames = FMath::RoundToInt(HoldSeconds * Rate);
		W.SetKey(EKeys::SpaceBar, true);
		for (int32 Frame = 0; Frame < Frames; ++Frame)
		{
			W.Tick(1, Dt);
			Now += Dt;
		}
		W.SetKey(EKeys::SpaceBar, false);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidFireLaneAdjacentBlocked, "SkidPatrol.Game.Fire.LaneAdjacentBlocked", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidFireLaneAdjacentBlocked::RunTest(const FString& Parameters)
{
	// Before the final straight, a shot from either lane that is not the courier's own lane is blocked. Both player lanes
	// are tried, each against a courier on that same line.
	const float Shooters[2] = {MainLaneY, ServiceLaneY};
	for (float ShooterY : Shooters)
	{
		FLaneCourse Course(3000.f, ShooterY, 35000.f);
		FSkidGameWorld W;
		ASkidCourier* Courier = nullptr;
		USkidCombatComponent* Combat = nullptr;
		if (!TestTrue(FString::Printf(TEXT("fire world up with shooter at y=%.0f"), ShooterY), SetUpLaneFire(W, *Course.Route, ShooterY, true, Courier, Combat)))
		{
			return false;
		}

		FLaneFireTally Tally;
		HoldFire(W, *Combat, Tally, 60);

		TestEqual(FString::Printf(TEXT("y=%.0f: no shield hit lands on the courier"), ShooterY), Tally.ShieldHits, 0);
		TestEqual(FString::Printf(TEXT("y=%.0f: no armour hit lands on the courier"), ShooterY), Tally.ArmourHits, 0);
		TestTrue(FString::Printf(TEXT("y=%.0f: the courier's shield is untouched"), ShooterY), FMath::IsNearlyEqual(Courier->GetModel().Damage.Shield, 80.f, 1e-3f));
		TestTrue(FString::Printf(TEXT("y=%.0f: blocked shots raise a ShotBlocked cue"), ShooterY), Tally.ShotBlocked >= 1);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidFireLaneStraightAnyLane, "SkidPatrol.Game.Fire.LaneStraightAnyLane", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidFireLaneStraightAnyLane::RunTest(const FString& Parameters)
{
	// Once the courier is on the final straight the lane rule is off: a shot from either lane lands.
	const float Shooters[2] = {MainLaneY, ServiceLaneY};
	for (float ShooterY : Shooters)
	{
		FLaneCourse Course(3000.f, ShooterY, 127000.f);
		FSkidGameWorld W;
		ASkidCourier* Courier = nullptr;
		USkidCombatComponent* Combat = nullptr;
		if (!TestTrue(FString::Printf(TEXT("fire world up with shooter at y=%.0f"), ShooterY), SetUpLaneFire(W, *Course.Route, ShooterY, true, Courier, Combat)))
		{
			return false;
		}

		FLaneFireTally Tally;
		HoldFire(W, *Combat, Tally, 60);

		TestTrue(FString::Printf(TEXT("y=%.0f: shots from this lane damage the courier on the straight"), ShooterY), Tally.ShieldHits >= 1);
		TestEqual(FString::Printf(TEXT("y=%.0f: nothing is blocked on the straight"), ShooterY), Tally.ShotBlocked, 0);
		TestTrue(FString::Printf(TEXT("y=%.0f: the courier's shield took the hits"), ShooterY), Courier->GetModel().Damage.Shield < 80.f);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidFireLaneStraightOutOfRange, "SkidPatrol.Game.Fire.LaneStraightOutOfRange", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidFireLaneStraightOutOfRange::RunTest(const FString& Parameters)
{
	// Weapon range is 60 m. A courier on the straight at 62 m is past it: the shot never reaches it, so nothing lands
	// and nothing is blocked, even though the lane would have counted the shot had it reached.
	FLaneCourse Course(6200.f, MainLaneY, 127000.f);
	FSkidGameWorld W;
	ASkidCourier* Courier = nullptr;
	USkidCombatComponent* Combat = nullptr;
	if (!TestTrue(TEXT("fire world up"), SetUpLaneFire(W, *Course.Route, MainLaneY, true, Courier, Combat)))
	{
		return false;
	}

	FLaneFireTally Tally;
	HoldFire(W, *Combat, Tally, 60);

	TestEqual(TEXT("no shield hit at 62 m"), Tally.ShieldHits, 0);
	TestEqual(TEXT("no armour hit at 62 m"), Tally.ArmourHits, 0);
	TestEqual(TEXT("no ShotBlocked cue at 62 m"), Tally.ShotBlocked, 0);
	TestTrue(TEXT("the courier's shield is untouched at 62 m"), FMath::IsNearlyEqual(Courier->GetModel().Damage.Shield, 80.f, 1e-3f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidFireShotBlockedRateLimited, "SkidPatrol.Game.Fire.ShotBlockedRateLimited", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidFireShotBlockedRateLimited::RunTest(const FString& Parameters)
{
	const int32 Rates[4] = {30, 60, 120, 144};
	for (int32 Rate : Rates)
	{
		FLaneCourse Course(3000.f, ServiceLaneY, 35000.f);
		FSkidGameWorld W;
		ASkidCourier* Courier = nullptr;
		USkidCombatComponent* Combat = nullptr;
		if (!TestTrue(FString::Printf(TEXT("%d FPS: fire world up"), Rate), SetUpLaneFire(W, *Course.Route, ServiceLaneY, true, Courier, Combat)))
		{
			return false;
		}

		FLaneFireTally Tally;
		HoldFire(W, *Combat, Tally, Rate);

		TestTrue(FString::Printf(TEXT("%d FPS: blocked shots raise a cue"), Rate), Tally.ShotBlocked >= 1);
		TestTrue(FString::Printf(TEXT("%d FPS: at most five cues in two seconds (%d)"), Rate, Tally.ShotBlocked), Tally.ShotBlocked <= 5);
		// Cues are at least half a second apart, to a frame of slack on either side.
		const double Slack = 1.0 / Rate + 1e-3;
		for (int32 I = 1; I < Tally.ShotBlockedAt.Num(); ++I)
		{
			TestTrue(FString::Printf(TEXT("%d FPS: cues %d and %d are at least 0.5 s apart"), Rate, I - 1, I), Tally.ShotBlockedAt[I] - Tally.ShotBlockedAt[I - 1] >= 0.5 - Slack);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidFireHaltedCourierIgnoresShots, "SkidPatrol.Game.Fire.HaltedCourierIgnoresShots", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidFireHaltedCourierIgnoresShots::RunTest(const FString& Parameters)
{
	// A halted courier cannot be hit, so it is not a gated target at all: no damage and no blocked cue, even on the straight.
	FLaneCourse Course(3000.f, MainLaneY, 127000.f);
	FSkidGameWorld W;
	ASkidCourier* Courier = nullptr;
	USkidCombatComponent* Combat = nullptr;
	if (!TestTrue(TEXT("fire world up"), SetUpLaneFire(W, *Course.Route, MainLaneY, true, Courier, Combat)))
	{
		return false;
	}
	Courier->Halt();

	FLaneFireTally Tally;
	HoldFire(W, *Combat, Tally, 60);

	TestEqual(TEXT("a halted courier takes no shield hits"), Tally.ShieldHits, 0);
	TestEqual(TEXT("a halted courier takes no armour hits"), Tally.ArmourHits, 0);
	TestEqual(TEXT("a halted courier raises no ShotBlocked cue"), Tally.ShotBlocked, 0);
	TestTrue(TEXT("a halted courier keeps its shield"), FMath::IsNearlyEqual(Courier->GetModel().Damage.Shield, 80.f, 1e-3f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidFirePracticeDroneUngated, "SkidPatrol.Game.Fire.PracticeDroneUngated", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidFirePracticeDroneUngated::RunTest(const FString& Parameters)
{
	// With a lane context set, a practice drone still takes hits from either lane: only lane-gated targets follow the rule.
	FLaneCourse Course(3000.f, ServiceLaneY, 35000.f);
	FSkidGameWorld W;
	ASkidCourier* Courier = nullptr;
	USkidCombatComponent* Combat = nullptr;
	if (!TestTrue(TEXT("fire world up"), SetUpLaneFire(W, *Course.Route, ServiceLaneY, false, Courier, Combat)))
	{
		return false;
	}

	ASkidPracticeDrone* Drone = nullptr;
	for (TActorIterator<ASkidPracticeDrone> It(W.World); It; ++It)
	{
		Drone = *It;
		break;
	}
	if (!TestNotNull(TEXT("practice drone in the world"), Drone))
	{
		return false;
	}
	// Put the drone on the service-lane fire line, ahead of the skid.
	Drone->SetActorLocation(FVector(2000.f, ServiceLaneY, LaneFireStartZ), false, nullptr, ETeleportType::TeleportPhysics);

	FLaneFireTally Tally;
	HoldFire(W, *Combat, Tally, 60);

	TestTrue(TEXT("the practice drone takes a shield hit from the service lane"), Tally.ShieldHits >= 1);
	TestEqual(TEXT("the practice drone raises no ShotBlocked cue"), Tally.ShotBlocked, 0);
	return true;
}

#endif
