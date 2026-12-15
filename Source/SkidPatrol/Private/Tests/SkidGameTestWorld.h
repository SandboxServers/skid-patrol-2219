// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"
#include "Components/BoxComponent.h"
#include "Engine/Engine.h"
#include "Engine/EngineBaseTypes.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/PlayerStart.h"
#include "EnhancedInputSubsystems.h"
#include "Misc/AutomationTest.h"
#include "SkidPatrolPlayerController.h"

#if WITH_DEV_AUTOMATION_TESTS

/**
 * A transient game world that goes through the real game mode: a game instance, one LocalPlayer, a
 * PlayerController from SpawnPlayActor and a pawn from RestartPlayer. No map and no GPU.
 * Spawn blockers and the PlayerStart first, then call Start. Floor top is at Z = 0.
 */
struct FSkidGameWorld
{
	FSkidGameWorld()
	{
		World = UWorld::CreateWorld(EWorldType::Game, false);
		Context = &GEngine->CreateNewWorldContext(EWorldType::Game);
		Context->SetCurrentWorld(World);
		GameInstance = NewObject<UGameInstance>(GEngine);
		GameInstance->AddToRoot();
		Context->OwningGameInstance = GameInstance;
		World->SetGameInstance(GameInstance);
	}

	~FSkidGameWorld()
	{
		if (World)
		{
			// End play first so components unbind from each other (for example the combat component's step subscription).
			if (World->HasBegunPlay())
			{
				World->EndPlay(EEndPlayReason::Destroyed);
			}
			if (LocalPlayer)
			{
				GameInstance->RemoveLocalPlayer(LocalPlayer);
			}
			GEngine->DestroyWorldContext(World);
			World->DestroyWorld(false);
		}
		if (GameInstance)
		{
			GameInstance->RemoveFromRoot();
		}
	}

	AActor* SpawnBox(FVector Center, FVector HalfExtent, float YawDeg = 0.f)
	{
		AActor* Actor = World->SpawnActor<AActor>(AActor::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator);
		UBoxComponent* Box = NewObject<UBoxComponent>(Actor);
		Box->SetBoxExtent(HalfExtent);
		Box->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		Box->SetCollisionObjectType(ECC_WorldStatic);
		Box->SetCollisionResponseToAllChannels(ECR_Block);
		Actor->SetRootComponent(Box);
		Actor->SetActorLocationAndRotation(Center, FRotator(0.f, YawDeg, 0.f), false, nullptr, ETeleportType::TeleportPhysics);
		Box->RegisterComponent();
		return Actor;
	}

	AActor* SpawnFloor()
	{
		return SpawnBox(FVector(0.f, 0.f, -50.f), FVector(200000.f, 200000.f, 50.f));
	}

	APlayerStart* SpawnPlayerStart(FVector Location)
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		return World->SpawnActor<APlayerStart>(APlayerStart::StaticClass(), Location, FRotator::ZeroRotator, Params);
	}

	/**
	 * Creates the game mode named in the URL, adds a LocalPlayer, spawns its controller and pawn through
	 * the game mode, then begins play. Returns false when the controller or its pawn did not appear.
	 */
	bool Start(const TCHAR* GameModePath = TEXT("/Script/SkidPatrol.SkidPatrolGameMode"))
	{
		const FURL URL(nullptr, *FString::Printf(TEXT("/Temp/SkidTest?game=%s"), GameModePath), TRAVEL_Absolute);
		World->SetGameMode(URL);
		World->InitializeActorsForPlay(URL);

		LocalPlayer = NewObject<ULocalPlayer>(GEngine, GEngine->LocalPlayerClass);
		GameInstance->AddLocalPlayer(LocalPlayer, FPlatformUserId::CreateFromInternalId(0));

		FString Error;
		LocalPlayer->SpawnPlayActor(TEXT(""), Error, World);
		World->BeginPlay();

		// The Enhanced Input module applies pending mapping changes on the engine frame tick, which a
		// bare World->Tick does not run. Apply them once here so injected keys reach the actions.
		if (UEnhancedInputLocalPlayerSubsystem* Input = LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>())
		{
			FModifyContextOptions Options;
			Options.bForceImmediately = true;
			Input->RequestRebuildControlMappings(Options);
		}

		Controller = Cast<ASkidPatrolPlayerController>(LocalPlayer->PlayerController);
		return Controller != nullptr && Controller->GetPawn() != nullptr;
	}

	/** Advances the world by whole fixed frames so input processing and component ticks run. */
	void Tick(int32 Frames, float Dt = 1.f / 60.f)
	{
		for (int32 I = 0; I < Frames; ++I)
		{
			// Input state is stamped per engine frame; a bare World->Tick does not advance the counter.
			++GFrameCounter;
			World->Tick(LEVELTICK_All, Dt);
		}
	}

	/** Presses or releases a key through the player controller, as the OS would. */
	void SetKey(FKey Key, bool bDown)
	{
		Controller->InputKey(FInputKeyEventArgs::CreateSimulated(Key, bDown ? IE_Pressed : IE_Released, bDown ? 1.f : 0.f));
	}

	UWorld* World = nullptr;
	FWorldContext* Context = nullptr;
	UGameInstance* GameInstance = nullptr;
	ULocalPlayer* LocalPlayer = nullptr;
	ASkidPatrolPlayerController* Controller = nullptr;
};

#endif
