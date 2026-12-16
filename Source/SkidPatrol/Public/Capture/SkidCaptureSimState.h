// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"

class UWorld;
class ASkidPawn;

namespace SkidCapture
{
	/**
	 * Hash of the simulation at the end of a capture frame: the skid's position, velocity, heading, boost and
	 * heat, the fixed steps run since the gate opened, and every practice drone by stable name. Drones are
	 * sorted by name first, so the hash does not depend on actor spawn order.
	 */
	bool HashSimState(const UWorld* World, const ASkidPawn* Skid, int64 StepsSinceOpen, FString& OutHash, FString& OutError);
}
