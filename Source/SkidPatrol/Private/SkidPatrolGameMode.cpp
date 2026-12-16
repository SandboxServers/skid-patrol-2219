// Skid Patrol 2219

#include "SkidPatrolGameMode.h"
#include "SkidPatrolPlayerController.h"
#include "SkidPatrolHUD.h"
#include "SkidPawn.h"
#include "SkidPracticeDrone.h"
#include "SkidCombatComponent.h"
#include "SkidHoverMovementComponent.h"
#include "SkidInterceptRun.h"
#include "SkidCourier.h"
#include "SkidCourierRoute.h"
#include "SkidGateMarker.h"
#include "Capture/SkidCaptureSubsystem.h"
#include "Engine/PlayerStartPIE.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerStart.h"
#include "Engine/World.h"

DEFINE_LOG_CATEGORY_STATIC(LogSkidGameMode, Log, All);

ASkidPatrolGameMode::ASkidPatrolGameMode()
{
	PlayerControllerClass = ASkidPatrolPlayerController::StaticClass();
	DefaultPawnClass = ASkidPawn::StaticClass();
	HUDClass = ASkidPatrolHUD::StaticClass();
	PracticeDroneClass = ASkidPracticeDrone::StaticClass();
	CourierClass = ASkidCourier::StaticClass();
	GateMarkerClass = ASkidGateMarker::StaticClass();
	bStartPlayersAsSpectators = false;
}

void ASkidPatrolGameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
	// The request's scheme is applied before any controller possesses a skid, so the first context is the right one.
	Super::InitGame(MapName, Options, ErrorMessage);
	if (USkidCaptureSubsystem* Capture = USkidCaptureSubsystem::Get(this))
	{
		ESkidCaptureScheme Scheme = ESkidCaptureScheme::Classic;
		if (Capture->GetRequestedScheme(Scheme))
		{
			ForceControlScheme(Scheme == ESkidCaptureScheme::Modern ? ESkidControlScheme::Modern : ESkidControlScheme::Classic);
		}
	}
}

void ASkidPatrolGameMode::StartPlay()
{
	Super::StartPlay();

	// A course with a route runs the intercept and has no practice drone. A route that will not load is an authoring
	// error: it is logged, and the course stays empty rather than quietly becoming practice.
	if (!CourierRoute.IsNull())
	{
		USkidCourierRoute* Route = CourierRoute.LoadSynchronous();
		if (!StartIntercept(Route))
		{
			UE_LOG(LogSkidGameMode, Error, TEXT("CourierRoute is set but the intercept did not start. Check the route asset."));
		}
	}
	else
	{
		SpawnPracticeDroneIfMissing();
	}
	// The capture hook scripts the controller on either kind of course.
	if (USkidCaptureSubsystem* Capture = USkidCaptureSubsystem::Get(this))
	{
		Capture->AttachScriptedInput(GetWorld());
	}
}

void ASkidPatrolGameMode::ForceControlScheme(ESkidControlScheme Scheme)
{
	bOverrideControlScheme = true;
	ControlSchemeOverride = Scheme;
}

void ASkidPatrolGameMode::NotifyMissionEvent(FName EventName)
{
	if (USkidCaptureSubsystem* Capture = USkidCaptureSubsystem::Get(this))
	{
		Capture->NotifyCaptureEventName(EventName);
	}
}

bool ASkidPatrolGameMode::StartIntercept(USkidCourierRoute* Route)
{
	UWorld* World = GetWorld();
	if (!World || !Route)
	{
		return false;
	}

	// The practice drone is looked up before the run exists, because GetPracticeDrone is null once a run is set.
	ASkidPracticeDrone* Practice = GetPracticeDrone();

	USkidInterceptRun* NewRun = NewObject<USkidInterceptRun>(this);
	if (!NewRun->InitRun(Route, World, CourierClass, GateMarkerClass))
	{
		return false;
	}
	if (InterceptRun)
	{
		InterceptRun->UnbindFromSkid();
		InterceptRun->DestroyFalseSign();
	}
	InterceptRun = NewRun;

	if (Practice)
	{
		for (TActorIterator<ASkidPawn> It(World); It; ++It)
		{
			if (USkidCombatComponent* Combat = It->FindComponentByClass<USkidCombatComponent>())
			{
				Combat->UnregisterTarget(Practice);
			}
		}
		Practice->Destroy();
	}
	PracticeDrone.Reset();

	for (TActorIterator<ASkidPatrolPlayerController> It(World); It; ++It)
	{
		It->AttachInterceptRun();
	}
	return true;
}

USkidInterceptRun* ASkidPatrolGameMode::GetInterceptRun() const
{
	return InterceptRun.Get();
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

	// The skid captures its hover plane in BeginPlay, which runs before this StartPlay, so a skid already in the world
	// gives the real hover height. Without one, the PlayerStart height is used, and the combat component places the
	// drone on the first fixed step after the plane is known.
	float HoverZ = 0.f;
	bool bHoverKnown = false;
	for (TActorIterator<ASkidPawn> It(World); It; ++It)
	{
		const USkidHoverMovementComponent* Movement = It->GetSkidMovement();
		if (Movement && Movement->IsHoverPlaneCaptured())
		{
			HoverZ = Movement->GetHoverZ();
			bHoverKnown = true;
		}
		break;
	}

	const FVector Offset = PracticeDroneOffset;
	const FVector SpawnAt(Anchor.X + Offset.X, Anchor.Y + Offset.Y, bHoverKnown ? HoverZ : Anchor.Z + Offset.Z);

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	PracticeDrone = World->SpawnActor<ASkidPracticeDrone>(PracticeDroneClass, SpawnAt, FRotator::ZeroRotator, Params);
	ASkidPracticeDrone* Drone = PracticeDrone.Get();
	if (!Drone)
	{
		return;
	}
	if (bHoverKnown)
	{
		Drone->PlaceAtHover(HoverZ);
	}

	// Register the drone with every skid already in the world. A skid possessed before StartPlay would otherwise
	// hold no target, so the drone would take hits but never regenerate, count down its wreck or hide.
	for (TActorIterator<ASkidPawn> It(World); It; ++It)
	{
		if (USkidCombatComponent* Combat = It->FindComponentByClass<USkidCombatComponent>())
		{
			Combat->RegisterTarget(Drone);
		}
	}
}

ASkidPracticeDrone* ASkidPatrolGameMode::GetPracticeDrone() const
{
	// The intercept course has no practice drone; the courier is its only target.
	if (InterceptRun)
	{
		return nullptr;
	}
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
