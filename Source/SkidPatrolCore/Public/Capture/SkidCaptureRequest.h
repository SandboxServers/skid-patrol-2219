// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"
#include "Capture/SkidCaptureVocabulary.h"

/** One scripted input. Frame is a capture frame: frame 0 is the first gameplay frame after warm-up. */
struct SKIDPATROLCORE_API FSkidCaptureInput
{
	int32 Frame = 0;
	ESkidCaptureAction Action = ESkidCaptureAction::Reset;
	float Value = 1.f;
	/** Position in the request's inputs array, for error messages. */
	int32 Index = 0;
};

/** A still. Fires at the end of one frame (at_frame) or when a game event first occurs (at_event). */
struct SKIDPATROLCORE_API FSkidCaptureShot
{
	FString Name;
	FString Criterion;
	TOptional<int32> AtFrame;
	TOptional<ESkidCaptureEvent> AtEvent;
};

/** A GIF sampled every fifth frame from FromFrame to ToFrame inclusive. */
struct SKIDPATROLCORE_API FSkidCaptureClip
{
	FString Name;
	FString Criterion;
	int32 FromFrame = 0;
	int32 ToFrame = 0;
};

/**
 * A parsed capture request. Mirrors validateCapture in factory/lib/verify.mjs. The map path is parsed only;
 * nothing here loads a map.
 */
struct SKIDPATROLCORE_API FSkidCaptureRequest
{
	FString Map;
	int32 Seed = 0;
	ESkidCaptureScheme Scheme = ESkidCaptureScheme::Classic;
	TArray<FSkidCaptureInput> Inputs;
	TArray<FSkidCaptureShot> Shots;
	TArray<FSkidCaptureClip> Clips;

	/**
	 * Parses a request. Collects every error into OutErrors rather than stopping at the first, and returns an
	 * unset optional whenever any error was added. Unknown top-level keys are ignored.
	 */
	static TOptional<FSkidCaptureRequest> Parse(const FString& Json, TArray<FString>& OutErrors);
};
