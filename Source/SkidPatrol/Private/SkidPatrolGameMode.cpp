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
#include "SkidStoryRows.h"
#include "SkidStoryStore.h"
#include "SkidPlaytestRecorder.h"
#include "SkidCourseLanes.h"
#include "Engine/DataTable.h"
#include "Engine/PlayerStartPIE.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerStart.h"
#include "Engine/World.h"
#include "Misc/DateTime.h"
#include "Misc/Paths.h"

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
		else if (!StartMissionScenes())
		{
			// The run still plays without its briefing; the error says why no scene began.
			UE_LOG(LogSkidGameMode, Error, TEXT("Mission scenes did not start for %s. The run plays without its briefing."), *MissionRow.ToString());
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
	// An attempt still open on the run this one replaces is abandoned, then the new attempt starts.
	AbandonOpenAttempt(ESkidPlaytestCause::None);
	if (InterceptRun)
	{
		InterceptRun->UnbindFromSkid();
		InterceptRun->DestroyFalseSign();
	}
	InterceptRun = NewRun;
	bRunEndHandled = false;
	if (USkidPlaytestRecorder* Recorder = EnsurePlaytestRecorder())
	{
		Recorder->BeginAttempt(PlaytestSchemeSwitches());
	}
	// A scene still on screen keeps holding the new run: its end releases whatever run is current.
	if (IsSceneActive())
	{
		NewRun->SetHeld(true);
	}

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

USkidSceneFlow* ASkidPatrolGameMode::EnsureSceneFlow()
{
	if (!SceneFlow)
	{
		SceneFlow = NewObject<USkidSceneFlow>(this);
		SceneFlow->OnSceneEnded.AddUObject(this, &ASkidPatrolGameMode::HandleSceneEnded);
	}
	return SceneFlow;
}

bool ASkidPatrolGameMode::StartMissionScenes()
{
	if (!InterceptRun)
	{
		return false;
	}
	if (!StoryStore)
	{
		StoryStore = NewObject<USkidStoryStore>(this);
	}
	if (!StoryStore->IsAvailable())
	{
		StoryStore->LoadDefault();
	}
	if (!StoryStore->IsAvailable() || !StoryStore->GetMissions())
	{
		UE_LOG(LogSkidGameMode, Error, TEXT("Story data is unavailable: %s"), *StoryStore->GetLastError());
		return false;
	}

	const FSkidMissionRow* Row = StoryStore->GetMissions()->FindRow<FSkidMissionRow>(MissionRow, TEXT("StartMissionScenes"));
	if (!Row)
	{
		UE_LOG(LogSkidGameMode, Error, TEXT("No mission row named %s in the story missions table."), *MissionRow.ToString());
		return false;
	}

	USkidSceneFlow* Flow = EnsureSceneFlow();
	Flow->SetScenes(Row->PreScene, Row->PostScene);
	return BeginSceneFor(ESkidScenePhase::Pre);
}

bool ASkidPatrolGameMode::BeginSceneFor(ESkidScenePhase Phase)
{
	USkidSceneFlow* Flow = SceneFlow.Get();
	if (!Flow || !InterceptRun || !StoryStore || !StoryStore->IsAvailable())
	{
		return false;
	}
	if (Phase == ESkidScenePhase::Pre && Flow->HasSeenPre())
	{
		return false;
	}

	// Copy the lines first: the store's rows are only valid until the next load.
	SceneLines.Reset();
	const bool bMature = USkidPatrolSettings::Get().bMatureContent;
	for (const FSkidDialogueRow* Row : StoryStore->LinesForScene(Flow->GetSceneName(Phase), bMature))
	{
		SceneLines.Add({Row->Speaker, Row->Line, Row->Mood});
	}

	UE_LOG(LogSkidGameMode, Log, TEXT("Scene %s: %d lines (mature %s)"), *Flow->GetSceneName(Phase).ToString(), SceneLines.Num(), bMature ? TEXT("on") : TEXT("off"));

	// The hold goes on before the scene begins: an empty scene ends inside BeginScene, and its end releases the hold.
	InterceptRun->SetHeld(true);
	if (!Flow->BeginScene(Phase, SceneLines.Num()))
	{
		InterceptRun->SetHeld(false);
		SceneLines.Reset();
		return false;
	}
	return true;
}

void ASkidPatrolGameMode::HandleSceneEnded(ESkidScenePhase Phase)
{
	if (InterceptRun)
	{
		InterceptRun->SetHeld(false);
	}
	SceneLines.Reset();
	if (PlaytestRecorder)
	{
		PlaytestRecorder->NoteSceneEnded(Phase);
	}
}

USkidPlaytestRecorder* ASkidPatrolGameMode::EnsurePlaytestRecorder()
{
	if (!PlaytestRecorder)
	{
		PlaytestRecorder = NewObject<USkidPlaytestRecorder>(this);
		PlaytestRecorder->OutputFolder = PlaytestOutputFolder.IsEmpty() ? FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("Playtest")) : PlaytestOutputFolder;
	}
	if (!bPlaytestSessionBegun)
	{
		bPlaytestSessionBegun = true;
		PlaytestRecorder->BeginSession(FDateTime::Now().ToString(TEXT("%Y%m%d-%H%M%S")), MissionRow);
	}
	return PlaytestRecorder;
}

