// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"

/**
 * Fixed-step accumulator for skid movement. Pure and world-free.
 * Each frame adds its time, runs whole steps of StepSeconds and carries the remainder. A single frame runs
 * at most MaxStepsPerFrame steps; any time beyond that is discarded so a hitch cannot spiral.
 */
struct SKIDPATROLSKID_API FSkidFixedStepClock
{
	static constexpr double StepSeconds = 1.0 / 120.0;
	static constexpr int32 MaxStepsPerFrame = 30;
	/** Absorbs float error so that, for example, 240 frames of 1/120 s never lose a step. */
	static constexpr double Epsilon = 1e-6;

	/** Adds a frame's time and returns the number of whole steps to run this frame (0..MaxStepsPerFrame). */
	int32 Advance(double FrameSeconds)
	{
		if (!(FrameSeconds > 0.0))
		{
			// Negative and NaN frame times count as zero.
			FrameSeconds = 0.0;
		}

		Accumulator += FrameSeconds;
		int32 Steps = static_cast<int32>(FMath::FloorToDouble((Accumulator + Epsilon) / StepSeconds));
		Steps = FMath::Max(0, Steps);
		Accumulator -= static_cast<double>(Steps) * StepSeconds;
		Accumulator = FMath::Max(0.0, Accumulator);

		DiscardedSeconds = 0.0;
		bClampedLastFrame = false;
		if (Steps > MaxStepsPerFrame)
		{
			DiscardedSeconds = Accumulator + static_cast<double>(Steps - MaxStepsPerFrame) * StepSeconds;
			Steps = MaxStepsPerFrame;
			Accumulator = 0.0;
			bClampedLastFrame = true;
		}

		TotalSteps += Steps;
		return Steps;
	}

	/** Fraction of the next step already elapsed, in [0,1). Used to interpolate the visible pose. */
	double GetAlpha() const { return Accumulator / StepSeconds; }

	double GetAccumulator() const { return Accumulator; }
	int64 GetTotalSteps() const { return TotalSteps; }
	bool WasClampedLastFrame() const { return bClampedLastFrame; }
	/** Seconds of frame time thrown away by the last clamp. Zero when the last frame was not clamped. */
	double GetLastDiscardedSeconds() const { return DiscardedSeconds; }

	void Reset()
	{
		Accumulator = 0.0;
		TotalSteps = 0;
		DiscardedSeconds = 0.0;
		bClampedLastFrame = false;
	}

private:
	double Accumulator = 0.0;
	int64 TotalSteps = 0;
	double DiscardedSeconds = 0.0;
	bool bClampedLastFrame = false;
};
