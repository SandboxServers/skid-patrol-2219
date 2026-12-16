// Skid Patrol 2219

#include "Misc/AutomationTest.h"
#include "Containers/Map.h"
#include "Containers/Set.h"
#include "InputAction.h"
#include "InputCoreTypes.h"
#include "InputMappingContext.h"
#include "SkidGameTestWorld.h"
#include "SkidPatrolPlayerController.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace SkidControlsResetSupport
{
	/** Position of ResetAction and ToggleSchemeAction in GetSkidActions(), which is fixed by the controller's order. */
	constexpr int32 ResetActionIndex = 5;
	constexpr int32 ToggleSchemeActionIndex = 7;

	int32 CountMappings(const UInputMappingContext& Context, const UInputAction* Action, const FKey& Key)
	{
		int32 Count = 0;
		for (const FEnhancedActionKeyMapping& Mapping : Context.GetMappings())
		{
			if (Mapping.Action.Get() == Action && Mapping.Key == Key)
			{
				++Count;
			}
		}
		return Count;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidControlsResetTwoInputs, "SkidPatrol.Game.Controls.ResetTwoInputs", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidControlsResetTwoInputs::RunTest(const FString& Parameters)
{
	using namespace SkidControlsResetSupport;

	FSkidGameWorld W;
	W.SpawnFloor();
	W.SpawnPlayerStart(FVector(0.f, 0.f, 200.f));
	if (!TestTrue(TEXT("game mode spawned a controller with a pawn"), W.Start()))
	{
		return false;
	}

	const TArray<UInputAction*> Actions = W.Controller->GetSkidActions();
	if (!TestEqual(TEXT("nine skid actions"), Actions.Num(), 9))
	{
		return false;
	}
	const UInputAction* ResetAction = Actions[ResetActionIndex];
	const UInputAction* ToggleAction = Actions[ToggleSchemeActionIndex];

	const UInputMappingContext* Contexts[2] = {W.Controller->GetClassicContext(), W.Controller->GetModernContext()};
	for (const UInputMappingContext* Context : Contexts)
	{
		if (!TestNotNull(TEXT("mapping context present"), Context))
		{
			return false;
		}

		TestEqual(TEXT("reset is on R"), CountMappings(*Context, ResetAction, EKeys::R), 1);
		TestEqual(TEXT("reset is on the gamepad's left special button"), CountMappings(*Context, ResetAction, EKeys::Gamepad_Special_Left), 1);
		TestEqual(TEXT("the scheme toggle keeps Tab"), CountMappings(*Context, ToggleAction, EKeys::Tab), 1);
		TestEqual(TEXT("the scheme toggle no longer takes the gamepad's left special button"), CountMappings(*Context, ToggleAction, EKeys::Gamepad_Special_Left), 0);

		// No button drives two actions in one context.
		TMap<FKey, TSet<const UInputAction*>> ActionsByKey;
		for (const FEnhancedActionKeyMapping& Mapping : Context->GetMappings())
		{
			ActionsByKey.FindOrAdd(Mapping.Key).Add(Mapping.Action.Get());
		}
		for (const TPair<FKey, TSet<const UInputAction*>>& Pair : ActionsByKey)
		{
			TestTrue(FString::Printf(TEXT("%s drives at most one action in a context"), *Pair.Key.ToString()), Pair.Value.Num() <= 1);
		}
	}
	return true;
}

#endif
