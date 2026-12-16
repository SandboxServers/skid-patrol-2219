// Skid Patrol 2219

#include "SkidInterceptSim.h"
#include "SkidCombatFeedback.h"
#include "SkidCourierRoute.h"
#include "SkidCourierRouteFollower.h"
#include "SkidCourseLanes.h"
#include "SkidFixedStepClock.h"
#include "SkidInterceptObjective.h"
#include "SkidMovementModel.h"
#include "SkidPracticeDroneModel.h"
#include "SkidWeaponHeat.h"

namespace
{
	/** How far ahead along its own line the pilot looks for steering. */
	constexpr float LookaheadCm = 1500.f;
	/** A pilot that has run out of line chases the courier when the courier is more than this far ahead. */
	constexpr float ChaseGapCm = 4000.f;
	/** Within this distance of the route end, the pilot has run out of line. */
	constexpr float RouteEndSlackCm = 100.f;
	/** The closest-point search looks this many segments on from the last hit. */
	constexpr int32 SearchSegments = 4;

	/** A polyline measured by arc length, so progress and drift windows are distances along the line. */
	struct FLine
	{
		TArray<FVector2D> Points;
		TArray<float> Cumulative;
		float TotalCm = 0.f;

		void Build(const TArray<FVector2D>& InPoints)
		{
			Points = InPoints;
			Cumulative.Reset();
			Cumulative.Add(0.f);
			for (int32 i = 1; i < Points.Num(); ++i)
			{
				Cumulative.Add(Cumulative[i - 1] + FVector2D::Distance(Points[i - 1], Points[i]));
			}
			TotalCm = Cumulative.Last();
		}

		bool IsUsable() const { return Points.Num() >= 2; }

		float DistanceAtIndex(int32 Index) const
		{
			return Cumulative[FMath::Clamp(Index, 0, Cumulative.Num() - 1)];
		}

		/** Progress along the line of the point closest to Position. The search starts at Segment and moves Segment on. */
		float ProgressOf(FVector2D Position, int32& Segment) const
		{
			float BestDistance = TNumericLimits<float>::Max();
			float BestProgress = 0.f;
			int32 BestSegment = Segment;
			const int32 LastSegment = FMath::Min(Points.Num() - 2, Segment + SearchSegments - 1);
			for (int32 i = Segment; i <= LastSegment; ++i)
			{
				const FVector2D A = Points[i];
				const FVector2D AB = Points[i + 1] - A;
				const float LengthSq = AB.SizeSquared();
				const float T = LengthSq > 0.f ? FMath::Clamp(FVector2D::DotProduct(Position - A, AB) / LengthSq, 0.f, 1.f) : 0.f;
				const float Distance = FVector2D::Distance(Position, A + AB * T);
				if (Distance < BestDistance)
				{
					BestDistance = Distance;
					BestSegment = i;
					BestProgress = Cumulative[i] + FMath::Sqrt(LengthSq) * T;
				}
			}
			Segment = BestSegment;
			return BestProgress;
		}

		/** The point at a distance along the line, clamped to the ends. */
		FVector2D PointAt(float DistanceCm) const
		{
			const float D = FMath::Clamp(DistanceCm, 0.f, TotalCm);
			int32 i = 0;
			while (i < Points.Num() - 2 && Cumulative[i + 1] < D)
			{
				++i;
			}
			const float Length = Cumulative[i + 1] - Cumulative[i];
			const float T = Length > 0.f ? (D - Cumulative[i]) / Length : 0.f;
			return Points[i] + (Points[i + 1] - Points[i]) * T;
		}
	};

	/** Seeded draws (SplitMix64). Engine-free, so one seed gives the same draws on every platform. */
	struct FSeededDraws
	{
		uint64 State = 0;

