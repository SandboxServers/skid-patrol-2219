// Skid Patrol 2219

#include "SkidMovementModel.h"

FVector2D FSkidMovementModel::Forward(float HeadingDeg)
{
	const float Rad = FMath::DegreesToRadians(HeadingDeg);
	return FVector2D(FMath::Cos(Rad), FMath::Sin(Rad));
}

FSkidMovementState FSkidMovementModel::Step(const FSkidMovementState& State, const FSkidMovementInput& Input, const FSkidMovementParams& Params, float DeltaSeconds)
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
	const FVector2D Fwd = Forward(Out.HeadingDeg);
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
