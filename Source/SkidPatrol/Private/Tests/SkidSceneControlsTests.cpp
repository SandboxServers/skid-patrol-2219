// Skid Patrol 2219

#include "Misc/AutomationTest.h"
#include "InputCoreTypes.h"
#include "InputMappingContext.h"
#include "SkidGameTestWorld.h"
#include "SkidPatrolPlayerController.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace SkidSceneControlsTestSupport
{
	/** True when the context maps the action to the key. */
	bool HasMapping(const UInputMappingContext* Context, const UInputAction* Action, const FKey& Key)
	{
		if (!Context || !Action)
		{
			return false;
		}
		for (const FEnhancedActionKeyMapping& Mapping : Context->GetMappings())
		{
			if (Mapping.Action == Action && Mapping.Key == Key)
			{
				return true;
			}
		}
		return false;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidControlsSceneActionsMapped, "SkidPatrol.Game.Controls.SceneActionsMapped", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidControlsSceneActionsMapped::RunTest(const FString& Parameters)
{
	using namespace SkidSceneControlsTestSupport;
	FSkidGameWorld W;
	W.SpawnFloor();
	W.SpawnPlayerStart(FVector(0.f, 0.f, 200.f));
	if (!TestTrue(TEXT("the world starts and possesses a skid"), W.Start()))
	{
		return false;
	}
	const ASkidPatrolPlayerController& PC = *W.Controller;

	const TArray<UInputAction*> SceneActions = PC.GetSceneActions();
	if (!TestEqual(TEXT("two scene actions: advance and skip"), SceneActions.Num(), 2))
	{
		return false;
	}
	const UInputAction* Advance = SceneActions[0];
	const UInputAction* Skip = SceneActions[1];
	TestNotNull(TEXT("advance action exists"), Advance);
	TestNotNull(TEXT("skip action exists"), Skip);
	TestFalse(TEXT("scene actions are kept apart from the skid's actions"), PC.GetSkidActions().Contains(Advance));

	// One binding each after possession: the scene actions are bound once, not once per context.
	TestEqual(TEXT("advance has one binding"), PC.CountBindingsFor(Advance), 1);
	TestEqual(TEXT("skip has one binding"), PC.CountBindingsFor(Skip), 1);

	// Both schemes map advance to Enter and gamepad A, and skip to Backspace and gamepad B.
	const UInputMappingContext* Classic = PC.GetClassicContext();
	const UInputMappingContext* Modern = PC.GetModernContext();
	TestTrue(TEXT("classic context maps advance to Enter"), HasMapping(Classic, Advance, EKeys::Enter));
	TestTrue(TEXT("classic context maps advance to gamepad A"), HasMapping(Classic, Advance, EKeys::Gamepad_FaceButton_Bottom));
	TestTrue(TEXT("classic context maps skip to Backspace"), HasMapping(Classic, Skip, EKeys::BackSpace));
	TestTrue(TEXT("classic context maps skip to gamepad B"), HasMapping(Classic, Skip, EKeys::Gamepad_FaceButton_Right));
	TestTrue(TEXT("modern context maps advance to Enter"), HasMapping(Modern, Advance, EKeys::Enter));
	TestTrue(TEXT("modern context maps advance to gamepad A"), HasMapping(Modern, Advance, EKeys::Gamepad_FaceButton_Bottom));
	TestTrue(TEXT("modern context maps skip to Backspace"), HasMapping(Modern, Skip, EKeys::BackSpace));
	TestTrue(TEXT("modern context maps skip to gamepad B"), HasMapping(Modern, Skip, EKeys::Gamepad_FaceButton_Right));
	return true;
}

#endif