		uint64 Next()
		{
			State += 0x9E3779B97F4A7C15ULL;
			uint64 Z = State;
			Z = (Z ^ (Z >> 30)) * 0xBF58476D1CE4E5B9ULL;
			Z = (Z ^ (Z >> 27)) * 0x94D049BB133111EBULL;
			return Z ^ (Z >> 31);
		}

		/** Uniform in -1..1. */
		double Signed()
		{
			const double Unit = static_cast<double>(Next() >> 11) * (1.0 / 9007199254740992.0);
			return Unit * 2.0 - 1.0;
		}
	};

	/** Folds one value into a running FNV-1a style hash. */
	void HashInto(uint64& Hash, int64 Value)
	{
		Hash ^= static_cast<uint64>(Value);
		Hash *= 0x100000001B3ULL;
	}

	/** Turns a vector by Radians. */
	FVector2D Rotated(FVector2D V, float Radians)
	{
		const float C = FMath::Cos(Radians);
		const float S = FMath::Sin(Radians);
		return FVector2D(C * V.X - S * V.Y, S * V.X + C * V.Y);
	}

	/** Modern-scheme input. The model takes unit intent only, so a far target means full throttle. */
	FSkidMovementInput ModernInput(FVector2D Intent, bool bDrift)
	{
		if (Intent.SizeSquared() > 1.f)
		{
			Intent.Normalize();
		}
		FSkidMovementInput Input;
		Input.Scheme = ESkidControlScheme::Modern;
		Input.MoveIntent = Intent;
		Input.bBoostDrift = bDrift;
		return Input;
	}
}

FSkidDamageSpec FSkidInterceptSim::CourierDamageSpec()
{
	FSkidDamageSpec Spec;
	Spec.MaxShield = 80.f;
	Spec.MaxArmour = 80.f;
	// The brief's courier stops on twenty hits. Shield regen would let a pilot that breaks fire for a few seconds
	// land extra hits, so the courier does not regenerate.
	Spec.ShieldRegenPerSecond = 0.f;
	return Spec;
}

