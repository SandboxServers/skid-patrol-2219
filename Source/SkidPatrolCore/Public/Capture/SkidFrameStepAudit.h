// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"
#include "SkidFixedStepClock.h"

/**
 * Proves that each capture frame ran exactly SkidCapture::StepsPerFrame fixed steps with nothing clamped or
 * discarded. The first violation latches; later checks keep that first error.
 */
struct SKIDPATROLCORE_API FSkidFrameStepAudit
{
	/** Checks one frame. Steps is what Advance returned for it. Returns false if this or an earlier frame failed. */
	bool Check(int32 Frame, int32 Steps, const FSkidFixedStepClock& Clock);

	bool HasFailed() const { return bFailed; }
	const FString& GetError() const { return Error; }

private:
	bool bFailed = false;
	FString Error;
};
