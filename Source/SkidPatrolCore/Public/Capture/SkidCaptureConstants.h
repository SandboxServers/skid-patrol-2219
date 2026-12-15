// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"
#include "SkidFixedStepClock.h"

/**
 * Protocol limits for the capture hook. These are contract values shared with the factory's verify stage
 * (factory/lib/verify.mjs), not gameplay tuning. Nothing here reads a file or a setting.
 */
namespace SkidCapture
{
	static constexpr int32 FixedFps = 60;
	static constexpr int32 StepsPerFrame = 2;
	static constexpr int32 MinWarmupFrames = 120;
	/** Equals load_frame_ms in factory/perf-budget.json. The adapter passes the value in; this is the default. */
	static constexpr double DefaultHitchMs = 250.0;
	static constexpr int32 MaxClipFrames = 480;
	static constexpr int32 FrameLimitPad = 60;
	static constexpr int32 HardFrameCap = 3600;
	static constexpr int32 ClipStride = 5;
	static constexpr int32 GifDelayCs = 9;
	static constexpr int32 GifMaxWidth = 640;
	static constexpr int32 GifMaxHeight = 360;
	static constexpr int32 GifMaxFrames = 48;
	static constexpr int32 MaxInputs = 2000;
	static constexpr int32 MaxShots = 24;
	static constexpr int32 MaxClips = 2;
	static constexpr int32 MaxFrameIndex = 1000000;
	static constexpr int32 MaxSeed = 2147483647;
	static constexpr int32 MaxCriterionLength = 400;
	static constexpr int32 MaxMapPathLength = 180;
	static constexpr int32 MaxShotNameLength = 40;
	static constexpr int32 ManifestSchema = 1;
	static constexpr int32 FrameWidth = 1280;
	static constexpr int32 FrameHeight = 720;
	static constexpr const TCHAR* Resolution = TEXT("1280x720");

	/** One simulation step is 1/120 s, so two steps make one 60 fps frame. Checked at compile time. */
	static_assert(StepsPerFrame * FSkidFixedStepClock::StepSeconds * FixedFps > 0.9999 && StepsPerFrame * FSkidFixedStepClock::StepSeconds * FixedFps < 1.0001,
		"Two fixed steps must make exactly one fixed 60 fps frame");
}
