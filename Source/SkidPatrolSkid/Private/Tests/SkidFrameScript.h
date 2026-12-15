// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"
#include "SkidHoverMovementComponent.h"

#if WITH_DEV_AUTOMATION_TESTS

/** One frame of a scripted run: its time, and whether it belongs to phase two (which starts at exactly 1.000 s). */
struct FSkidScriptFrame
{
	double Seconds = 0.0;
	bool bPhaseTwo = false;
};

namespace SkidFrameScript
{
	constexpr double PhaseSeconds = 1.0;
	/** Instants closer than this are the same instant. */
	constexpr double TimeEpsilon = 1e-7;

	/**
	 * Two one-second phases at Fps frames per second. The last frame of a phase is shortened to end exactly on the
	 * boundary. A hitch of HitchSeconds at HitchAt replaces the frames it spans with one frame, so total time stays 2.000 s.
	 */
	inline TArray<FSkidScriptFrame> BuildFrameScript(double Fps, double HitchAt = -1.0, double HitchSeconds = 0.0)
	{
		TArray<FSkidScriptFrame> Frames;
		const double Nominal = 1.0 / Fps;
		bool bHitchPending = HitchAt >= 0.0 && HitchSeconds > 0.0;
		double T = 0.0;
		while (T < 2.0 * PhaseSeconds - TimeEpsilon)
		{
			const bool bTwo = T >= PhaseSeconds - TimeEpsilon;
			const double PhaseEnd = bTwo ? 2.0 * PhaseSeconds : PhaseSeconds;
			if (bHitchPending && T >= HitchAt - TimeEpsilon)
			{
				Frames.Add({HitchSeconds, bTwo});
				T += HitchSeconds;
				bHitchPending = false;
				continue;
			}
			const double Remaining = PhaseEnd - T;
			if (Remaining < 1e-6)
			{
				// Float drift left a sliver at the boundary. Snap to it instead of making a near-zero frame.
				T = PhaseEnd;
				continue;
			}
			double Dt = FMath::Min(Nominal, Remaining);
			if (bHitchPending)
			{
				Dt = FMath::Min(Dt, HitchAt - T);
			}
			Frames.Add({Dt, bTwo});
			T += Dt;
		}
		return Frames;
	}

	/** Runs the frames through AdvanceFrame. Input(bPhaseTwo) sets the held input before each frame. Returns the steps run. */
	template <typename InputFn>
	int32 RunScript(USkidHoverMovementComponent* Move, const TArray<FSkidScriptFrame>& Frames, InputFn&& Input)
	{
		int32 Steps = 0;
		for (const FSkidScriptFrame& Frame : Frames)
		{
			Input(Frame.bPhaseTwo);
			Steps += Move->AdvanceFrame(static_cast<float>(Frame.Seconds));
		}
		return Steps;
	}
}

#endif
