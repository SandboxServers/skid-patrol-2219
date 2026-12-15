// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Engine/EngineBaseTypes.h"
#include "Components/BoxComponent.h"
#include "GameFramework/Actor.h"
#include "SkidPawn.h"
#include "SkidHoverMovementComponent.h"

#if WITH_DEV_AUTOMATION_TESTS

/**
 * A transient game world for skid tests: no map, no assets, no GPU. Movement is driven by calling
 * StepSkid with a fixed delta, so the world never ticks. Floor top is at Z = 0.
 */
struct FSkidTestWorld
{
	FSkidTestWorld()
	{
		World = UWorld::CreateWorld(EWorldType::Game, false);
		FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
		Context.SetCurrentWorld(World);
		World->InitializeActorsForPlay(FURL());
		World->BeginPlay();
		SpawnBox(FVector(0.f, 0.f, -50.f), FVector(200000.f, 200000.f, 50.f), 0.f);
	}

	~FSkidTestWorld()
	{
		if (World)
		{
			GEngine->DestroyWorldContext(World);
			World->DestroyWorld(false);
		}
	}

	ASkidPawn* SpawnSkid(FVector Location, float YawDeg)
	{
		return World->SpawnActor<ASkidPawn>(ASkidPawn::StaticClass(), Location, FRotator(0.f, YawDeg, 0.f));
	}

	/**
	 * Blocking box. Half extents are in cm; yaw turns it about Z. Tall enough to span the hover plane.
	 * The location is set after the root is assigned: SetRootComponent takes the root's (zero) transform.
	 */
	AActor* SpawnBox(FVector Center, FVector HalfExtent, float YawDeg)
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

	/** Sets held input and runs one step with the given delta. */
	static void Step(ASkidPawn* Pawn, float Throttle, float Steer, bool bBoost, float Dt)
	{
		Pawn->SetSkidInput(Throttle, Steer, bBoost);
		Pawn->GetSkidMovement()->StepSkid(Dt);
	}

	/** Runs the given held input for Seconds at a fixed step. */
	static void Drive(ASkidPawn* Pawn, float Throttle, float Steer, bool bBoost, float Seconds, float Dt)
	{
		const int32 Steps = FMath::RoundToInt(Seconds / Dt);
		for (int32 I = 0; I < Steps; ++I)
		{
			Step(Pawn, Throttle, Steer, bBoost, Dt);
		}
	}

	UWorld* World = nullptr;
};

#endif
