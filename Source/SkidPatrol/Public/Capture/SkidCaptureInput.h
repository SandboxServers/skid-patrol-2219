// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"
#include "Capture/SkidCaptureInputState.h"
#include "SkidPatrolPlayerController.h"

namespace SkidCapture
{
	/**
	 * Maps a scripted input snapshot onto the controller's frame input. Device fields stay neutral and the cursor is
	 * invalid, so a scripted frame never moves the aim by mouse. Reset rides the controller's reset path.
	 */
	SKIDPATROL_API FSkidFrameInput ToFrameInput(const FSkidCaptureInputSnapshot& Snapshot, float CameraYawDeg = 0.f);
}
