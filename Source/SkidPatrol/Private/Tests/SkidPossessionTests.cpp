// Skid Patrol 2219

#include "Misc/AutomationTest.h"
#include "Misc/ConfigCacheIni.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "EnhancedInputComponent.h"
#include "GameFramework/DefaultPawn.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/SpectatorPawn.h"
#include "InputAction.h"
#include "InputCoreTypes.h"
#include "SkidGameTestWorld.h"
#include "SkidPatrolGameMode.h"
#include "SkidPatrolHUD.h"
#include "SkidPatrolPlayerController.h"
#include "SkidPatrolSettings.h"
#include "SkidPawn.h"
#include "SkidHoverMovementComponent.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	constexpr float HoverStartZ = 200.f;

	/** A real game world: floor, PlayerStart, game mode, LocalPlayer, controller and pawn from RestartPlayer. */
	bool StartGameWorld(FSkidGameWorld& W)
	{
		W.SpawnFloor();
		W.SpawnPlayerStart(FVector(0.f, 0.f, HoverStartZ));
		return W.Start();
	}

	int32 CountActors(UWorld* World, UClass* Class)
	{
		int32 Count = 0;
		for (TActorIterator<AActor> It(World, Class); It; ++It)
		{
			++Count;
		}
		return Count;
	}

	/** Checks the skid action bindings on the controller's current input component: nine actions, one binding each, fire two (value plus Started). */
	bool CheckOneBindingEach(FAutomationTestBase& Test, const ASkidPatrolPlayerController& PC, const TCHAR* Stage)
	{
		const TArray<UInputAction*> Actions = PC.GetSkidActions();
		bool bOk = Test.TestEqual(FString::Printf(TEXT("%s: nine skid actions"), Stage), Actions.Num(), 9);
		for (const UInputAction* Action : Actions)
		{
			const int32 Expected = Action == PC.GetFireAction() ? 2 : 1;
			bOk &= Test.TestEqual(FString::Printf(TEXT("%s: expected bindings per action"), Stage), PC.CountBindingsFor(Action), Expected);
		}
		bOk &= Test.TestEqual(FString::Printf(TEXT("%s: mapping context present once"), Stage), PC.CountActiveMappingContexts(), 1);
		return bOk;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidPossessionClassicOverride, "SkidPatrol.Game.Possession.ClassicOverride", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidPossessionClassicOverride::RunTest(const FString& Parameters)
{
	const ASkidPatrolGameMode* Mode = GetDefault<ASkidPatrolGameMode>();
	TestTrue(TEXT("course overrides the scheme"), Mode->bOverrideControlScheme);
	TestTrue(TEXT("effective scheme is Classic"), Mode->GetEffectiveControlScheme() == ESkidControlScheme::Classic);
	TestTrue(TEXT("project ControlScheme still reads Modern"), USkidPatrolSettings::Get().ControlScheme == ESkidControlScheme::Modern);

	FString IniScheme;
	GConfig->GetString(TEXT("/Script/SkidPatrolCore.SkidPatrolSettings"), TEXT("ControlScheme"), IniScheme, GGameIni);
	TestEqual(TEXT("DefaultGame.ini ControlScheme is Modern"), IniScheme, FString(TEXT("Modern")));

	TestEqual(TEXT("on-screen label says Classic course override"), GetDefault<ASkidPatrolHUD>()->GetSchemeLabelText(), FString(TEXT("Controls: Classic (course override)")));
	TestEqual(TEXT("scheme label formats"), ASkidPatrolHUD::SchemeLabel(ESkidControlScheme::Classic, true), FString(TEXT("Controls: Classic (course override)")));
	TestEqual(TEXT("classic controls hint text"), ASkidPatrolHUD::ControlsHintFor(ESkidControlScheme::Classic), FString(TEXT("W/S thrust\u00B7reverse   A/D turn   Shift boost-drift   Space fire   Tab scheme   R reset   Esc quit")));
	TestEqual(TEXT("speed readout rounds to whole m/s"), ASkidPatrolHUD::FormatSpeed(2449.f), FString(TEXT("SPEED 24 m/s")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidPossessionOneSkid, "SkidPatrol.Game.Possession.OneSkid", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidPossessionOneSkid::RunTest(const FString& Parameters)
{
	TestTrue(TEXT("game mode DefaultPawnClass is ASkidPawn"), GetDefault<ASkidPatrolGameMode>()->DefaultPawnClass.Get() == ASkidPawn::StaticClass());

	FSkidGameWorld W;
	if (!TestTrue(TEXT("game mode spawned a controller with a pawn"), StartGameWorld(W)))
	{
		return false;
	}

	TestNotNull(TEXT("the world runs the skid game mode"), Cast<ASkidPatrolGameMode>(W.World->GetAuthGameMode()));
	TestNotNull(TEXT("the controller possesses an ASkidPawn"), Cast<ASkidPawn>(W.Controller->GetPawn()));
	TestTrue(TEXT("the pawn is exactly ASkidPawn"), W.Controller->GetPawn()->GetClass() == ASkidPawn::StaticClass());
	TestEqual(TEXT("exactly one skid in the world"), CountActors(W.World, ASkidPawn::StaticClass()), 1);
	TestEqual(TEXT("exactly one pawn in the world"), CountActors(W.World, APawn::StaticClass()), 1);
	TestEqual(TEXT("no default or spectator pawn"), CountActors(W.World, ADefaultPawn::StaticClass()) + CountActors(W.World, ASpectatorPawn::StaticClass()), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidPossessionBindingsOnce, "SkidPatrol.Game.Possession.BindingsOnce", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidPossessionBindingsOnce::RunTest(const FString& Parameters)
{
	FSkidGameWorld W;
	if (!TestTrue(TEXT("game mode spawned a controller with a pawn"), StartGameWorld(W)))
	{
		return false;
	}
	ASkidPatrolPlayerController* PC = W.Controller;
	APawn* Skid = PC->GetPawn();

	TestNotNull(TEXT("Classic mapping context exists"), PC->GetClassicContext());
	CheckOneBindingEach(*this, *PC, TEXT("first possession"));

	// The real OnPossess path: remove the context, add it again. Twice, to catch stacking.
	for (int32 Round = 1; Round <= 2; ++Round)
	{
		PC->UnPossess();
		PC->Possess(Skid);
		TestTrue(TEXT("re-possession keeps the same pawn"), PC->GetPawn() == Skid);
		CheckOneBindingEach(*this, *PC, *FString::Printf(TEXT("re-possession %d"), Round));
	}
	TestEqual(TEXT("still one skid"), CountActors(W.World, ASkidPawn::StaticClass()), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidPossessionResetKeepsBindings, "SkidPatrol.Game.Possession.ResetKeepsBindings", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidPossessionResetKeepsBindings::RunTest(const FString& Parameters)
{
	FSkidGameWorld W;
	if (!TestTrue(TEXT("game mode spawned a controller with a pawn"), StartGameWorld(W)))
	{
		return false;
	}
	ASkidPatrolPlayerController* PC = W.Controller;
	ASkidPawn* Skid = Cast<ASkidPawn>(PC->GetPawn());
	if (!TestNotNull(TEXT("skid pawn"), Skid))
	{
		return false;
	}
	CheckOneBindingEach(*this, *PC, TEXT("before reset"));

	// Ten separate presses of R through the key mapping: one reset each.
	for (int32 Press = 1; Press <= 10; ++Press)
	{
		Skid->GetSkidMovement()->SetSkidVelocity(FVector2D(1000.f, 0.f));
		W.SetKey(EKeys::R, true);
		W.Tick(1);
		W.SetKey(EKeys::R, false);
		W.Tick(1);
		TestEqual(*FString::Printf(TEXT("press %d fires one reset"), Press), Skid->ResetCount, Press);
	}

	// Holding R for 30 frames is one more reset, not 30.
	W.SetKey(EKeys::R, true);
	W.Tick(30);
	W.SetKey(EKeys::R, false);
	W.Tick(2);
	TestEqual(TEXT("holding R fires exactly one reset"), Skid->ResetCount, 11);

	TestTrue(TEXT("reset keeps the same pawn"), PC->GetPawn() == Skid);
	TestEqual(TEXT("one skid after resets"), CountActors(W.World, ASkidPawn::StaticClass()), 1);
	TestEqual(TEXT("one pawn after resets"), CountActors(W.World, APawn::StaticClass()), 1);
	TestTrue(TEXT("resets zero velocity"), Skid->GetSkidMovement()->GetSkidVelocity() == FVector2D::ZeroVector);
	CheckOneBindingEach(*this, *PC, TEXT("after resets"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidPossessionOpposingKeys, "SkidPatrol.Game.Possession.OpposingKeysCancel", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidPossessionOpposingKeys::RunTest(const FString& Parameters)
{
	FSkidGameWorld W;
	if (!TestTrue(TEXT("game mode spawned a controller with a pawn"), StartGameWorld(W)))
	{
		return false;
	}
	ASkidPawn* Skid = Cast<ASkidPawn>(W.Controller->GetPawn());
	if (!TestNotNull(TEXT("skid pawn"), Skid))
	{
		return false;
	}
	USkidHoverMovementComponent* Move = Skid->GetSkidMovement();

	// Control: W alone drives forward and D alone turns, so the keys reach the model at all.
	W.SetKey(EKeys::W, true);
	W.SetKey(EKeys::D, true);
	W.Tick(30);
	const float Driven = Move->GetSpeed();
	const float Turned = Move->GetHeadingDeg();
	TestTrue(FString::Printf(TEXT("W alone drives (%.1f cm/s)"), Driven), Driven > 10.f);
	TestTrue(FString::Printf(TEXT("D alone turns (%.1f deg)"), Turned), FMath::Abs(Turned) > 1.f);
	W.SetKey(EKeys::W, false);
	W.SetKey(EKeys::D, false);

	Move->ResetInPlace();
	Move->SetSkidHeadingDeg(0.f);
	const FVector Before = Skid->GetActorLocation();

	// W+S and A+D together must sum to zero, not let one key win.
	W.SetKey(EKeys::W, true);
	W.SetKey(EKeys::S, true);
	W.SetKey(EKeys::A, true);
	W.SetKey(EKeys::D, true);
	W.Tick(60);
	TestTrue(FString::Printf(TEXT("W+S gives no thrust (speed %.2f)"), Move->GetSpeed()), Move->GetSpeed() < 0.5f);
	TestTrue(FString::Printf(TEXT("A+D gives no turn (heading %.2f)"), Move->GetHeadingDeg()), FMath::Abs(Move->GetHeadingDeg()) < 0.01f);
	TestTrue(TEXT("the skid did not move"), FVector::Dist(Before, Skid->GetActorLocation()) < 1.f);
	return true;
}

#endif
