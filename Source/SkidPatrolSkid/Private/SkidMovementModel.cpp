// Skid Patrol 2219

#include "SkidMovementModel.h"

FVector2D FSkidMovementModel::Forward(float HeadingDeg)
{
	const float Rad = FMath::DegreesToRadians(HeadingDeg);
	return FVector2D(FMath::Cos(Rad), FMath::Sin(Rad));
}

float FSkidMovementModel::TurnToward(float FromDeg, float ToDeg, float MaxDeltaDeg)
{
	const float Limit = FMath::Max(0.f, MaxDeltaDeg);
	const float Delta = FMath::Clamp(FRotator::NormalizeAxis(ToDeg - FromDeg), -Limit, Limit);
	return FRotator::NormalizeAxis(FromDeg + Delta);
}

FSkidMovementState FSkidMovementModel::Step(const FSkidMovementState& State, const FSkidMovementInput& Input, const FSkidMovementParams& Params, float DeltaSeconds)
{
	FSkidMovementState Out = State;
	if (DeltaSeconds <= 0.f)
	{
		return Out;
	}

	const float Boost = Input.bBoostDrift ? Params.BoostMultiplier : 1.f;
	FVector2D Velocity = State.Velocity;
	bool bDrive = false;

	if (Input.Scheme == ESkidControlScheme::Classic)
	{
		const float Throttle = FMath::Clamp(Input.Throttle, -1.f, 1.f);
		const float Steer = FMath::Clamp(Input.Steer, -1.f, 1.f);

		Out.HeadingDeg = FRotator::NormalizeAxis(State.HeadingDeg + Steer * Params.TurnRateDeg * DeltaSeconds);
		const FVector2D Fwd = Forward(Out.HeadingDeg);

		Velocity += Fwd * (Throttle * Params.Thrust * Boost * DeltaSeconds);
		bDrive = !FMath::IsNearlyZero(Throttle);
	}
	else
	{
		// Modern: the hull turns toward world-space intent and thrust follows the intent, not the hull.
		FVector2D Intent = Input.MoveIntent;
		if (Intent.SizeSquared() > 1.f)
		{
			Intent = Intent.GetSafeNormal();
		}
		const bool bHasIntent = Intent.Size() > 1e-3f;
		if (bHasIntent)
		{
			const float TargetDeg = FMath::RadiansToDegrees(FMath::Atan2(Intent.Y, Intent.X));
			Out.HeadingDeg = FSkidMovementModel::TurnToward(State.HeadingDeg, TargetDeg, Params.TurnRateDeg * DeltaSeconds);
		}
		else
		{
			Out.HeadingDeg = State.HeadingDeg;
		}
		Velocity += Intent * (Params.Thrust * Boost * DeltaSeconds);
		bDrive = bHasIntent;
	}

	const FVector2D Fwd = Forward(Out.HeadingDeg);
	const FVector2D Right(-Fwd.Y, Fwd.X);

	// Kill sideways slide by grip; boost-drift keeps the slide.
	const float Grip = Input.bBoostDrift ? Params.DriftGrip : Params.Grip;
	const float Along = FVector2D::DotProduct(Velocity, Fwd);
	const float Across = FVector2D::DotProduct(Velocity, Right) * FMath::Exp(-Grip * DeltaSeconds);
	Velocity = Fwd * Along + Right * Across;

	if (!bDrive)
	{
		Velocity *= FMath::Exp(-Params.Drag * DeltaSeconds);
	}

	// Speed cap. Bleed 0 snaps to the target cap, as in issue 2. Bleed above 0 falls toward it linearly.
	const float TargetCap = Params.MaxSpeed * Boost;
	float Cap = State.SpeedCap > 0.f ? State.SpeedCap : TargetCap;
	if (Params.BoostBleedSeconds <= 0.f || TargetCap >= Cap)
	{
		Cap = TargetCap;
	}
	else
	{
		const float Rate = FMath::Max(0.f, (Params.MaxSpeed * Params.BoostMultiplier - Params.MaxSpeed) / Params.BoostBleedSeconds);
		Cap = FMath::Max(TargetCap, Cap - Rate * DeltaSeconds);
	}
	Out.SpeedCap = Cap;

	if (Velocity.SizeSquared() > Cap * Cap)
	{
		Velocity = Velocity.GetSafeNormal() * Cap;
	}
	Out.Velocity = Velocity;
	return Out;
}
