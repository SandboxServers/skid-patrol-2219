// Skid Patrol 2219

#include "Capture/SkidCaptureInputState.h"

namespace
{
	float ClampPress(float Value)
	{
		return FMath::Clamp(Value, 0.f, 1.f);
	}

	float ClampAxis(float Value)
	{
		return FMath::Clamp(Value, -1.f, 1.f);
	}
}

void FSkidCaptureInputState::Apply(const FSkidCaptureInput& Input)
{
	const float Value = Input.Value;
	switch (Input.Action)
	{
		case ESkidCaptureAction::ThrottlePress:
			ThrottleValue = ClampPress(Value);
			break;
		case ESkidCaptureAction::ThrottleRelease:
			ThrottleValue = 0.f;
			break;
		case ESkidCaptureAction::ReversePress:
			ReverseValue = ClampPress(Value);
			break;
		case ESkidCaptureAction::ReverseRelease:
			ReverseValue = 0.f;
			break;
		case ESkidCaptureAction::SteerLeftPress:
			SteerLeftValue = ClampPress(Value);
			break;
		case ESkidCaptureAction::SteerLeftRelease:
			SteerLeftValue = 0.f;
			break;
		case ESkidCaptureAction::SteerRightPress:
			SteerRightValue = ClampPress(Value);
			break;
		case ESkidCaptureAction::SteerRightRelease:
			SteerRightValue = 0.f;
			break;
		case ESkidCaptureAction::BoostPress:
			bBoostHeld = true;
			break;
		case ESkidCaptureAction::BoostRelease:
			bBoostHeld = false;
			break;
		case ESkidCaptureAction::FirePress:
			bFireHeld = true;
			break;
		case ESkidCaptureAction::FireRelease:
			bFireHeld = false;
			break;
		case ESkidCaptureAction::MoveX:
			MoveAxis.X = ClampAxis(Value);
			break;
		case ESkidCaptureAction::MoveY:
			MoveAxis.Y = ClampAxis(Value);
			break;
		case ESkidCaptureAction::AimX:
			AimAxis.X = ClampAxis(Value);
			break;
		case ESkidCaptureAction::AimY:
			AimAxis.Y = ClampAxis(Value);
			break;
		case ESkidCaptureAction::Reset:
			ReleaseAll();
			bResetPending = true;
			break;
		case ESkidCaptureAction::ReleaseAll:
			ReleaseAll();
			break;
	}
}

void FSkidCaptureInputState::ReleaseAll()
{
	ThrottleValue = 0.f;
	ReverseValue = 0.f;
	SteerLeftValue = 0.f;
	SteerRightValue = 0.f;
	bBoostHeld = false;
	bFireHeld = false;
	MoveAxis = FVector2D::ZeroVector;
	AimAxis = FVector2D::ZeroVector;
}

FSkidCaptureInputSnapshot FSkidCaptureInputState::Snapshot()
{
	FSkidCaptureInputSnapshot Snap;
	Snap.Throttle = FMath::Clamp(ThrottleValue - ReverseValue, -1.f, 1.f);
	Snap.Steer = FMath::Clamp(SteerRightValue - SteerLeftValue, -1.f, 1.f);
	Snap.Move = MoveAxis;
	Snap.AimStick = AimAxis;
	Snap.bBoost = bBoostHeld;
	Snap.bFire = bFireHeld;
	Snap.bResetEdge = bResetPending;
	bResetPending = false;
	return Snap;
}
