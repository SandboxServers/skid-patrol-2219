// Skid Patrol 2219

#include "SkidPlaytestRecorder.h"
#include "SkidCourseLanes.h"

void USkidPlaytestRecorder::BeginSession(const FString& InSessionId, FName InMission)
{
	SessionId = InSessionId;
	MissionName = InMission.ToString();
	AttemptCount = 0;
	bAttemptOpen = false;
	bPreSkipped = false;
	bPostSkipPending = false;
	bHaveLast = false;
	LastPath.Reset();
}

void USkidPlaytestRecorder::BeginAttempt(int32 SchemeSwitchesNow)
{
	++AttemptCount;
	SwitchBaseline = SchemeSwitchesNow;

	Current = FSkidPlaytestRecord();
	Current.Mission = MissionName;
	Current.Retries = AttemptCount - 1;
	CurrentStem = FString::Printf(TEXT("run-%s-%02d"), *SessionId, AttemptCount);
	bAttemptOpen = true;
}

void USkidPlaytestRecorder::NoteLane(int32 Lane)
{
	if (!bAttemptOpen)
	{
		return;
	}
	if (Lane == FSkidCourseLanes::MainChannel)
	{
		Current.Route = ESkidPlaytestRoute::Main;
	}
	else if (Lane == FSkidCourseLanes::ServiceLane)
	{
		Current.Route = ESkidPlaytestRoute::Service;
	}
}

void USkidPlaytestRecorder::NoteSceneSkipped(ESkidScenePhase Phase)
{
	if (Phase == ESkidScenePhase::Pre)
	{
		bPreSkipped = true;
	}
	else if (Phase == ESkidScenePhase::Post)
	{
		bPostSkipPending = true;
	}
}

void USkidPlaytestRecorder::NoteSceneEnded(ESkidScenePhase Phase)
{
	if (Phase != ESkidScenePhase::Post)
	{
		return;
	}

	const bool bSkipped = bPostSkipPending;
	bPostSkipPending = false;
	if (!bHaveLast || Last.Outcome != ESkidPlaytestOutcome::Won || LastPath.IsEmpty())
	{
		return;
	}

	// The won attempt's file is rewritten in place, so it still holds exactly one record.
	Last.bPostSkipped = bSkipped;
	FString Path;
	if (WriteRecord(Last, LastStem, LastPath, Path))
	{
		LastPath = Path;
	}
}

bool USkidPlaytestRecorder::FinishAttempt(ESkidPlaytestOutcome Outcome, ESkidPlaytestCause Cause, double Seconds, ESkidPlaytestScheme Scheme, int32 SchemeSwitchesNow)
{
	if (!bAttemptOpen)
	{
		return false;
	}
	bAttemptOpen = false;

	Current.Outcome = Outcome;
	Current.Cause = Cause;
	Current.TimeSeconds = Seconds;
	Current.bPreSkipped = bPreSkipped;
	Current.bPostSkipped = false;
	Current.Scheme = Scheme;
	Current.SchemeSwitches = FMath::Max(0, SchemeSwitchesNow - SwitchBaseline);

	FString Path;
	const bool bWritten = WriteRecord(Current, CurrentStem, FString(), Path);

	Last = Current;
	LastStem = CurrentStem;
	LastPath = bWritten ? Path : FString();
	bHaveLast = true;
	return bWritten;
}

bool USkidPlaytestRecorder::OutcomeForRunState(ESkidInterceptState State, ESkidPlaytestOutcome& OutOutcome, ESkidPlaytestCause& OutCause)
{
	switch (State)
	{
		case ESkidInterceptState::Won:
			OutOutcome = ESkidPlaytestOutcome::Won;
			OutCause = ESkidPlaytestCause::None;
			return true;
		case ESkidInterceptState::FailedEscaped:
			OutOutcome = ESkidPlaytestOutcome::Lost;
			OutCause = ESkidPlaytestCause::GateCrossed;
			return true;
		case ESkidInterceptState::FailedDestroyed:
			OutOutcome = ESkidPlaytestOutcome::Lost;
			OutCause = ESkidPlaytestCause::PlayerDestroyed;
			return true;
		case ESkidInterceptState::Running:
			break;
	}
	return false;
}

bool USkidPlaytestRecorder::WriteRecord(const FSkidPlaytestRecord& Record, const FString& Stem, const FString& OwnPath, FString& OutPath)
{
	// A failed write is a warning from the writer, never a reason to stop the run.
	const bool bWritten = FSkidPlaytestWriter::Write(OutputFolder, Stem, Record, OwnPath, OutPath);
	if (!bWritten)
	{
		++WriteFailures;
	}
	return bWritten;
}
