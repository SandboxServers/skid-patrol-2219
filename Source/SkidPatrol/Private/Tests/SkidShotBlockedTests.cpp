// Skid Patrol 2219

#include "Misc/AutomationTest.h"
#include "SkidCombatFeedback.h"
#include "SkidCombatFeedbackPresenter.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidFireShotBlockedGlyphDistinct, "SkidPatrol.Game.Fire.ShotBlockedGlyphDistinct", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidFireShotBlockedGlyphDistinct::RunTest(const FString& Parameters)
{
	// The blocked cue must read without sound or colour, so its icon and rhythm differ from every other event's.
	const FSkidCueGlyph Blocked = USkidCombatFeedbackPresenter::GlyphFor(ESkidCombatFeedback::ShotBlocked);
	TestTrue(TEXT("the blocked cue blinks more than once, a double-blink rhythm"), Blocked.Blinks >= 2);

	const ESkidCombatFeedback Others[] = {
		ESkidCombatFeedback::ShotFired,
		ESkidCombatFeedback::ShieldHit,
		ESkidCombatFeedback::ArmourHit,
		ESkidCombatFeedback::Overheat,
		ESkidCombatFeedback::WeaponReady,
		ESkidCombatFeedback::Destroyed,
	};
	for (ESkidCombatFeedback Other : Others)
	{
		const FSkidCueGlyph Glyph = USkidCombatFeedbackPresenter::GlyphFor(Other);
		TestFalse(FString::Printf(TEXT("the blocked glyph differs from event %d"), static_cast<int32>(Other)), Glyph == Blocked);
		TestNotEqual(FString::Printf(TEXT("the blocked shape differs from event %d"), static_cast<int32>(Other)), static_cast<uint8>(Glyph.Shape), static_cast<uint8>(Blocked.Shape));
	}
	return true;
}

#endif
