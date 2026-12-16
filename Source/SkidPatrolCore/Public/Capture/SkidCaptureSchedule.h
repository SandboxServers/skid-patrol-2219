// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"
#include "Capture/SkidCaptureRequest.h"

/** Everything the adapter must do on one capture frame. */
struct SKIDPATROLCORE_API FSkidCaptureFrameWork
{
	/** Inputs that start on this frame, in request order. */
	TArray<FSkidCaptureInput> Inputs;
	/** Shots due at the end of this frame (at_frame shots and event shots resolved on this frame). */
	TArray<FString> ShotsAtEnd;
	/** True when at least one clip samples this frame. */
	bool bClipSample = false;
	/** The clips that sample this frame. */
	TArray<FString> ClipNames;
};

/** Frame-indexed view of a parsed request. Frame 0 is the first gameplay frame after warm-up. */
struct SKIDPATROLCORE_API FSkidCaptureSchedule
{
	explicit FSkidCaptureSchedule(const FSkidCaptureRequest& Request);

	FSkidCaptureFrameWork ForFrame(int32 Frame) const;

	/** Highest scripted input, shot or clip frame plus 60, capped at 3600. */
	int32 GetLastFrame() const;

	/** Names of event shots waiting for this event that have not resolved yet. */
	TArray<FString> GetPendingEventShots(ESkidCaptureEvent Event) const;

	/**
	 * Resolves waiting event shots for this event on Frame. They become due at the end of Frame.
	 * Each shot fires once: a second resolve does nothing.
	 */
	void ResolveEvent(ESkidCaptureEvent Event, int32 Frame);

	/** Event shots that never resolved. The manifest reports these as missing. */
	TArray<FString> GetUnresolvedEventShots() const;

private:
	struct FShotState
	{
		FSkidCaptureShot Shot;
		bool bResolved = false;
		int32 ResolvedFrame = 0;
	};

	TArray<FSkidCaptureInput> Inputs;
	TArray<FSkidCaptureClip> Clips;
	TArray<FShotState> Shots;
};
