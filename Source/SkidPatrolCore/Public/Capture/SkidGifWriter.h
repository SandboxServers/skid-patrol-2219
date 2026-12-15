// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"

/**
 * GIF89a writer with a fixed 256-entry palette: a 6x7x6 RGB cube padded with black. A fixed palette keeps the
 * output byte-identical for identical input. No dithering and no resizing.
 *
 * Limits (each returns false with a named error and writes nothing): width at most 640, height at most 360,
 * delay at least 9 centiseconds (no faster than 11.1 fps), at most 48 frames, and buffer size W*H.
 * Finish() returns empty after any error.
 */
struct SKIDPATROLCORE_API FSkidGifWriter
{
	bool Begin(int32 Width, int32 Height, int32 DelayCs, FString& OutError);
	bool AddFrame(TConstArrayView<FColor> Pixels, FString& OutError);
	TArray<uint8> Finish();

	/** Palette index of the cube entry nearest to Color. Exposed for the round-trip test. */
	static uint8 PaletteIndex(FColor Color);

private:
	bool Fail(const TCHAR* Message, FString& OutError);

	TArray<uint8> Output;
	int32 ImageWidth = 0;
	int32 ImageHeight = 0;
	int32 Delay = 0;
	int32 FrameCount = 0;
	bool bBegun = false;
	bool bFailed = false;
	FString Error;
};
