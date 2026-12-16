// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"

/** The shape a wayfinding cue is drawn with. Each cue reads apart by shape and by rhythm, not by colour alone. */
enum class ESkidWayfindingShape : uint8
{
	Ring,
	Chevron,
	Arrow
};

/** One wayfinding cue's look: its shape, whether it pulses and how fast, and how long it flashes after a flip. Pure. */
struct FSkidCueStyle
{
	ESkidWayfindingShape Shape = ESkidWayfindingShape::Ring;
	bool bPulses = false;
	/** Seconds per pulse. Zero when the cue does not pulse. */
	float PulsePeriodSeconds = 0.f;
	/** Seconds the cue flashes after it changes. Zero when it does not flash. */
	float FlashSeconds = 0.f;
};

/**
 * The three cue styles the fork uses. The gate marker pulses; the false sign holds still until it flips, then swaps
 * shape and flashes once. Tuning placeholders until playtest; the numbers live here, not in the actors.
 */
namespace SkidWayfindingCues
{
	/** The gate marker's cue: a ring that pulses. */
	inline FSkidCueStyle PulseCue()
	{
		FSkidCueStyle Style;
		Style.Shape = ESkidWayfindingShape::Ring;
		Style.bPulses = true;
		Style.PulsePeriodSeconds = 0.8f;
		return Style;
	}

	/** The false sign before its flip: a steady chevron that does not pulse. */
	inline FSkidCueStyle SignCue()
	{
		FSkidCueStyle Style;
		Style.Shape = ESkidWayfindingShape::Chevron;
		return Style;
	}

	/** The false sign's flip: the shape swaps to an arrow and flashes for 0.3 s. */
	inline FSkidCueStyle SignFlipCue()
	{
		FSkidCueStyle Style;
		Style.Shape = ESkidWayfindingShape::Arrow;
		Style.FlashSeconds = 0.3f;
		return Style;
	}
}
