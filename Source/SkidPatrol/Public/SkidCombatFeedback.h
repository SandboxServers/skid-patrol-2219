// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"
#include "SkidCombatFeedback.generated.h"

/** Every feedback event the practice combat raises. Each occurrence raises exactly one. */
UENUM(BlueprintType)
enum class ESkidCombatFeedback : uint8
{
	ShotFired,
	ShieldHit,
	ArmourHit,
	Overheat,
	WeaponReady,
	/** The completion event: the target's armour reached zero on this hit. Raised once per life. */
	Destroyed,
	/** A shot hit a lane-gated target from outside its lane, before the straight. Rate-limited; appended last. */
	ShotBlocked
};

DECLARE_MULTICAST_DELEGATE_OneParam(FSkidCombatFeedbackNative, ESkidCombatFeedback);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FSkidCombatFeedbackDynamic, ESkidCombatFeedback, Feedback);

/** Completion event for a destroyed practice drone. Issue 5's mission runtime consumes this. */
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnDroneDestroyed);
