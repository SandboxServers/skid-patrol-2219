// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"

/**
 * Decides when the first gameplay frame of a capture may start. The gate cannot see the future, so it applies
 * the live form of the load rule (a frame of HitchMs or more is never the opening frame) together with four
 * idle signals and a minimum count of warm-up ticks. The offline #65 check in the adapter confirms that no
 * warm-up frame leaked into the evidence.
 */
struct SKIDPATROLCORE_API FSkidCaptureWarmupGate
{
	struct FConfig
	{
		int32 MinWarmupFrames = 120;
		/** From load_frame_ms in factory/perf-budget.json. The adapter passes it in. */
		double HitchMs = 250.0;
	};

	struct FSignals
	{
		bool bLevelLoaded = false;
		bool bStreamingIdle = false;
		bool bNoPendingShaderCompiles = false;
		bool bNoPendingPsoCompiles = false;
		/** Wall-clock length of this tick in milliseconds. */
		double WallMs = 0.0;
	};

	FSkidCaptureWarmupGate();
	explicit FSkidCaptureWarmupGate(const FConfig& InConfig);

	/**
	 * Called once per tick before gameplay. Returns true on the opening tick and every tick after it. A closed
	 * tick is counted as a warm-up frame; the opening tick is frame 0 and is not counted.
	 */
	bool Tick(const FSignals& Signals);

	bool IsOpen() const { return bOpen; }
	int32 GetWarmupFrames() const { return WarmupFrames; }

	/** Notes the wall time of a gameplay frame. A frame of HitchMs or more sets HadHitch(). It never aborts. */
	void NoteGameplayWall(double Ms);
	bool HadHitch() const { return bHitch; }

private:
	FConfig Config;
	int32 WarmupFrames = 0;
	bool bOpen = false;
	bool bHitch = false;
};
