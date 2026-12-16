// Skid Patrol 2219

#include "Capture/SkidFrameStepAudit.h"
#include "Capture/SkidCaptureConstants.h"

bool FSkidFrameStepAudit::Check(int32 Frame, int32 Steps, const FSkidFixedStepClock& Clock)
{
	if (bFailed)
	{
		return false;
	}

	if (Steps != SkidCapture::StepsPerFrame)
	{
		bFailed = true;
		Error = FString::Printf(TEXT("frame %d ran %d steps"), Frame, Steps);
		return false;
	}

	if (Clock.WasClampedLastFrame() || Clock.GetLastDiscardedSeconds() != 0.0)
	{
		bFailed = true;
		Error = FString::Printf(TEXT("frame %d discarded %.6f s"), Frame, Clock.GetLastDiscardedSeconds());
		return false;
	}

	return true;
}
