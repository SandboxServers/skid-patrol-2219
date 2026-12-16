// Skid Patrol 2219

#include "Capture/SkidCaptureLaunchArgs.h"

FSkidCaptureLaunchArgs FSkidCaptureLaunchArgs::Parse(const TCHAR* CommandLine)
{
	FSkidCaptureLaunchArgs Args;
	if (!CommandLine)
	{
		return Args;
	}

	FString Value;
	if (FParse::Value(CommandLine, TEXT("-SkidCapture="), Value))
	{
		Args.RequestPath = Value;
	}
	if (FParse::Value(CommandLine, TEXT("-SkidCaptureOut="), Value) && !Value.IsEmpty())
	{
		Args.OutDir = Value;
	}
	if (FParse::Value(CommandLine, TEXT("-SkidCaptureProbe="), Value))
	{
		Args.ProbePath = Value;
	}
	return Args;
}
