// Skid Patrol 2219

#include "Misc/AutomationTest.h"
#include "HAL/IConsoleManager.h"
#include "SkidFixedStepClock.h"
#include "SkidMovementModel.h"
#include "SkidPawn.h"
#include "SkidHoverMovementComponent.h"
#include "SkidTestWorld.h"

#if WITH_DEV_AUTOMATION_TESTS

DEFINE_LOG_CATEGORY_STATIC(LogSkidBleedTest, Log, All);

namespace
{
	constexpr float BleedDt = static_cast<float>(FSkidFixedStepClock::StepSeconds);

	/**
	 * Reference copy of the issue-2 model step (git HEAD, before boost bleed). Kept verbatim so that bleed 0 can be
	 * checked against the shipped behaviour. Do not change it to match the new model.
	 */
	FSkidMovementState ReferenceStepIssue2(const FSkidMovementState& State, const FSkidMovementInput& Input, const FSkidMovementParams& Params, float DeltaSeconds)
	{
		FSkidMovementState Out = State;
		if (DeltaSeconds <= 0.f)
		{
			return Out;
		}

		const float Throttle = FMath::Clamp(Input.Throttle, -1.f, 1.f);
		const float Steer = FMath::Clamp(Input.Steer, -1.f, 1.f);
		const float Boost = Input.bBoostDrift ? Params.BoostMultiplier : 1.f;

		Out.HeadingDeg = FRotator::NormalizeAxis(State.HeadingDeg + Steer * Params.TurnRateDeg * DeltaSeconds);
		const FVector2D Fwd = FSkidMovementModel::Forward(Out.HeadingDeg);
		const FVector2D Right(-Fwd.Y, Fwd.X);

		FVector2D Velocity = State.Velocity + Fwd * (Throttle * Params.Thrust * Boost * DeltaSeconds);

		// Kill sideways slide by grip; boost-drift keeps the slide.
		const float Grip = Input.bBoostDrift ? Params.DriftGrip : Params.Grip;
		const float Along = FVector2D::DotProduct(Velocity, Fwd);
		const float Across = FVector2D::DotProduct(Velocity, Right) * FMath::Exp(-Grip * DeltaSeconds);
		Velocity = Fwd * Along + Right * Across;

		if (FMath::IsNearlyZero(Throttle))
		{
			Velocity *= FMath::Exp(-Params.Drag * DeltaSeconds);
		}

		const float Cap = Params.MaxSpeed * Boost;
		if (Velocity.SizeSquared() > Cap * Cap)
		{
			Velocity = Velocity.GetSafeNormal() * Cap;
		}
		Out.Velocity = Velocity;
		return Out;
	}

