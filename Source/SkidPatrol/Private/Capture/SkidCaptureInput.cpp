// Skid Patrol 2219

#include "Capture/SkidCaptureInput.h"

namespace SkidCapture
{
	FSkidFrameInput ToFrameInput(const FSkidCaptureInputSnapshot& Snapshot, float CameraYawDeg)
	{
		FSkidFrameInput Frame;
		Frame.Throttle = Snapshot.Throttle;
		Frame.Steer = Snapshot.Steer;
		Frame.Move = Snapshot.Move;
		Frame.AimStick = Snapshot.AimStick;
		Frame.bBoost = Snapshot.bBoost;
		Frame.bFire = Snapshot.bFire;
		Frame.bReset = Snapshot.bResetEdge;
		Frame.bCursorValid = false;
		Frame.CameraYawDeg = CameraYawDeg;
		return Frame;
	}
}
