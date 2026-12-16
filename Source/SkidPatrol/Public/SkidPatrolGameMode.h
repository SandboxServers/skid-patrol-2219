// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "SkidPatrolSettings.h"
#include "SkidCombatCueSet.h"
#include "SkidSceneFlow.h"
#include "Playtest/SkidPlaytestRecord.h"
#include "SkidPatrolGameMode.generated.h"

class ASkidPracticeDrone;
class USkidPlaytestRecorder;
class ASkidCourier;
class ASkidGateMarker;
class USkidCourierRoute;
class USkidInterceptRun;
class USkidStoryStore;

UCLASS()
class SKIDPATROL_API ASkidPatrolGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	ASkidPatrolGameMode();

	virtual void InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage) override;
	virtual void StartPlay() override;

	/**
	 * Starts the intercept run for Route: spawns the courier and markers, takes the practice drone out of the level and
	 * attaches the run to every possessed skid. Returns false, and starts nothing, when the route is missing or invalid.
	 */
	UFUNCTION(BlueprintCallable, Category = "Intercept")
	bool StartIntercept(USkidCourierRoute* Route);

	/** The intercept run for this course, or null on a practice course. */
	UFUNCTION(BlueprintPure, Category = "Intercept")
	USkidInterceptRun* GetInterceptRun() const;

	/**
	 * Loads the story (once), takes the scene names from the mission row and begins the pre-scene, which holds the run.
	 * Returns false, and starts no scene, when there is no run, no story or no row. Called by StartPlay on a route course.
	 */
	UFUNCTION(BlueprintCallable, Category = "Story")
	bool StartMissionScenes();

	/**
	 * Called every controller tick. Once the run reaches a terminal state, a win starts the post-scene and a loss starts
	 * nothing. Handled once per run.
	 */
	UFUNCTION(BlueprintCallable, Category = "Story")
	void NotifyRunEnded();

	/**
	 * A retry request. Refused (false) while the run's retry is not yet allowed. Otherwise any scene in progress ends
	 * through the flow's single end path, and the run restarts with no pre-scene.
	 */
	UFUNCTION(BlueprintCallable, Category = "Story")
	bool NotifyRetry();

	/** Advances the active scene's line. False when no scene is active. Routed from the controller's Advance action. */
	UFUNCTION(BlueprintCallable, Category = "Story")
	bool AdvanceScene();

	/** Ends the active scene. False when no scene is active. Routed from the controller's Skip action. */
	UFUNCTION(BlueprintCallable, Category = "Story")
	bool SkipScene();

	UFUNCTION(BlueprintPure, Category = "Story")
	bool IsSceneActive() const;

	/** The scene flow, or null before StartMissionScenes. */
	USkidSceneFlow* GetSceneFlow() const { return SceneFlow.Get(); }

	/** The story store, or null before StartMissionScenes. */
	USkidStoryStore* GetStoryStore() const { return StoryStore.Get(); }

	/** The line the active scene is on. False, and the outputs are left alone, when no scene is active. */
	bool GetSceneLine(FName& OutSpeaker, FText& OutLine, int32& OutIndex, int32& OutCount) const;

	/** The mission row the course plays (a row name in Content/Data/Story/Missions.csv). */
	UPROPERTY(EditAnywhere, Category = "Story")
	FName MissionRow = FName(TEXT("E1M01"));

	/** The course's intercept route. Unset keeps the course on the practice drone. */
	UPROPERTY(EditAnywhere, Category = "Intercept")
	TSoftObjectPtr<USkidCourierRoute> CourierRoute;

	UPROPERTY(EditAnywhere, Category = "Intercept")
	TSubclassOf<ASkidCourier> CourierClass;

	UPROPERTY(EditAnywhere, Category = "Intercept")
	TSubclassOf<ASkidGateMarker> GateMarkerClass;

	/**
	 * Makes this course's control scheme the given one, overriding the project setting and this asset's default. Used by
	 * the capture hook, so a scripted run plays the scheme its request names. Settings are never written.
	 */
	UFUNCTION(BlueprintCallable, Category = "Controls")
	void ForceControlScheme(ESkidControlScheme Scheme);

	/** Forwards a mission event to the capture hook, so a shot waiting on it can fire. A no-op outside a capture. */
	UFUNCTION(BlueprintCallable, Category = "Capture")
	void NotifyMissionEvent(FName EventName);

	/** The playtest recorder, or null before the first intercept run. */
	USkidPlaytestRecorder* GetPlaytestRecorder() const { return PlaytestRecorder.Get(); }

	/** Feeds the playtest recorder the skid's position each tick. Samples the lane once the skid is past the fork. */
	void NotifyPlaytestLane(FVector2D SkidCm);

	/** The player quit. An attempt still running is written as abandoned on quit. */
	void NotifyQuit();

	/** Folder the run summaries go to. Empty uses Saved/Playtest. Read when the recorder is first made. */
	UPROPERTY(EditAnywhere, Category = "Playtest")
	FString PlaytestOutputFolder;

	/** The practice drone for this course. Spawned once in StartPlay and never respawned on reset. Null before play, and null while an intercept run exists. */
	UFUNCTION(BlueprintPure, Category = "Practice")
	ASkidPracticeDrone* GetPracticeDrone() const;

	/** The combat cue set, loaded on demand. Null while unassigned, which keeps the feedback silent. */
	USkidCombatCueSet* LoadCombatCues() const;

	UPROPERTY(EditAnywhere, Category = "Practice")
	TSubclassOf<ASkidPracticeDrone> PracticeDroneClass;

	/** Offset from the first PlayerStart to the practice drone, in cm. */
	UPROPERTY(EditAnywhere, Category = "Practice")
	FVector PracticeDroneOffset = FVector(2000.f, 0.f, 0.f);

	/** Assigned in the editor once DA_PracticeCombatCues exists in Lore. Unset is silent, not an error. */
	UPROPERTY(EditAnywhere, Category = "Feedback")
	TSoftObjectPtr<USkidCombatCueSet> CombatCues;

private:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	void SpawnPracticeDroneIfMissing();
	USkidSceneFlow* EnsureSceneFlow();
	/** Fills the scene's lines from the store, holds the run and begins the scene. */
	bool BeginSceneFor(ESkidScenePhase Phase);
	void HandleSceneEnded(ESkidScenePhase Phase);

	/** Makes the recorder and starts its session on first use. */
	USkidPlaytestRecorder* EnsurePlaytestRecorder();
	/** Writes the attempt when the current run has reached a terminal state. Safe to call often. */
	void RecordRunEndIfEnded();
	/** Writes the open attempt, if any, as abandoned with the given cause. */
	void AbandonOpenAttempt(ESkidPlaytestCause Cause);
	ESkidPlaytestScheme PlaytestScheme() const;
	int32 PlaytestSchemeSwitches() const;

	mutable TWeakObjectPtr<ASkidPracticeDrone> PracticeDrone;

	/** Owned here, one per game. Null until the first intercept run. */
	UPROPERTY(Transient)
	TObjectPtr<USkidPlaytestRecorder> PlaytestRecorder;

	bool bPlaytestSessionBegun = false;

	/** Owned here, so the run lives as long as the course. Null on a practice course. */
	UPROPERTY(Transient)
	TObjectPtr<USkidInterceptRun> InterceptRun;

	/** Created on the first StartMissionScenes. Loads Data/Story once, all or nothing. */
	UPROPERTY(Transient)
	TObjectPtr<USkidStoryStore> StoryStore;

	UPROPERTY(Transient)
	TObjectPtr<USkidSceneFlow> SceneFlow;

	/** The active scene's lines, copied out of the dialogue table when the scene begins. */
	TArray<FSkidSceneLine> SceneLines;

	/** Set once the current run's terminal state has been handled. Cleared by a retry and a new run. */
	bool bRunEndHandled = false;

public:
	/** This course runs Classic regardless of the project default. Settings are never written. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Controls")
	bool bOverrideControlScheme = true;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Controls", meta = (EditCondition = "bOverrideControlScheme"))
	ESkidControlScheme ControlSchemeOverride = ESkidControlScheme::Classic;

	/** The override when set, otherwise the project's ControlScheme. Read-only. */
	UFUNCTION(BlueprintPure, Category = "Controls")
	ESkidControlScheme GetEffectiveControlScheme() const;
};
