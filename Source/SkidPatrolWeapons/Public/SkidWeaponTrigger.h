// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"
#include "SkidWeaponTrigger.generated.h"

/**
 * The fire button as the fixed step sees it. The button is sampled once per frame (SetHeld) and held for every
 * step of that frame. A tap (LatchTap) is remembered until the first step that runs after it, so a press shorter
 * than one frame still fires once if the weapon is ready.
 */
USTRUCT()
struct SKIDPATROLWEAPONS_API FSkidWeaponTrigger
{
	GENERATED_BODY()

	/** Called once per frame with the sampled button state. */
	void SetHeld(bool bHeldThisFrame) { bHeld = bHeldThisFrame; }

	/** Called on the press event. Fires once on the next step, even if the button is already up. */
	void LatchTap() { bTapLatched = true; }

	/**
	 * Fire intent for one step. On the first step of a frame the tap latch counts and is then cleared.
	 * Later steps in the same frame see only the held state.
	 */
	bool ConsumeForStep(bool bFirstStepOfFrame)
	{
		const bool bTap = bFirstStepOfFrame && bTapLatched;
		if (bFirstStepOfFrame)
		{
			bTapLatched = false;
		}
		return bHeld || bTap;
	}

	void Reset()
	{
		bHeld = false;
		bTapLatched = false;
	}

	bool IsHeld() const { return bHeld; }

private:
	bool bHeld = false;
	bool bTapLatched = false;
};
