// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"

namespace SkidCapture
{
	/** A lower-case name a file may take: [a-z0-9-], 1..40 characters. Shot names are checked against this. */
	SKIDPATROL_API bool IsSafeName(FStringView Name);

	/**
	 * Integer box filter to DstWidth, keeping the aspect ratio with integer math. Each output pixel averages the source
	 * pixels in its box, so the result does not depend on the platform's float rounding. Returns false on bad sizes.
	 */
	SKIDPATROL_API bool BoxDownscale(TConstArrayView<FColor> Source, FIntPoint SourceSize, int32 DstWidth, TArray<FColor>& OutPixels, FIntPoint& OutSize);

	/** PNG of BGRA pixels. Returns false with OutError set when the image wrapper cannot encode. */
	SKIDPATROL_API bool EncodePng(TConstArrayView<FColor> Pixels, FIntPoint Size, TArray<uint8>& OutPng, FString& OutError);
}
