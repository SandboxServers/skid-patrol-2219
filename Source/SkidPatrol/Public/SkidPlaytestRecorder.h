// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"
#include "Playtest/SkidPlaytestRecord.h"
#include "SkidInterceptObjective.h"
#include "SkidSceneFlow.h"
#include "SkidPlaytestRecorder.generated.h"

/**
 * Records one run summary per attempt for the playtest build. An attempt is one run from the start (or a retry) to its
 * end: won, lost, abandoned on retry or abandoned on quit. Each attempt writes exactly one run-<session>-<nn>.json, and
 * a won attempt is rewritten once its post-scene ends so post_skipped is final.
 *
 * Owned by the game mode. It never changes gameplay: a failed write logs a LogSkidPlaytest warning and the run goes on.
 * Route comes from NoteLane, fed by the game mode each tick after the fork; the last non-none lane wins.
 */
UCLASS()
class SKIDPATROL_API USkidPlaytestRecorder : public UObject
{
	GENERATED_BODY()

public:
	/** The folder run summaries are written to. Created on demand. */
	FString OutputFolder;

	/** Starts a session: the session id names the files, and the mission goes in every record. Resets the attempt count. */
	void BeginSession(const FString& InSessionId, FName InMission);

	/**
	 * Opens the next attempt. Its retries are the attempts before it, so the first is 0. An attempt still open is not
	 * closed here: the caller finishes it first.
	 * @param SchemeSwitchesNow  The controller's running scheme-switch count, the baseline for this attempt's switches.
	 */
	void BeginAttempt(int32 SchemeSwitchesNow);

	/** True while an attempt is open, between BeginAttempt and its one write. */
	bool IsAttemptOpen() const { return bAttemptOpen; }

	/** Attempts begun in this session. */
	int32 GetAttemptCount() const { return AttemptCount; }

	/** The path of the last record written, or empty when the last write failed or nothing was written. */
	const FString& GetLastPath() const { return LastPath; }

	/** Writes that failed in this session. Each one logged a LogSkidPlaytest warning; the run went on regardless. */
	int32 GetWriteFailures() const { return WriteFailures; }

	/** The last record finished, whether or not its write succeeded. */
	const FSkidPlaytestRecord& GetLastRecord() const { return Last; }

	/** The route of the open attempt so far. */
	ESkidPlaytestRoute GetCurrentRoute() const { return Current.Route; }

	/**
	 * A lane sample for the open attempt. MainChannel sets Main and ServiceLane sets Service; any other value (no
	 * commitment) is ignored, so the last non-none result stands.
	 */
	void NoteLane(int32 Lane);

	/** A scene was skipped. A pre-scene skip marks the session; a post-scene skip is applied when that scene ends. */
	void NoteSceneSkipped(ESkidScenePhase Phase);

	/**
	 * A scene ended, from the flow's single end path. A post-scene end rewrites the last won attempt's file with its final
	 * post_skipped. Nothing is written for other phases or when the last attempt was not won.
	 */
	void NoteSceneEnded(ESkidScenePhase Phase);

	/**
	 * Closes the open attempt and writes its record. Returns false when no attempt is open (nothing is written, so an
	 * attempt is never written twice) or when the write failed. Either way the attempt is closed.
	 * @param Seconds            Run seconds at the end of the attempt.
	 * @param Scheme             The control scheme at the end of the attempt.
	 * @param SchemeSwitchesNow  The controller's running scheme-switch count at the end.
	 */
	bool FinishAttempt(ESkidPlaytestOutcome Outcome, ESkidPlaytestCause Cause, double Seconds, ESkidPlaytestScheme Scheme, int32 SchemeSwitchesNow);

	/**
	 * The record outcome and cause for a terminal run state. Returns false for Running, which is not an end.
	 */
	static bool OutcomeForRunState(ESkidInterceptState State, ESkidPlaytestOutcome& OutOutcome, ESkidPlaytestCause& OutCause);

private:
	/** Writes Record as this attempt's file, replacing OwnPath when it is set. */
	bool WriteRecord(const FSkidPlaytestRecord& Record, const FString& Stem, const FString& OwnPath, FString& OutPath);

	FString SessionId;
	FString MissionName;
	int32 AttemptCount = 0;
	int32 WriteFailures = 0;
	int32 SwitchBaseline = 0;
	bool bAttemptOpen = false;
	bool bPreSkipped = false;
	bool bPostSkipPending = false;

	/** The open attempt's record, and its file stem (run-<session>-<nn>). */
	FSkidPlaytestRecord Current;
	FString CurrentStem;

	/** The last finished attempt. LastPath is empty when its write failed. */
	FSkidPlaytestRecord Last;
	FString LastStem;
	FString LastPath;
	bool bHaveLast = false;
};
