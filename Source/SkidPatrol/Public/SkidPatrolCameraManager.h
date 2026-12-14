// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"
#include "Camera/PlayerCameraManager.h"
#include "SkidPatrolCameraManager.generated.h"

/** Near top-down camera: looks down at the view target, tilted 10-15 degrees off vertical. */
UCLASS()
class SKIDPATROL_API ASkidPatrolCameraManager : public APlayerCameraManager
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Camera")
	float Height = 2600.f;

	/** Camera pose for a target, given tilt in degrees from vertical (clamped to 10-15). */
	static FMinimalViewInfo ComputeView(const FVector& TargetLocation, float TiltDegrees, float Height, float FOV);

protected:
	virtual void UpdateViewTarget(FTViewTarget& OutVT, float DeltaTime) override;
};
