// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"

namespace SkidCapture
{
	/** The probe file's schema. capture.ps1 -Preflight reads it to know the hook is in this build. */
	static constexpr int32 ProbeSchema = 1;

	/** The probe JSON: {"hook":"skid-capture","schema":1,"engine_version":"..."}. Pure apart from the file write. */
	SKIDPATROL_API FString ProbeJson(const FString& EngineVersion);

	/** Writes the probe file, creating its folder. Returns false with OutError set on failure. */
	SKIDPATROL_API bool WriteProbe(const FString& Path, FString& OutError);
}
