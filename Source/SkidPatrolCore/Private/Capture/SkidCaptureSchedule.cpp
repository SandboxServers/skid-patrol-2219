// Skid Patrol 2219

#include "Capture/SkidCaptureSchedule.h"
#include "Capture/SkidCaptureConstants.h"

FSkidCaptureSchedule::FSkidCaptureSchedule(const FSkidCaptureRequest& Request)
	: Inputs(Request.Inputs), Clips(Request.Clips)
{
	Inputs.StableSort([](const FSkidCaptureInput& A, const FSkidCaptureInput& B)
		{ return A.Frame < B.Frame; });

	Shots.Reserve(Request.Shots.Num());
	for (const FSkidCaptureShot& Shot : Request.Shots)
	{
		FShotState State;
		State.Shot = Shot;
		Shots.Add(State);
	}
}

FSkidCaptureFrameWork FSkidCaptureSchedule::ForFrame(int32 Frame) const
{
	FSkidCaptureFrameWork Work;

	for (const FSkidCaptureInput& Input : Inputs)
	{
		if (Input.Frame == Frame)
		{
			Work.Inputs.Add(Input);
		}
	}

	for (const FShotState& State : Shots)
	{
		const bool bDueByFrame = State.Shot.AtFrame.IsSet() && State.Shot.AtFrame.GetValue() == Frame;
		const bool bDueByEvent = State.bResolved && State.ResolvedFrame == Frame;
		if (bDueByFrame || bDueByEvent)
		{
			Work.ShotsAtEnd.Add(State.Shot.Name);
		}
	}

	for (const FSkidCaptureClip& Clip : Clips)
	{
		const bool bSample = Frame >= Clip.FromFrame && Frame <= Clip.ToFrame && (Frame - Clip.FromFrame) % SkidCapture::ClipStride == 0;
		if (bSample)
		{
			Work.bClipSample = true;
			Work.ClipNames.Add(Clip.Name);
		}
	}

	return Work;
}

int32 FSkidCaptureSchedule::GetLastFrame() const
{
	int32 Highest = 0;
	for (const FSkidCaptureInput& Input : Inputs)
	{
		Highest = FMath::Max(Highest, Input.Frame);
	}
	for (const FShotState& State : Shots)
	{
		if (State.Shot.AtFrame.IsSet())
		{
			Highest = FMath::Max(Highest, State.Shot.AtFrame.GetValue());
		}
	}
	for (const FSkidCaptureClip& Clip : Clips)
	{
		Highest = FMath::Max(Highest, Clip.ToFrame);
	}
	return FMath::Min(Highest + SkidCapture::FrameLimitPad, SkidCapture::HardFrameCap);
}

TArray<FString> FSkidCaptureSchedule::GetPendingEventShots(ESkidCaptureEvent Event) const
{
	TArray<FString> Pending;
	for (const FShotState& State : Shots)
	{
		if (!State.bResolved && State.Shot.AtEvent.IsSet() && State.Shot.AtEvent.GetValue() == Event)
		{
			Pending.Add(State.Shot.Name);
		}
	}
	return Pending;
}

void FSkidCaptureSchedule::ResolveEvent(ESkidCaptureEvent Event, int32 Frame)
{
	for (FShotState& State : Shots)
	{
		if (!State.bResolved && State.Shot.AtEvent.IsSet() && State.Shot.AtEvent.GetValue() == Event)
		{
			State.bResolved = true;
			State.ResolvedFrame = Frame;
		}
	}
}

TArray<FString> FSkidCaptureSchedule::GetUnresolvedEventShots() const
{
	TArray<FString> Unresolved;
	for (const FShotState& State : Shots)
	{
		if (!State.bResolved && State.Shot.AtEvent.IsSet())
		{
			Unresolved.Add(State.Shot.Name);
		}
	}
	return Unresolved;
}
