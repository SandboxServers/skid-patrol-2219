// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"

namespace SkidCapture
{
	struct FRenderCvar
	{
		const TCHAR* Name;
		const TCHAR* Value;
	};

	/**
	 * Console settings a capture pins: a fixed 1280x720 window, no vsync, fixed scalability, and the post effects that
	 * change pixels from frame to frame switched off. Only effects listed in SuppressedEffects are claimed off.
	 */
	SKIDPATROL_API TArray<FRenderCvar> RenderCvarTable();

	/** Human-readable list of what the table switches off. Written to the manifest as "suppressed". */
	SKIDPATROL_API TArray<FString> SuppressedEffects();

	/**
	 * Applies the table through the console. Returns the names the console rejected (logged, not fatal: the manifest
	 * records what was applied through RenderCvarTable).
	 */
	SKIDPATROL_API TArray<FString> ApplyRenderCvars();
}
