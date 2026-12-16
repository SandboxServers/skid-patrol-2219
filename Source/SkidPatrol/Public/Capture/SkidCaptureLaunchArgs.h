// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"

/**
 * Command-line switches for the capture hook. Absent switches leave the game untouched:
 *   -SkidCapture=<capture.json>   run a capture request (scripts/unreal/capture.ps1 -Capture)
 *   -SkidCaptureOut=<dir>         where shots, clips and manifest.json go (default out/verify)
 *   -SkidCaptureProbe=<file>      write the probe file and exit (capture.ps1 -Preflight)
 */
struct SKIDPATROL_API FSkidCaptureLaunchArgs
{
	FString RequestPath;
	FString OutDir = TEXT("out/verify");
	FString ProbePath;

	/** Parses the switches out of a command line. Pure: takes the string, reads nothing else. */
	static FSkidCaptureLaunchArgs Parse(const TCHAR* CommandLine);

	bool IsCapture() const { return !RequestPath.IsEmpty(); }
	bool IsProbe() const { return !ProbePath.IsEmpty(); }
};