FSkidInterceptSimResult FSkidInterceptSim::Run(const USkidCourierRoute* Route, ESkidReferencePilot Pilot, double FrameSeconds, const FSkidInterceptSimVariant& Variant)
{
	FSkidInterceptSimResult Result;
	if (!Route || Route->PathCm.Num() < 2 || !(FrameSeconds > 0.0))
	{
		return Result;
	}
	// A straight longer than the path would start before the courier does, and a gate with no length cannot be crossed.
	// Either would void the lane rule or the gate, so the run does not happen.
	if (Route->FinalStraightCm <= 0.f || Route->FinalStraightCm > Route->GetPathLengthCm() || FVector2D::DistSquared(Route->GateA, Route->GateB) <= 0.f)
	{
		return Result;
	}

	const bool bHasPilot = Pilot != ESkidReferencePilot::Idle;
	const bool bMain = Pilot == ESkidReferencePilot::MainChannel;
	const bool bClean = Pilot == ESkidReferencePilot::ServiceLaneClean;
	const bool bBotched = Pilot == ESkidReferencePilot::ServiceLaneBotched;
	const int32 ShooterLane = FSkidCourseLanes::LaneForBranch(bMain ? ESkidCourseBranch::MainChannel : ESkidCourseBranch::ServiceLane);

	// The drift window and the botch stall are both on the service lane, so both use its indices.
	FLine PilotLine;
	PilotLine.Build(bMain ? Route->MainChannelPlayerPathCm : Route->ServiceLanePlayerPathCm);
	if (bHasPilot && !PilotLine.IsUsable())
	{
		return Result;
	}
	const float DriftStartCm = PilotLine.IsUsable() ? PilotLine.DistanceAtIndex(Route->ServiceLaneDriftStartIndex) : 0.f;
	const float DriftEndCm = PilotLine.IsUsable() ? PilotLine.DistanceAtIndex(Route->ServiceLaneDriftEndIndex) : 0.f;

	FLine CourierLine;
	CourierLine.Build(Route->PathCm);
	FSkidCourierRouteFollower Courier;
	Courier.Init(Route->PathCm, Route->CruiseSpeedCmPerSec);
	const float StraightStartCm = Route->GetFinalStraightStartCm();

	FVector2D PilotPos = bHasPilot ? PilotLine.Points[0] : FVector2D::ZeroVector;
	int32 PilotSegment = 0;
	int32 PilotOnCourierSegment = 0;
	FSkidMovementState Motion;
	const FSkidMovementParams MoveParams;
	const FSkidWeaponSpec Weapon;
	FSkidWeaponHeat Heat;
	FSkidPracticeDroneModel CourierDrone;
	CourierDrone.Init(CourierDamageSpec());
	FSkidInterceptObjective Objective;
	float StallRemaining = 0.f;
	bool bStallSpent = false;
	const float StepSec = static_cast<float>(FSkidFixedStepClock::StepSeconds);
	const double StepSeconds = FSkidFixedStepClock::StepSeconds;

	// Variant knobs. The defaults (no hold, no error) leave every branch below as it was before they existed.
	const double LateStartSeconds = FMath::Max(0.0, Variant.LateStartSeconds);
	const bool bErrorOn = Variant.ControlErrorMagnitude > 0.0;
	const double ErrorMagnitude = FMath::Max(0.0, Variant.ControlErrorMagnitude);
	FSeededDraws Draws;
	Draws.State = Variant.Seed;
	uint64 TraceHash = 0xCBF29CE484222325ULL;

	// One fixed step. Returns true when the objective reaches its terminal state on this step.
	auto RunStep = [&](int64 StepIndex) -> bool
	{
		const double SimSeconds = static_cast<double>(StepIndex) * StepSeconds;

		const FVector2D CourierBefore = Courier.GetPosition();
		Courier.Step(StepSec);
		const FVector2D CourierPos = Courier.GetPosition();
		if (FSkidCourierRouteFollower::CrossedSegment(CourierBefore, CourierPos, Route->GateA, Route->GateB))
		{
			Objective.Raise(ESkidInterceptEvent::GateCrossed, SimSeconds);
		}

		if (bHasPilot)
		{
			// Two error draws on every fixed step, whatever the pilot is doing, so the draws stay on the step clock.
			const double SteerDraw = bErrorOn ? Draws.Signed() : 0.0;
			const double ThrustDraw = bErrorOn ? Draws.Signed() : 0.0;

			const float Progress = PilotLine.ProgressOf(PilotPos, PilotSegment);
			FVector2D Intent = FVector2D::ZeroVector;
			bool bDrift = false;

			if (Progress < PilotLine.TotalCm - RouteEndSlackCm)
			{
				Intent = PilotLine.PointAt(Progress + LookaheadCm) - PilotPos;
				if (bClean)
				{
					bDrift = Progress >= DriftStartCm && Progress < DriftEndCm;
				}
				if (bBotched && !bStallSpent && Progress >= DriftStartCm && SimSeconds >= LateStartSeconds)
				{
					StallRemaining = Route->BotchedStallSeconds;
					bStallSpent = true;
				}
			}
			else
			{
				// Route end: hold, unless the courier is well ahead of the pilot on its own line, then close on it.
				const FVector2D Gap = CourierPos - PilotPos;
				if (Gap.Size() > ChaseGapCm && Courier.GetDistanceCm() > CourierLine.ProgressOf(PilotPos, PilotOnCourierSegment))
				{
					Intent = Gap;
				}
			}

			if (StallRemaining > 0.f)
			{
				StallRemaining -= StepSec;
				Intent = FVector2D::ZeroVector;
				Motion.Velocity = FVector2D::ZeroVector;
			}

			if (SimSeconds < LateStartSeconds)
			{
				// Holding still: the pilot does not steer, thrust or move until the late start has passed.
				Motion.Velocity = FVector2D::ZeroVector;
			}
			else
			{
				FSkidMovementInput Input = ModernInput(bErrorOn ? Rotated(Intent, static_cast<float>(ErrorMagnitude * SteerDraw)) : Intent, bDrift);
				if (bErrorOn)
				{
					const float ThrustScale = FMath::Max(0.f, static_cast<float>(1.0 + ErrorMagnitude * ThrustDraw));
					Input.MoveIntent *= ThrustScale;
					if (Input.MoveIntent.SizeSquared() > 1.f)
					{
						Input.MoveIntent.Normalize();
					}
				}
				Motion = FSkidMovementModel::Step(Motion, Input, MoveParams, StepSec);
				PilotPos += Motion.Velocity * StepSec;
			}
			HashInto(TraceHash, FMath::RoundToInt64(PilotPos.X * 100.0));
			HashInto(TraceHash, FMath::RoundToInt64(PilotPos.Y * 100.0));
		}

		// Shots: held only when in range and the lane rule passes. The weapon's own cadence and heat decide the rest.
		const float Gap = FVector2D::Distance(PilotPos, CourierPos);
		if (bHasPilot && Result.FirstInRangeSeconds == 0.0 && Gap <= Weapon.RangeCm)
		{
			Result.FirstInRangeSeconds = SimSeconds;
		}
		const bool bShootable = bHasPilot && !CourierDrone.IsDestroyed() && Gap <= Weapon.RangeCm && FSkidCourseLanes::ShotCounts(ShooterLane, FSkidCourseLanes::CourierLane, Courier.GetDistanceCm(), StraightStartCm);
		const FSkidWeaponStepResult Shot = Heat.Step(Weapon, StepSec, bShootable);
		if (Shot.bFired)
		{
			if (Result.ShotsFired == 0)
			{
				Result.FirstShotSeconds = SimSeconds;
			}
			++Result.ShotsFired;
			const TOptional<ESkidCombatFeedback> Feedback = CourierDrone.ApplyHit(Weapon.DamagePerHit);
			if (Feedback.IsSet())
			{
				++Result.HitsLanded;
				if (Feedback.GetValue() == ESkidCombatFeedback::Destroyed)
				{
					Courier.Halt();
					Objective.Raise(ESkidInterceptEvent::CourierStopped, SimSeconds);
				}
			}
		}
		CourierDrone.Step(StepSec);

		return Objective.SettleStep(StepIndex);
	};

	// The frame time only groups whole fixed steps. The steps, and so the result, are the same at every frame rate.
	FSkidFixedStepClock Clock;
	double FrameClock = 0.0;
	int64 StepIndex = 0;
	bool bEnded = false;
	while (!bEnded && FrameClock < MaxSimSeconds)
	{
		FrameClock += FrameSeconds;
		const int32 Steps = Clock.Advance(FrameSeconds);
		for (int32 Step = 0; Step < Steps && !bEnded; ++Step)
		{
			++StepIndex;
			bEnded = RunStep(StepIndex);
		}
	}

	if (Objective.IsTerminal())
	{
		Result.bWon = Objective.GetState() == ESkidInterceptState::Won;
		Result.bGateCrossed = Objective.GetState() == ESkidInterceptState::FailedEscaped;
		Result.TerminalSeconds = Objective.GetTerminalSeconds();
	}
	Result.PilotTraceHash = bHasPilot ? TraceHash : 0;
	return Result;
}

float FSkidInterceptSim::MeasurePar(const USkidCourierRoute* Route)
{
	const FSkidInterceptSimResult Clean = Run(Route, ESkidReferencePilot::ServiceLaneClean, FSkidFixedStepClock::StepSeconds);
	if (!Clean.bWon)
	{
		return 0.f;
	}
	return static_cast<float>(FMath::CeilToDouble(Clean.TerminalSeconds));
}
