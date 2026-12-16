// Skid Patrol 2219

#include "Capture/SkidCaptureVocabulary.h"

namespace
{
	struct FActionRow
	{
		ESkidCaptureAction Action;
		const TCHAR* Name;
		bool bTakesValue;
	};

	constexpr FActionRow ActionTable[] = {
		{ESkidCaptureAction::ThrottlePress, TEXT("throttle.press"), false},
		{ESkidCaptureAction::ThrottleRelease, TEXT("throttle.release"), false},
		{ESkidCaptureAction::ReversePress, TEXT("reverse.press"), false},
		{ESkidCaptureAction::ReverseRelease, TEXT("reverse.release"), false},
		{ESkidCaptureAction::SteerLeftPress, TEXT("steer_left.press"), false},
		{ESkidCaptureAction::SteerLeftRelease, TEXT("steer_left.release"), false},
		{ESkidCaptureAction::SteerRightPress, TEXT("steer_right.press"), false},
		{ESkidCaptureAction::SteerRightRelease, TEXT("steer_right.release"), false},
		{ESkidCaptureAction::BoostPress, TEXT("boost.press"), false},
		{ESkidCaptureAction::BoostRelease, TEXT("boost.release"), false},
		{ESkidCaptureAction::FirePress, TEXT("fire.press"), false},
		{ESkidCaptureAction::FireRelease, TEXT("fire.release"), false},
		{ESkidCaptureAction::MoveX, TEXT("move.x"), true},
		{ESkidCaptureAction::MoveY, TEXT("move.y"), true},
		{ESkidCaptureAction::AimX, TEXT("aim.x"), true},
		{ESkidCaptureAction::AimY, TEXT("aim.y"), true},
		{ESkidCaptureAction::Reset, TEXT("reset"), false},
		{ESkidCaptureAction::ReleaseAll, TEXT("release_all"), false},
	};

	struct FEventRow
	{
		ESkidCaptureEvent Event;
		const TCHAR* Name;
	};

	constexpr FEventRow EventTable[] = {
		{ESkidCaptureEvent::MissionWon, TEXT("mission.won")},
		{ESkidCaptureEvent::MissionFailed, TEXT("mission.failed")},
		{ESkidCaptureEvent::SkidDestroyed, TEXT("skid.destroyed")},
		{ESkidCaptureEvent::CheckpointReached, TEXT("checkpoint.reached")},
	};

	struct FSchemeRow
	{
		ESkidCaptureScheme Scheme;
		const TCHAR* Name;
	};

	constexpr FSchemeRow SchemeTable[] = {
		{ESkidCaptureScheme::Classic, TEXT("classic")},
		{ESkidCaptureScheme::Modern, TEXT("modern")},
	};
}

namespace SkidCaptureActions
{
	TOptional<ESkidCaptureAction> FromName(FStringView Name)
	{
		const FString Owned(Name);
		for (const FActionRow& Row : ActionTable)
		{
			if (Owned.Equals(Row.Name, ESearchCase::CaseSensitive))
			{
				return Row.Action;
			}
		}
		return {};
	}

	const TCHAR* ToName(ESkidCaptureAction Action)
	{
		for (const FActionRow& Row : ActionTable)
		{
			if (Row.Action == Action)
			{
				return Row.Name;
			}
		}
		return TEXT("");
	}

	bool TakesValue(ESkidCaptureAction Action)
	{
		for (const FActionRow& Row : ActionTable)
		{
			if (Row.Action == Action)
			{
				return Row.bTakesValue;
			}
		}
		return false;
	}
}

namespace SkidCaptureEvents
{
	TOptional<ESkidCaptureEvent> FromName(FStringView Name)
	{
		const FString Owned(Name);
		for (const FEventRow& Row : EventTable)
		{
			if (Owned.Equals(Row.Name, ESearchCase::CaseSensitive))
			{
				return Row.Event;
			}
		}
		return {};
	}

	const TCHAR* ToName(ESkidCaptureEvent Event)
	{
		for (const FEventRow& Row : EventTable)
		{
			if (Row.Event == Event)
			{
				return Row.Name;
			}
		}
		return TEXT("");
	}
}

namespace SkidCaptureSchemes
{
	TOptional<ESkidCaptureScheme> FromName(FStringView Name)
	{
		const FString Owned(Name);
		for (const FSchemeRow& Row : SchemeTable)
		{
			if (Owned.Equals(Row.Name, ESearchCase::CaseSensitive))
			{
				return Row.Scheme;
			}
		}
		return {};
	}

	const TCHAR* ToName(ESkidCaptureScheme Scheme)
	{
		for (const FSchemeRow& Row : SchemeTable)
		{
			if (Row.Scheme == Scheme)
			{
				return Row.Name;
			}
		}
		return TEXT("");
	}
}
