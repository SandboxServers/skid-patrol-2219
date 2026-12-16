// Skid Patrol 2219

#include "Misc/AutomationTest.h"
#include "Dom/JsonObject.h"
#include "InputAction.h"
#include "InputCoreTypes.h"
#include "InputMappingContext.h"
#include "InputModifiers.h"
#include "InputTriggers.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "SkidGameTestWorld.h"
#include "SkidPatrolPlayerController.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace SkidControlsDocTest
{
	/** Doc names in controller order: the nine GetSkidActions() entries, then the two GetSceneActions() entries. */
	const TCHAR* const ActionNames[] = {
		TEXT("throttle"),
		TEXT("steer"),
		TEXT("move"),
		TEXT("aim_stick"),
		TEXT("boost"),
		TEXT("reset"),
		TEXT("quit"),
		TEXT("toggle_scheme"),
		TEXT("fire"),
		TEXT("advance"),
		TEXT("skip"),
	};
	constexpr int32 SkidActionCount = 9;
	constexpr int32 SceneActionCount = 2;

	bool StartDocWorld(FSkidGameWorld& W)
	{
		W.SpawnFloor();
		W.SpawnPlayerStart(FVector(0.f, 0.f, 200.f));
		return W.Start();
	}

	/** The object under Name in Parent, or null. */
	TSharedPtr<FJsonObject> FindObject(const TSharedPtr<FJsonObject>& Parent, const TCHAR* Name)
	{
		const TSharedPtr<FJsonObject>* Found = nullptr;
		if (Parent.IsValid() && Parent->TryGetObjectField(Name, Found) && Found && Found->IsValid())
		{
			return *Found;
		}
		return nullptr;
	}

	FString JoinSorted(TArray<FString> Items)
	{
		Items.Sort();
		FString Out;
		for (int32 i = 0; i < Items.Num(); ++i)
		{
			Out += (i > 0 ? TEXT(",") : TEXT("")) + Items[i];
		}
		return Out;
	}

	/** One binding as "action|key|modifiers|triggers", each list sorted, so the order in either file does not matter. */
	FString Canonical(const FString& Action, const FString& Key, const TArray<FString>& Modifiers, const TArray<FString>& Triggers)
	{
		return FString::Printf(TEXT("%s|%s|%s|%s"), *Action, *Key, *JoinSorted(Modifiers), *JoinSorted(Triggers));
	}

	/** The doc name of an action pointer, or empty when the controller does not own it. */
	FString ActionName(const ASkidPatrolPlayerController& PC, const UInputAction* Action)
	{
		const TArray<UInputAction*> Skid = PC.GetSkidActions();
		for (int32 i = 0; i < Skid.Num() && i < SkidActionCount; ++i)
		{
			if (Skid[i] == Action)
			{
				return ActionNames[i];
			}
		}
		const TArray<UInputAction*> Scene = PC.GetSceneActions();
		for (int32 j = 0; j < Scene.Num() && j < SceneActionCount; ++j)
		{
			if (Scene[j] == Action)
			{
				return ActionNames[SkidActionCount + j];
			}
		}
		return FString();
	}

	/** Every binding the live mapping context holds, in canonical form. Unknown actions read as "?". */
	TArray<FString> LiveBindings(const ASkidPatrolPlayerController& PC, const UInputMappingContext* Context)
	{
		TArray<FString> Out;
		if (!Context)
		{
			return Out;
		}
		for (const FEnhancedActionKeyMapping& Mapping : Context->GetMappings())
		{
			FString Name = ActionName(PC, Mapping.Action.Get());
			if (Name.IsEmpty())
			{
				Name = TEXT("?");
			}
			TArray<FString> Modifiers;
			for (const auto& Modifier : Mapping.Modifiers)
			{
				if (Modifier)
				{
					Modifiers.Add(Modifier->GetClass()->GetName());
				}
			}
			TArray<FString> Triggers;
			for (const auto& Trigger : Mapping.Triggers)
			{
				if (Trigger)
				{
					Triggers.Add(Trigger->GetClass()->GetName());
				}
			}
			Out.Add(Canonical(Name, Mapping.Key.ToString(), Modifiers, Triggers));
		}
		Out.Sort();
		return Out;
	}

	/** Every binding the doc lists for one scheme, in canonical form. Returns false, with a reason, on a malformed entry. */
	bool DocBindings(const TSharedPtr<FJsonObject>& Scheme, TArray<FString>& OutBindings, FString& OutError)
	{
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Entry : Scheme->Values)
		{
			const TSharedPtr<FJsonObject> Action = Entry.Value.IsValid() ? Entry.Value->AsObject() : nullptr;
			if (!Action.IsValid())
			{
				OutError = FString::Printf(TEXT("action %s is not an object"), *Entry.Key);
				return false;
			}
			FString Label;
			if (!Action->TryGetStringField(TEXT("label"), Label) || Label.IsEmpty())
			{
				OutError = FString::Printf(TEXT("action %s needs a label"), *Entry.Key);
				return false;
			}
			const TArray<TSharedPtr<FJsonValue>>* Bindings = nullptr;
			if (!Action->TryGetArrayField(TEXT("bindings"), Bindings) || !Bindings)
			{
				OutError = FString::Printf(TEXT("action %s needs a bindings array"), *Entry.Key);
				return false;
			}
			for (const TSharedPtr<FJsonValue>& Value : *Bindings)
			{
				const TSharedPtr<FJsonObject> Binding = Value.IsValid() ? Value->AsObject() : nullptr;
				FString Key;
				if (!Binding.IsValid() || !Binding->TryGetStringField(TEXT("key"), Key) || Key.IsEmpty())
				{
					OutError = FString::Printf(TEXT("a binding of %s needs a key"), *Entry.Key);
					return false;
				}
				TArray<FString> Modifiers;
				TArray<FString> Triggers;
				const TArray<TSharedPtr<FJsonValue>>* ModifierValues = nullptr;
				if (Binding->TryGetArrayField(TEXT("modifiers"), ModifierValues) && ModifierValues)
				{
					for (const TSharedPtr<FJsonValue>& M : *ModifierValues)
					{
						Modifiers.Add(M.IsValid() ? M->AsString() : FString());
					}
				}
				const TArray<TSharedPtr<FJsonValue>>* TriggerValues = nullptr;
				if (Binding->TryGetArrayField(TEXT("triggers"), TriggerValues) && TriggerValues)
				{
					for (const TSharedPtr<FJsonValue>& T : *TriggerValues)
					{
						Triggers.Add(T.IsValid() ? T->AsString() : FString());
					}
				}
				OutBindings.Add(Canonical(Entry.Key, Key, Modifiers, Triggers));
			}
		}
		OutBindings.Sort();
		return true;
	}

	/** Compares one scheme's doc with its live context, binding by binding. */
	bool SchemeMatches(FAutomationTestBase& Test, const ASkidPatrolPlayerController& PC, const TSharedPtr<FJsonObject>& Schemes, const TCHAR* SchemeName, const UInputMappingContext* Context)
	{
		const TSharedPtr<FJsonObject> Scheme = FindObject(Schemes, SchemeName);
		if (!Test.TestTrue(FString::Printf(TEXT("%s: the doc has the scheme"), SchemeName), Scheme.IsValid()))
		{
			return false;
		}
		TArray<FString> Doc;
		FString Error;
		const bool bWellFormed = DocBindings(Scheme, Doc, Error);
		if (!Test.TestTrue(FString::Printf(TEXT("%s: the doc is well formed: %s"), SchemeName, *Error), bWellFormed))
		{
			return false;
		}
		const TArray<FString> Live = LiveBindings(PC, Context);

		bool bOk = Test.TestEqual(FString::Printf(TEXT("%s: binding count matches the mapping"), SchemeName), Doc.Num(), Live.Num());
		for (const FString& Line : Live)
		{
			bOk &= Test.TestTrue(FString::Printf(TEXT("%s: the mapping's binding is in the doc: %s"), SchemeName, *Line), Doc.Contains(Line));
		}
		for (const FString& Line : Doc)
		{
			bOk &= Test.TestTrue(FString::Printf(TEXT("%s: the doc's binding is in the mapping: %s"), SchemeName, *Line), Live.Contains(Line));
		}
		return bOk;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidPlaytestControlsDocMatchesMapping, "SkidPatrol.Game.Playtest.ControlsDocMatchesMapping", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidPlaytestControlsDocMatchesMapping::RunTest(const FString& Parameters)
{
	using namespace SkidControlsDocTest;

	const FString DocPath = FPaths::Combine(FPaths::ProjectDir(), TEXT("docs/controls.json"));
	FString Text;
	if (!TestTrue(TEXT("docs/controls.json can be read"), FFileHelper::LoadFileToString(Text, *DocPath)))
	{
		return false;
	}
	TSharedPtr<FJsonObject> Root;
	const TSharedRef<TJsonReader<TCHAR>> Reader = TJsonReaderFactory<TCHAR>::Create(Text);
	if (!TestTrue(TEXT("docs/controls.json parses as a JSON object"), FJsonSerializer::Deserialize(Reader, Root) && Root.IsValid()))
	{
		return false;
	}
	int32 Schema = 0;
	TestTrue(TEXT("docs/controls.json is schema 1"), Root->TryGetNumberField(TEXT("schema"), Schema) && Schema == 1);
	const TSharedPtr<FJsonObject> Schemes = FindObject(Root, TEXT("schemes"));
	if (!TestTrue(TEXT("docs/controls.json has a schemes object"), Schemes.IsValid()))
	{
		return false;
	}

	FSkidGameWorld W;
	if (!TestTrue(TEXT("game mode spawned a controller"), StartDocWorld(W)) || !TestNotNull(TEXT("controller"), W.Controller))
	{
		return false;
	}
	const ASkidPatrolPlayerController& PC = *W.Controller;
	TestEqual(TEXT("nine skid actions, in the doc's order"), PC.GetSkidActions().Num(), SkidActionCount);
	TestEqual(TEXT("two scene actions, in the doc's order"), PC.GetSceneActions().Num(), SceneActionCount);

	bool bOk = SchemeMatches(*this, PC, Schemes, TEXT("classic"), PC.GetClassicContext());
	bOk &= SchemeMatches(*this, PC, Schemes, TEXT("modern"), PC.GetModernContext());
	return bOk;
}

#endif // WITH_DEV_AUTOMATION_TESTS
