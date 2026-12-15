// Skid Patrol 2219

#include "SkidModernControls.h"

FVector2D FSkidModernControls::ShapeMoveIntent(FVector2D Raw, float DeadZone)
{
	const float Mag = Raw.Size();
	if (Mag <= DeadZone || Mag <= KINDA_SMALL_NUMBER)
	{
		return FVector2D::ZeroVector;
	}
	const float Scaled = FMath::Min(1.f, (Mag - DeadZone) / FMath::Max(KINDA_SMALL_NUMBER, 1.f - DeadZone));
	return Raw / Mag * Scaled;
}

FVector2D FSkidModernControls::CameraToWorld(FVector2D CameraIntent, float CameraYawDeg)
{
	const float Rad = FMath::DegreesToRadians(CameraYawDeg);
	const FVector2D Forward(FMath::Cos(Rad), FMath::Sin(Rad));
	const FVector2D Right(-Forward.Y, Forward.X);
	return Forward * CameraIntent.Y + Right * CameraIntent.X;
}

bool FSkidModernControls::IntersectHoverPlane(const FVector& RayOrigin, const FVector& RayDir, float HoverZ, FVector2D& OutPoint)
{
	if (FMath::Abs(RayDir.Z) < KINDA_SMALL_NUMBER)
	{
		return false;
	}
	const double T = (static_cast<double>(HoverZ) - RayOrigin.Z) / RayDir.Z;
	if (T <= 0.0)
	{
		return false;
	}
	const FVector Hit = RayOrigin + RayDir * T;
	OutPoint = FVector2D(Hit.X, Hit.Y);
	return true;
}

void FSkidAimState::UpdateFromCursor(bool bRayValid, const FVector& Origin, const FVector& Dir, float HoverZ, FVector2D SkidXY)
{
	if (!bRayValid)
	{
		return;
	}
	FVector2D Point;
	if (!FSkidModernControls::IntersectHoverPlane(Origin, Dir, HoverZ, Point))
	{
		return;
	}
	const FVector2D ToPoint = Point - SkidXY;
	if (ToPoint.Size() < 1.f)
	{
		return;
	}
	AimPoint = Point;
	AimDirection = ToPoint.GetSafeNormal();
	bHasAim = true;
}

void FSkidAimState::UpdateFromStick(FVector2D Raw, FVector2D SkidXY, float ReticleRangeCm)
{
	if (Raw.Size() <= FSkidModernControls::StickDeadZone)
	{
		return;
	}
	AimDirection = Raw.GetSafeNormal();
	AimPoint = SkidXY + AimDirection * ReticleRangeCm;
	bHasAim = true;
}
