// Skid Patrol 2219

#include "Misc/AutomationTest.h"
#include "Misc/ConfigCacheIni.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "EnhancedInputComponent.h"
#include "GameFramework/Pawn.h"
#include "InputAction.h"
#include "SkidPatrolGameMode.h"
#include "SkidPatrolHUD.h"
#include "SkidPatrolPlayerController.h"
#include "SkidPatrolSettings.h"
#include "SkidPawn.h"
#include "SkidHoverMovementComponent.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	/**
	 * Transient game world for possession tests: no map, no GPU, no LocalPlayer. Enhanced Input
	 * mapping-context counts need a LocalPlayer, so those are checked in PIE, not here.
	 */
	struct FPossessionWorld
	{
		FPossessionWorld()
		{
			World = UWorld::CreateWorld(EWorldType::Game, false);
			FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
			Context.SetCurrentWorld(World);
			World->InitializeActorsForPlay(FURL());
			World->BeginPlay();
		}

		~FPossessionWorld()
		{
			if (World)
			{
				GEngine->DestroyWorldContext(World);
				World->DestroyWorld(false);
			}
		}

		ASkidPatrolPlayerController* SpawnController()
		{
			return World->SpawnActor<ASkidPatrolPlayerController>();
		}

		ASkidPawn* SpawnSkid()
		{
			return World->SpawnActor<ASkidPawn>(ASkidPawn::StaticClass(), FVector(0.f, 0.f, 200.f), FRotator::ZeroRotator);
		}

		int32 CountPawns() const
		{
			int32 Count = 0;
			for (TActorIterator<APawn> It(World); It; ++It)
			{
				++Count;
			}
			return Count;
		}

		int32 CountSkids() const
		{
			int32 Count = 0;
			for (TActorIterator<ASkidPawn> It(World); It; ++It)
			{
				++Count;
			}
			return Count;
		}

		UWorld* World = nullptr;
	};

	/** Checks one binding per skid action on the controller's current input component. */
	bool CheckOneBindingEach(FAutomationTestBase& Test, const ASkidPatrolPlayerController& PC, const TCHAR* Stage)
	{
		const TArray<UInputAction*> Actions = PC.GetSkidActions();
		bool bOk = Test.TestEqual(FString::Printf(TEXT("%s: five skid actions"), Stage), Actions.Num(), 5);
		for (const UInputAction* Action : Actions)
		{
			bOk &= Test.TestEqual(FString::Printf(TEXT("%s: one binding per action"), Stage), PC.CountBindingsFor(Action), 1);
		}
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
	TestEqual(TEXT("controls hint text"), FString(ASkidPatrolHUD::ControlsHint), FString(TEXT("W/S thrust\u00B7reverse   A/D turn   Shift boost-drift   R reset   Esc quit")));
	TestEqual(TEXT("speed readout rounds to whole m/s"), ASkidPatrolHUD::FormatSpeed(2449.f), FString(TEXT("SPEED 24 m/s")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidPossessionOneSkid, "SkidPatrol.Game.Possession.OneSkid", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidPossessionOneSkid::RunTest(const FString& Parameters)
{
	FPossessionWorld W;
	ASkidPatrolPlayerController* PC = W.SpawnController();
	ASkidPawn* Skid = W.SpawnSkid();
	if (!TestNotNull(TEXT("controller and skid spawn"), PC) || !TestNotNull(TEXT("skid spawns"), Skid))
	{
		return false;
	}

	PC->Possess(Skid);
	TestTrue(TEXT("controller possesses the skid"), PC->GetPawn() == Skid);
	TestEqual(TEXT("exactly one skid in the world"), W.CountSkids(), 1);
	TestEqual(TEXT("no default or spectator pawn"), W.CountPawns(), 1);
	TestTrue(TEXT("game mode DefaultPawnClass is ASkidPawn"), GetDefault<ASkidPatrolGameMode>()->DefaultPawnClass.Get() == ASkidPawn::StaticClass());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidPossessionBindingsOnce, "SkidPatrol.Game.Possession.BindingsOnce", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidPossessionBindingsOnce::RunTest(const FString& Parameters)
{
	FPossessionWorld W;
	ASkidPatrolPlayerController* PC = W.SpawnController();
	ASkidPawn* Skid = W.SpawnSkid();
	if (!TestNotNull(TEXT("controller and skid spawn"), PC) || !TestNotNull(TEXT("skid spawns"), Skid))
	{
		return false;
	}

	PC->Possess(Skid);
	UEnhancedInputComponent* EnhancedInput = NewObject<UEnhancedInputComponent>(PC);
	PC->BindSkidActions(EnhancedInput);
	PC->BindSkidActions(EnhancedInput); // a second call must not bind again
	TestNotNull(TEXT("Classic mapping context exists"), PC->GetClassicContext());
	CheckOneBindingEach(*this, *PC, TEXT("first possession"));

	PC->UnPossess();
	PC->Possess(Skid);
	CheckOneBindingEach(*this, *PC, TEXT("re-possession"));
	TestTrue(TEXT("re-possession keeps the same pawn"), PC->GetPawn() == Skid);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidPossessionResetKeepsBindings, "SkidPatrol.Game.Possession.ResetKeepsBindings", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidPossessionResetKeepsBindings::RunTest(const FString& Parameters)
{
	FPossessionWorld W;
	ASkidPatrolPlayerController* PC = W.SpawnController();
	ASkidPawn* Skid = W.SpawnSkid();
	if (!TestNotNull(TEXT("controller and skid spawn"), PC) || !TestNotNull(TEXT("skid spawns"), Skid))
	{
		return false;
	}

	PC->Possess(Skid);
	UEnhancedInputComponent* EnhancedInput = NewObject<UEnhancedInputComponent>(PC);
	PC->BindSkidActions(EnhancedInput);
	CheckOneBindingEach(*this, *PC, TEXT("before reset"));

	const FVector Before = Skid->GetActorLocation();
	Skid->GetSkidMovement()->SetSkidVelocity(FVector2D(1000.f, 0.f));
	PC->OnResetPressed();

	TestEqual(TEXT("reset was requested once"), Skid->ResetCount, 1);
	TestTrue(TEXT("reset keeps the same pawn"), PC->GetPawn() == Skid);
	TestEqual(TEXT("one skid after reset"), W.CountSkids(), 1);
	TestTrue(TEXT("reset keeps location"), Skid->GetActorLocation().Equals(Before, 0.01f));
	TestTrue(TEXT("reset zeroes velocity"), Skid->GetSkidMovement()->GetSkidVelocity() == FVector2D::ZeroVector);
	CheckOneBindingEach(*this, *PC, TEXT("after reset"));
	return true;
}

#endif