	FSkidMovementInput ClassicInput(float Throttle, float Steer, bool bBoost)
	{
		FSkidMovementInput In;
		In.Scheme = ESkidControlScheme::Classic;
		In.Throttle = Throttle;
		In.Steer = Steer;
		In.bBoostDrift = bBoost;
		return In;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidBleedZeroIsAbrupt, "SkidPatrol.Skid.Bleed.ZeroIsAbrupt", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidBleedZeroIsAbrupt::RunTest(const FString& Parameters)
{
	FSkidMovementParams Params;
	Params.BoostBleedSeconds = 0.f;

	// Boosted speed released with no throttle: the cap snaps to 2400 on the first step.
	FSkidMovementState State;
	State.Velocity = FVector2D(3600.0, 0.0);
	const FSkidMovementState After = FSkidMovementModel::Step(State, ClassicInput(0.f, 0.f, false), Params, BleedDt);
	TestTrue(FString::Printf(TEXT("speed drops to 2400 or below after one step (%.2f)"), After.Velocity.Size()), After.Velocity.Size() <= 2400.0 + 1e-3);

	// Bleed 0 must match the issue-2 model exactly over a mixed 2 s script.
	FSkidMovementState Model;
	FSkidMovementState Reference;
	double MaxVelocityGap = 0.0;
	double MaxHeadingGap = 0.0;
	for (int32 I = 0; I < 240; ++I)
	{
		const double Seconds = I * static_cast<double>(BleedDt);
		FSkidMovementInput In;
		if (Seconds < 0.5)
		{
			In = ClassicInput(1.f, 0.5f, false);
		}
		else if (Seconds < 1.0)
		{
			In = ClassicInput(1.f, 0.f, true);
		}
		else if (Seconds < 1.5)
		{
			In = ClassicInput(0.f, -0.3f, false);
		}
		else
		{
			In = ClassicInput(1.f, 0.f, false);
		}

		Model = FSkidMovementModel::Step(Model, In, Params, BleedDt);
		Reference = ReferenceStepIssue2(Reference, In, Params, BleedDt);
		MaxVelocityGap = FMath::Max(MaxVelocityGap, static_cast<double>(FVector2D::Distance(Model.Velocity, Reference.Velocity)));
		MaxHeadingGap = FMath::Max(MaxHeadingGap, static_cast<double>(FMath::Abs(Model.HeadingDeg - Reference.HeadingDeg)));
	}
	TestTrue(FString::Printf(TEXT("bleed 0 matches the issue-2 velocity within 1e-3 cm/s (max gap %.6f)"), MaxVelocityGap), MaxVelocityGap <= 1e-3);
	TestTrue(FString::Printf(TEXT("bleed 0 matches the issue-2 heading within 1e-3 deg (max gap %.6f)"), MaxHeadingGap), MaxHeadingGap <= 1e-3);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidBleedReachesCapInTime, "SkidPatrol.Skid.Bleed.ReachesCapInTime", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidBleedReachesCapInTime::RunTest(const FString& Parameters)
{
	const float Bleeds[] = {0.3f, 0.6f};
	for (const float BleedSeconds : Bleeds)
	{
		FSkidMovementParams Params;
		Params.BoostBleedSeconds = BleedSeconds;

		// Boost for 1 s with throttle held, so the cap is what limits speed. Then release boost but keep throttle.
		FSkidMovementState State;
		for (int32 I = 0; I < 120; ++I)
		{
			State = FSkidMovementModel::Step(State, ClassicInput(1.f, 0.f, true), Params, BleedDt);
		}
		TestNearlyEqual(TEXT("boost reaches 3600 cm/s"), State.Velocity.Size(), 3600.0, 1.0);

		const int32 TargetSteps = FMath::RoundToInt(BleedSeconds / BleedDt);
		// One common window for every arm, so the distances compare. It covers the longest bleed plus 0.1 s.
		const double Window = 0.7;
		const int32 WindowSteps = FMath::RoundToInt(Window / BleedDt);

		double PrevSpeed = State.Velocity.Size();
		double DistanceBleed = 0.0;
		bool bMonotone = true;
		double SpeedBeforeArrival = 0.0;
		double SpeedAfterArrival = 0.0;
		FString Curve;
		for (int32 K = 1; K <= WindowSteps; ++K)
		{
			State = FSkidMovementModel::Step(State, ClassicInput(1.f, 0.f, false), Params, BleedDt);
			const double Speed = State.Velocity.Size();
			DistanceBleed += Speed * BleedDt;
			bMonotone &= Speed <= PrevSpeed + 1e-3;
			PrevSpeed = Speed;

			if (K == TargetSteps - 2)
			{
				SpeedBeforeArrival = Speed;
			}
			if (K == TargetSteps + 1)
			{
				SpeedAfterArrival = Speed;
			}
			if (K % 6 == 0)
			{
				Curve += FString::Printf(TEXT(" %.0f@%.2fs"), Speed, K * BleedDt);
			}
		}

		// Distance the same window would cover if the cap dropped at once: the difference is the cost of the bleed.
		FSkidMovementState Abrupt;
		FSkidMovementParams AbruptParams = Params;
		AbruptParams.BoostBleedSeconds = 0.f;
		for (int32 I = 0; I < 120; ++I)
		{
			Abrupt = FSkidMovementModel::Step(Abrupt, ClassicInput(1.f, 0.f, true), AbruptParams, BleedDt);
		}
		double DistanceAbrupt = 0.0;
		FString AbruptCurve;
		for (int32 K = 1; K <= WindowSteps; ++K)
		{
			Abrupt = FSkidMovementModel::Step(Abrupt, ClassicInput(1.f, 0.f, false), AbruptParams, BleedDt);
			DistanceAbrupt += Abrupt.Velocity.Size() * BleedDt;
			if (K % 6 == 0)
			{
				AbruptCurve += FString::Printf(TEXT(" %.0f@%.2fs"), Abrupt.Velocity.Size(), K * BleedDt);
			}
		}

		UE_LOG(LogSkidBleedTest, Log, TEXT("bleed %.1fs: cap curve%s"), BleedSeconds, *Curve);
		UE_LOG(LogSkidBleedTest, Log, TEXT("bleed 0.0s: cap curve%s"), *AbruptCurve);
		UE_LOG(LogSkidBleedTest, Log, TEXT("bleed %.1fs: distance over %.2fs = %.1f cm, abrupt = %.1f cm, carried further than abrupt by %.1f cm"), BleedSeconds, Window, DistanceBleed, DistanceAbrupt, DistanceBleed - DistanceAbrupt);

		TestTrue(FString::Printf(TEXT("bleed %.1fs: still above 2400 two steps before arrival (%.1f)"), BleedSeconds, SpeedBeforeArrival), SpeedBeforeArrival > 2400.0);
		TestTrue(FString::Printf(TEXT("bleed %.1fs: at 2400 one step after arrival (%.3f)"), BleedSeconds, SpeedAfterArrival), SpeedAfterArrival <= 2401.0);
		TestTrue(FString::Printf(TEXT("bleed %.1fs: speed never rises during the bleed"), BleedSeconds), bMonotone);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidBleedConsoleOverride, "SkidPatrol.Skid.Bleed.ConsoleOverride", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidBleedConsoleOverride::RunTest(const FString& Parameters)
{
	IConsoleVariable* CVar = IConsoleManager::Get().FindConsoleVariable(TEXT("skid.Skid.BoostBleedSeconds"));
	TestTrue(TEXT("the bleed CVar is registered"), CVar != nullptr);
	if (!CVar)
	{
		return false;
	}

	FSkidTestWorld W;
	ASkidPawn* Pawn = W.SpawnSkid(FVector(0.f, 0.f, 200.f), 0.f);
	USkidHoverMovementComponent* Move = Pawn->GetSkidMovement();

	// Bleed 0.3 s from the CVar, with the skid's own Params at 0.
	CVar->Set(0.3f, ECVF_SetByCode);
	FSkidTestWorld::Drive(Pawn, 1.f, 0.f, true, 1.f, BleedDt);
	TestNearlyEqual(TEXT("boost reaches 3600 cm/s"), static_cast<double>(Move->GetSpeed()), 3600.0, 1.0);
	FSkidTestWorld::Drive(Pawn, 0.f, 0.f, false, 0.1f, BleedDt);
	const double BleedingSpeed = Move->GetSpeed();
	TestTrue(FString::Printf(TEXT("CVar 0.3 keeps speed above 2600 after a 0.1 s coast (%.1f)"), BleedingSpeed), BleedingSpeed > 2600.0);

	// -1 hands control back to Params (0): the cap snaps down on the next step.
	CVar->Set(-1.f, ECVF_SetByCode);
	FSkidTestWorld::Drive(Pawn, 1.f, 0.f, true, 1.f, BleedDt);
	FSkidTestWorld::Drive(Pawn, 0.f, 0.f, false, BleedDt, BleedDt);
	const double AbruptSpeed = Move->GetSpeed();
	TestTrue(FString::Printf(TEXT("CVar -1 uses Params and drops to 2400 or below immediately (%.1f)"), AbruptSpeed), AbruptSpeed <= 2400.0 + 1e-3);

	CVar->Set(-1.f, ECVF_SetByCode);
	return true;
}

#endif
