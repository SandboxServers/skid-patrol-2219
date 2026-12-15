// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"

/**
 * Input actions a capture request may script. The names are the contract with factory/lib/verify.mjs and are
 * spelled once, in SkidCaptureVocabulary.cpp.
 */
enum class ESkidCaptureAction : uint8
{
	ThrottlePress,
	ThrottleRelease,
	ReversePress,
	ReverseRelease,
	SteerLeftPress,
	SteerLeftRelease,
	SteerRightPress,
	SteerRightRelease,
	BoostPress,
	BoostRelease,
	FirePress,
	FireRelease,
	MoveX,
	MoveY,
	AimX,
	AimY,
	Reset,
	ReleaseAll,
};

/** Game events a shot may wait for. A closed set: the mission runtime emits none of these yet (#57). */
enum class ESkidCaptureEvent : uint8
{
	MissionWon,
	MissionFailed,
	SkidDestroyed,
	CheckpointReached,
};

/** Control scheme a capture runs under. Classic is the default. */
enum class ESkidCaptureScheme : uint8
{
	Classic,
	Modern,
};

namespace SkidCaptureActions
{
	/** Maps a contract name such as "throttle.press" to its action. Unset for an unknown name. */
	SKIDPATROLCORE_API TOptional<ESkidCaptureAction> FromName(FStringView Name);
	SKIDPATROLCORE_API const TCHAR* ToName(ESkidCaptureAction Action);
	/** True for the axis actions (move.x, move.y, aim.x, aim.y), which hold their last value. */
	SKIDPATROLCORE_API bool TakesValue(ESkidCaptureAction Action);
}

namespace SkidCaptureEvents
{
	SKIDPATROLCORE_API TOptional<ESkidCaptureEvent> FromName(FStringView Name);
	SKIDPATROLCORE_API const TCHAR* ToName(ESkidCaptureEvent Event);
}

namespace SkidCaptureSchemes
{
	SKIDPATROLCORE_API TOptional<ESkidCaptureScheme> FromName(FStringView Name);
	SKIDPATROLCORE_API const TCHAR* ToName(ESkidCaptureScheme Scheme);
}
