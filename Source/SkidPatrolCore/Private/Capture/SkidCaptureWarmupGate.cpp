// Skid Patrol 2219

#include "Capture/SkidCaptureWarmupGate.h"

FSkidCaptureWarmupGate::FSkidCaptureWarmupGate()
{
}

FSkidCaptureWarmupGate::FSkidCaptureWarmupGate(const FConfig& InConfig)
	: Config(InConfig)
{
}

bool FSkidCaptureWarmupGate::Tick(const FSignals& Signals)
{
	if (bOpen)
	{
		return true;
	}

	const bool bSignalsClear = Signals.bLevelLoaded && Signals.bStreamingIdle && Signals.bNoPendingShaderCompiles && Signals.bNoPendingPsoCompiles;
	const bool bEnoughWarmup = WarmupFrames >= Config.MinWarmupFrames;
	const bool bNotHitch = Signals.WallMs < Config.HitchMs;

	if (bEnoughWarmup && bSignalsClear && bNotHitch)
	{
		bOpen = true;
		return true;
	}

	++WarmupFrames;
	return false;
}

void FSkidCaptureWarmupGate::NoteGameplayWall(double Ms)
{
	if (Ms >= Config.HitchMs)
	{
		bHitch = true;
	}
}