void ASkidPatrolGameMode::RecordRunEndIfEnded()
{
	if (!InterceptRun || !PlaytestRecorder || !PlaytestRecorder->IsAttemptOpen())
	{
		return;
	}
	ESkidPlaytestOutcome Outcome = ESkidPlaytestOutcome::Abandoned;
	ESkidPlaytestCause Cause = ESkidPlaytestCause::None;
	if (!USkidPlaytestRecorder::OutcomeForRunState(InterceptRun->GetState(), Outcome, Cause))
	{
		return;
	}
	PlaytestRecorder->FinishAttempt(Outcome, Cause, InterceptRun->GetSimSeconds(), PlaytestScheme(), PlaytestSchemeSwitches());
}

void ASkidPatrolGameMode::AbandonOpenAttempt(ESkidPlaytestCause Cause)
{
	if (!PlaytestRecorder || !PlaytestRecorder->IsAttemptOpen())
	{
		return;
	}
	const double Seconds = InterceptRun ? InterceptRun->GetSimSeconds() : 0.0;
	PlaytestRecorder->FinishAttempt(ESkidPlaytestOutcome::Abandoned, Cause, Seconds, PlaytestScheme(), PlaytestSchemeSwitches());
}

ESkidPlaytestScheme ASkidPatrolGameMode::PlaytestScheme() const
{
	return GetEffectiveControlScheme() == ESkidControlScheme::Modern ? ESkidPlaytestScheme::Modern : ESkidPlaytestScheme::Classic;
}

int32 ASkidPatrolGameMode::PlaytestSchemeSwitches() const
{
	const UWorld* World = GetWorld();
	const ASkidPatrolPlayerController* Controller = World ? Cast<ASkidPatrolPlayerController>(World->GetFirstPlayerController()) : nullptr;
	return Controller ? Controller->GetSchemeSwitchCount() : 0;
}

void ASkidPatrolGameMode::NotifyPlaytestLane(FVector2D SkidCm)
{
	if (!InterceptRun || !PlaytestRecorder || !PlaytestRecorder->IsAttemptOpen() || InterceptRun->GetState() != ESkidInterceptState::Running)
	{
		return;
	}
	const USkidCourierRoute* Route = InterceptRun->GetRoute();
	// The lanes coincide before the fork, so only a skid past it has a lane to commit to.
	if (!Route || Route->GetFalseSignProgress(SkidCm) < 1.f)
	{
		return;
	}
	PlaytestRecorder->NoteLane(FSkidCourseLanes::CommittedBranch(SkidCm, *Route));
}

void ASkidPatrolGameMode::NotifyQuit()
{
	RecordRunEndIfEnded();
	AbandonOpenAttempt(ESkidPlaytestCause::Quit);
}

void ASkidPatrolGameMode::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	NotifyQuit();
	Super::EndPlay(EndPlayReason);
}

void ASkidPatrolGameMode::NotifyRunEnded()
{
	RecordRunEndIfEnded();
	if (!InterceptRun || bRunEndHandled || InterceptRun->GetState() == ESkidInterceptState::Running)
	{
		return;
	}
	bRunEndHandled = true;
	// A loss starts no post-scene: the results show clean, with the cause and the retry key.
	if (InterceptRun->GetState() == ESkidInterceptState::Won)
	{
		BeginSceneFor(ESkidScenePhase::Post);
	}
}

bool ASkidPatrolGameMode::NotifyRetry()
{
	if (!InterceptRun || !InterceptRun->CanRetryNow())
	{
		return false;
	}
	// A finished attempt is already written. A live one is abandoned by the retry, and its time is taken before the restart resets the clock.
	RecordRunEndIfEnded();
	AbandonOpenAttempt(ESkidPlaytestCause::None);
	// The scene in progress ends through the flow's one end path, which releases the hold, before the run restarts.
	if (SceneFlow)
	{
		SceneFlow->Cancel();
	}
	bRunEndHandled = false;
	InterceptRun->RequestRestart(true);
	if (PlaytestRecorder)
	{
		PlaytestRecorder->BeginAttempt(PlaytestSchemeSwitches());
	}
	return true;
}

bool ASkidPatrolGameMode::AdvanceScene()
{
	return SceneFlow && SceneFlow->Advance();
}

bool ASkidPatrolGameMode::SkipScene()
{
	if (!IsSceneActive())
	{
		return false;
	}
	// Noted before the skip ends the scene, so the end path can read it.
	if (PlaytestRecorder)
	{
		PlaytestRecorder->NoteSceneSkipped(SceneFlow->GetPhase());
	}
	return SceneFlow->Skip();
}

bool ASkidPatrolGameMode::IsSceneActive() const
{
	return SceneFlow && SceneFlow->IsActive();
}

bool ASkidPatrolGameMode::GetSceneLine(FName& OutSpeaker, FText& OutLine, int32& OutIndex, int32& OutCount) const
{
	if (!IsSceneActive())
	{
		return false;
	}
	const int32 Index = SceneFlow->GetLineIndex();
	if (!SceneLines.IsValidIndex(Index))
	{
		return false;
	}
	OutSpeaker = SceneLines[Index].Speaker;
	OutLine = SceneLines[Index].Line;
	OutIndex = Index;
	OutCount = SceneLines.Num();
	return true;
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
