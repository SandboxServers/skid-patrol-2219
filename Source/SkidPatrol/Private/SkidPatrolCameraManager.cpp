// Skid Patrol 2219

#include "SkidPatrolCameraManager.h"
#include "SkidPatrolSettings.h"

FMinimalViewInfo ASkidPatrolCameraManager::ComputeView(const FVector& TargetLocation, float TiltDegrees, float InHeight, float InFOV)
{
	const float Tilt = FMath::Clamp(TiltDegrees, 10.f, 15.f);
	const float Rad = FMath::DegreesToRadians(Tilt);
	FMinimalViewInfo View;
	// Sit behind the target (screen-down is -X) so the tilt shows the fronts of buildings.
	View.Location = TargetLocation + FVector(-InHeight * FMath::Tan(Rad), 0.f, InHeight);
	View.Rotation = FRotator(-(90.f - Tilt), 0.f, 0.f);
	View.FOV = InFOV;
	return View;
}

void ASkidPatrolCameraManager::UpdateViewTarget(FTViewTarget& OutVT, float DeltaTime)
{
	if (const AActor* Target = OutVT.Target)
	{
		const float FOV = OutVT.POV.FOV > 0.f ? OutVT.POV.FOV : DefaultFOV;
		OutVT.POV = ComputeView(Target->GetActorLocation(), USkidPatrolSettings::Get().CameraTiltDegrees, Height, FOV);
		return;
	}
	Super::UpdateViewTarget(OutVT, DeltaTime);
}
