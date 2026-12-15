// Skid Patrol 2219

#include "SkidPatrolGameMode.h"
#include "SkidPatrolPlayerController.h"
#include "SkidPatrolHUD.h"
#include "SkidPawn.h"
#include "SkidPracticeDrone.h"
#include "Engine/PlayerStartPIE.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerStart.h"
#include "Engine/World.h"

ASkidPatrolGameMode::ASkidPatrolGameMode()
{
	PlayerControllerClass = ASkidPatrolPlayerController::StaticClass();
	DefaultPawnClass = ASkidPawn::StaticClass();
	HUDClass = ASkidPatrolHUD::StaticClass();
	PracticeDroneClass = ASkidPracticeDrone::StaticClass();
	bStartPlayersAsSpectators = false;
}

void ASkidPatrolGameMode::StartPlay()
{
	Super::StartPlay();
	SpawnPracticeDroneIfMissing();
}

void ASkidPatrolGameMode::SpawnPracticeDroneIfMissing()
{
	UWorld* World = GetWorld();
	if (!World || !PracticeDroneClass || GetPracticeDrone())
	{
		return;
	}

	// The drone sits a fixed offset from the first PlayerStart; an empty level anchors it at the origin.
	FVector Anchor = FVector::ZeroVector;
	for (TActorIterator<APlayerStart> It(World); It; ++It)
	{
		Anchor = It->GetActorLocation();
		break;
	}

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	PracticeDrone = World->SpawnActor<ASkidPracticeDrone>(PracticeDroneClass, Anchor + PracticeDroneOffset, FRotator::ZeroRotator, Params);
}

ASkidPracticeDrone* ASkidPatrolGameMode::GetPracticeDrone() const
{
	if (PracticeDrone.IsValid())
	{
		return PracticeDrone.Get();
	}
	const UWorld* World = GetWorld();
	if (!World)
	{
		return nullptr;
	}
	for (TActorIterator<ASkidPracticeDrone> It(World); It; ++It)
	{
		PracticeDrone = *It;
		return *It;
	}
	return nullptr;
}

USkidCombatCueSet* ASkidPatrolGameMode::LoadCombatCues() const
{
	return CombatCues.LoadSynchronous();
}

ESkidControlScheme ASkidPatrolGameMode::GetEffectiveControlScheme() const
{
	return bOverrideControlScheme ? ControlSchemeOverride : USkidPatrolSettings::Get().ControlScheme;
}
