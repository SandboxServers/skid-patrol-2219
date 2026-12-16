// Skid Patrol 2219

#include "Misc/AutomationTest.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/OutputDeviceRedirector.h"
#include "Misc/Paths.h"
#include "Playtest/SkidPlaytestRecord.h"
#include "SkidCourseLanes.h"
#include "SkidPlaytestRecorder.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace SkidPlaytestGameTest
{
	FString MakeScratchFolder(const TCHAR* Name)
	{
		return FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("AutomationTests"), TEXT("PlaytestGame"), FString::Printf(TEXT("%s-%s"), Name, *FGuid::NewGuid().ToString(EGuidFormats::Digits)));
	}

	void RemoveTree(const FString& Root)
	{
		FPlatformFileManager::Get().GetPlatformFile().DeleteDirectoryRecursively(*Root);
	}

	int32 CountJsonFiles(const FString& Folder)
	{
		TArray<FString> Files;
		IFileManager::Get().FindFiles(Files, *FPaths::Combine(Folder, TEXT("*.json")), true, false);
		return Files.Num();
	}

	bool ReadRecord(const FString& Path, FSkidPlaytestRecord& OutRecord)
	{
		FString Text;
		return FFileHelper::LoadFileToString(Text, *Path) && FSkidPlaytestJson::FromJson(Text, OutRecord);
	}

	/** Counts LogSkidPlaytest warnings while it is registered on GLog. */
	class FSkidPlaytestWarningCapture : public FOutputDevice
	{
	public:
		int32 Warnings = 0;

		virtual void Serialize(const TCHAR* V, ELogVerbosity::Type Verbosity, const FName& Category) override
		{
			if (Category == FName(TEXT("LogSkidPlaytest")) && Verbosity == ELogVerbosity::Warning)
			{
				++Warnings;
			}
		}
	};

	/** A recorder kept alive for one test, writing into its own folder. */
	struct FRecorderScope
	{
		USkidPlaytestRecorder* Recorder = nullptr;

		explicit FRecorderScope(const FString& Folder)
		{
			Recorder = NewObject<USkidPlaytestRecorder>(GetTransientPackage());
			Recorder->AddToRoot();
			Recorder->OutputFolder = Folder;
			Recorder->BeginSession(TEXT("S1"), FName(TEXT("E1M01")));
		}

		~FRecorderScope()
		{
			Recorder->RemoveFromRoot();
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidPlaytestGameWonWritesOneFile, "SkidPatrol.Game.Playtest.WonWritesOneFile", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidPlaytestGameWonWritesOneFile::RunTest(const FString& Parameters)
{
	const FString Folder = SkidPlaytestGameTest::MakeScratchFolder(TEXT("Won"));
	{
		SkidPlaytestGameTest::FRecorderScope Scope(Folder);
		USkidPlaytestRecorder* Recorder = Scope.Recorder;

		Recorder->BeginAttempt(0);
		Recorder->NoteLane(FSkidCourseLanes::ServiceLane);
		TestTrue(TEXT("the won attempt is written"), Recorder->FinishAttempt(ESkidPlaytestOutcome::Won, ESkidPlaytestCause::None, 61.2, ESkidPlaytestScheme::Classic, 0));
		TestFalse(TEXT("the attempt is closed"), Recorder->IsAttemptOpen());
		TestEqual(TEXT("one file after the win"), SkidPlaytestGameTest::CountJsonFiles(Folder), 1);
		TestEqual(TEXT("file name is run-<session>-01"), FPaths::GetCleanFilename(Recorder->GetLastPath()), FString(TEXT("run-S1-01.json")));

		FSkidPlaytestRecord Written;
		TestTrue(TEXT("the file reads back"), SkidPlaytestGameTest::ReadRecord(Recorder->GetLastPath(), Written));
		TestEqual(TEXT("outcome won"), Written.Outcome, ESkidPlaytestOutcome::Won);
		TestEqual(TEXT("cause none"), Written.Cause, ESkidPlaytestCause::None);
		TestEqual(TEXT("route service"), Written.Route, ESkidPlaytestRoute::Service);
		TestEqual(TEXT("mission E1M01"), Written.Mission, FString(TEXT("E1M01")));
		TestFalse(TEXT("post_skipped false before the post-scene ends"), Written.bPostSkipped);

		// The post-scene ends by skip: the same file is rewritten, still one file.
		Recorder->NoteSceneSkipped(ESkidScenePhase::Post);
		Recorder->NoteSceneEnded(ESkidScenePhase::Post);
		TestEqual(TEXT("still one file after the post-scene"), SkidPlaytestGameTest::CountJsonFiles(Folder), 1);
		FSkidPlaytestRecord Rewritten;
		TestTrue(TEXT("the rewritten file reads back"), SkidPlaytestGameTest::ReadRecord(Recorder->GetLastPath(), Rewritten));
		TestTrue(TEXT("post_skipped is true after a skipped post-scene"), Rewritten.bPostSkipped);
	}
	SkidPlaytestGameTest::RemoveTree(Folder);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidPlaytestGameWonPostSceneNotSkipped, "SkidPatrol.Game.Playtest.WonPostSceneNotSkipped", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidPlaytestGameWonPostSceneNotSkipped::RunTest(const FString& Parameters)
{
	const FString Folder = SkidPlaytestGameTest::MakeScratchFolder(TEXT("WonNotSkipped"));
	{
		SkidPlaytestGameTest::FRecorderScope Scope(Folder);
		USkidPlaytestRecorder* Recorder = Scope.Recorder;
		Recorder->BeginAttempt(0);
		Recorder->FinishAttempt(ESkidPlaytestOutcome::Won, ESkidPlaytestCause::None, 60.f, ESkidPlaytestScheme::Classic, 0);
		Recorder->NoteSceneEnded(ESkidScenePhase::Post);

		FSkidPlaytestRecord Written;
		TestTrue(TEXT("the file reads back"), SkidPlaytestGameTest::ReadRecord(Recorder->GetLastPath(), Written));
		TestFalse(TEXT("a post-scene played to its end is not skipped"), Written.bPostSkipped);
	}
	SkidPlaytestGameTest::RemoveTree(Folder);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidPlaytestGameLostEscaped, "SkidPatrol.Game.Playtest.LostEscaped", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidPlaytestGameLostEscaped::RunTest(const FString& Parameters)
{
	const FString Folder = SkidPlaytestGameTest::MakeScratchFolder(TEXT("Escaped"));
	{
		SkidPlaytestGameTest::FRecorderScope Scope(Folder);
		USkidPlaytestRecorder* Recorder = Scope.Recorder;

		ESkidPlaytestOutcome Outcome = ESkidPlaytestOutcome::Won;
		ESkidPlaytestCause Cause = ESkidPlaytestCause::None;
		TestTrue(TEXT("a failed-escaped run maps to a terminal outcome"), USkidPlaytestRecorder::OutcomeForRunState(ESkidInterceptState::FailedEscaped, Outcome, Cause));
		TestEqual(TEXT("escaped is a loss"), Outcome, ESkidPlaytestOutcome::Lost);
		TestEqual(TEXT("escaped is gate crossed"), Cause, ESkidPlaytestCause::GateCrossed);

		Recorder->BeginAttempt(0);
		TestTrue(TEXT("the lost attempt is written"), Recorder->FinishAttempt(Outcome, Cause, 33.333, ESkidPlaytestScheme::Classic, 0));

		FSkidPlaytestRecord Written;
		TestTrue(TEXT("the file reads back"), SkidPlaytestGameTest::ReadRecord(Recorder->GetLastPath(), Written));
		TestEqual(TEXT("outcome lost"), Written.Outcome, ESkidPlaytestOutcome::Lost);
		TestEqual(TEXT("cause gate_crossed"), Written.Cause, ESkidPlaytestCause::GateCrossed);
		TestEqual(TEXT("route unknown with no lane sampled"), Written.Route, ESkidPlaytestRoute::Unknown);
		TestTrue(TEXT("time rounded to 0.01"), FMath::IsNearlyEqual(Written.TimeSeconds, 33.33, 1e-6));
	}
	SkidPlaytestGameTest::RemoveTree(Folder);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidPlaytestGameLostDestroyed, "SkidPatrol.Game.Playtest.LostDestroyed", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidPlaytestGameLostDestroyed::RunTest(const FString& Parameters)
{
	const FString Folder = SkidPlaytestGameTest::MakeScratchFolder(TEXT("Destroyed"));
	{
		SkidPlaytestGameTest::FRecorderScope Scope(Folder);
		USkidPlaytestRecorder* Recorder = Scope.Recorder;

		ESkidPlaytestOutcome Outcome = ESkidPlaytestOutcome::Won;
		ESkidPlaytestCause Cause = ESkidPlaytestCause::None;
		TestTrue(TEXT("a failed-destroyed run maps to a terminal outcome"), USkidPlaytestRecorder::OutcomeForRunState(ESkidInterceptState::FailedDestroyed, Outcome, Cause));
		TestEqual(TEXT("destroyed is a loss"), Outcome, ESkidPlaytestOutcome::Lost);
		TestEqual(TEXT("destroyed is player destroyed"), Cause, ESkidPlaytestCause::PlayerDestroyed);
		TestFalse(TEXT("a running run is not an end"), USkidPlaytestRecorder::OutcomeForRunState(ESkidInterceptState::Running, Outcome, Cause));

		Recorder->BeginAttempt(0);
		Recorder->FinishAttempt(Outcome, Cause, 12.5, ESkidPlaytestScheme::Classic, 0);

		FSkidPlaytestRecord Written;
		TestTrue(TEXT("the file reads back"), SkidPlaytestGameTest::ReadRecord(Recorder->GetLastPath(), Written));
		TestEqual(TEXT("cause player_destroyed"), Written.Cause, ESkidPlaytestCause::PlayerDestroyed);
		TestFalse(TEXT("a loss has no post-scene to skip"), Written.bPostSkipped);
	}
	SkidPlaytestGameTest::RemoveTree(Folder);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidPlaytestGameAbandonedOnRetry, "SkidPatrol.Game.Playtest.AbandonedOnRetry", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidPlaytestGameAbandonedOnRetry::RunTest(const FString& Parameters)
{
	const FString Folder = SkidPlaytestGameTest::MakeScratchFolder(TEXT("AbandonRetry"));
	{
		SkidPlaytestGameTest::FRecorderScope Scope(Folder);
		USkidPlaytestRecorder* Recorder = Scope.Recorder;

		Recorder->BeginAttempt(0);
		Recorder->NoteLane(FSkidCourseLanes::MainChannel);
		TestTrue(TEXT("the abandoned attempt is written"), Recorder->FinishAttempt(ESkidPlaytestOutcome::Abandoned, ESkidPlaytestCause::None, 20.f, ESkidPlaytestScheme::Classic, 0));
		Recorder->BeginAttempt(0);
		TestEqual(TEXT("one file for the abandoned attempt"), SkidPlaytestGameTest::CountJsonFiles(Folder), 1);

		FSkidPlaytestRecord Written;
		TestTrue(TEXT("the file reads back"), SkidPlaytestGameTest::ReadRecord(FPaths::Combine(Folder, TEXT("run-S1-01.json")), Written));
		TestEqual(TEXT("outcome abandoned"), Written.Outcome, ESkidPlaytestOutcome::Abandoned);
		TestEqual(TEXT("cause none on a retry"), Written.Cause, ESkidPlaytestCause::None);
		TestEqual(TEXT("route main kept"), Written.Route, ESkidPlaytestRoute::Main);
	}
	SkidPlaytestGameTest::RemoveTree(Folder);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidPlaytestGameAbandonedOnQuit, "SkidPatrol.Game.Playtest.AbandonedOnQuit", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidPlaytestGameAbandonedOnQuit::RunTest(const FString& Parameters)
{
	const FString Folder = SkidPlaytestGameTest::MakeScratchFolder(TEXT("AbandonQuit"));
	{
		SkidPlaytestGameTest::FRecorderScope Scope(Folder);
		USkidPlaytestRecorder* Recorder = Scope.Recorder;

		Recorder->BeginAttempt(0);
		TestTrue(TEXT("quit writes the open attempt"), Recorder->FinishAttempt(ESkidPlaytestOutcome::Abandoned, ESkidPlaytestCause::Quit, 4.2, ESkidPlaytestScheme::Classic, 0));
		TestFalse(TEXT("a second finish writes nothing"), Recorder->FinishAttempt(ESkidPlaytestOutcome::Abandoned, ESkidPlaytestCause::Quit, 4.2, ESkidPlaytestScheme::Classic, 0));
		TestEqual(TEXT("exactly one file for the attempt"), SkidPlaytestGameTest::CountJsonFiles(Folder), 1);

		FSkidPlaytestRecord Written;
		TestTrue(TEXT("the file reads back"), SkidPlaytestGameTest::ReadRecord(Recorder->GetLastPath(), Written));
		TestEqual(TEXT("outcome abandoned"), Written.Outcome, ESkidPlaytestOutcome::Abandoned);
		TestEqual(TEXT("cause quit"), Written.Cause, ESkidPlaytestCause::Quit);
	}
	SkidPlaytestGameTest::RemoveTree(Folder);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidPlaytestGameRouteMainChannel, "SkidPatrol.Game.Playtest.RouteMainChannel", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidPlaytestGameRouteMainChannel::RunTest(const FString& Parameters)
{
	const FString Folder = SkidPlaytestGameTest::MakeScratchFolder(TEXT("RouteMain"));
	{
		SkidPlaytestGameTest::FRecorderScope Scope(Folder);
		USkidPlaytestRecorder* Recorder = Scope.Recorder;

		Recorder->BeginAttempt(0);
		Recorder->NoteLane(FSkidCourseLanes::MainChannel);
		Recorder->NoteLane(FSkidCourseLanes::NoLane);
		Recorder->FinishAttempt(ESkidPlaytestOutcome::Lost, ESkidPlaytestCause::GateCrossed, 30.f, ESkidPlaytestScheme::Classic, 0);

		FSkidPlaytestRecord Written;
		TestTrue(TEXT("the file reads back"), SkidPlaytestGameTest::ReadRecord(Recorder->GetLastPath(), Written));
		TestEqual(TEXT("main channel is recorded as main"), Written.Route, ESkidPlaytestRoute::Main);
	}
	SkidPlaytestGameTest::RemoveTree(Folder);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidPlaytestGameRouteServiceLane, "SkidPatrol.Game.Playtest.RouteServiceLane", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidPlaytestGameRouteServiceLane::RunTest(const FString& Parameters)
{
	const FString Folder = SkidPlaytestGameTest::MakeScratchFolder(TEXT("RouteService"));
	{
		SkidPlaytestGameTest::FRecorderScope Scope(Folder);
		USkidPlaytestRecorder* Recorder = Scope.Recorder;

		// The last non-none lane wins: service, then main, then no commitment, leaves main; the service lane alone gives service.
		Recorder->BeginAttempt(0);
		Recorder->NoteLane(FSkidCourseLanes::ServiceLane);
		Recorder->NoteLane(FSkidCourseLanes::NoLane);
		Recorder->FinishAttempt(ESkidPlaytestOutcome::Lost, ESkidPlaytestCause::GateCrossed, 30.f, ESkidPlaytestScheme::Classic, 0);

		FSkidPlaytestRecord Written;
		TestTrue(TEXT("the file reads back"), SkidPlaytestGameTest::ReadRecord(Recorder->GetLastPath(), Written));
		TestEqual(TEXT("service lane is recorded as service, a no-commitment sample does not reset it"), Written.Route, ESkidPlaytestRoute::Service);
	}
	SkidPlaytestGameTest::RemoveTree(Folder);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidPlaytestGameRouteNone, "SkidPatrol.Game.Playtest.RouteNone", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidPlaytestGameRouteNone::RunTest(const FString& Parameters)
{
	const FString Folder = SkidPlaytestGameTest::MakeScratchFolder(TEXT("RouteNone"));
	{
		SkidPlaytestGameTest::FRecorderScope Scope(Folder);
		USkidPlaytestRecorder* Recorder = Scope.Recorder;

		Recorder->BeginAttempt(0);
		Recorder->NoteLane(FSkidCourseLanes::NoLane);
		Recorder->NoteLane(FSkidCourseLanes::CourierLane);
		Recorder->FinishAttempt(ESkidPlaytestOutcome::Abandoned, ESkidPlaytestCause::Quit, 5.f, ESkidPlaytestScheme::Classic, 0);

		FSkidPlaytestRecord Written;
		TestTrue(TEXT("the file reads back"), SkidPlaytestGameTest::ReadRecord(Recorder->GetLastPath(), Written));
		TestEqual(TEXT("no commitment is recorded as unknown"), Written.Route, ESkidPlaytestRoute::Unknown);
	}
	SkidPlaytestGameTest::RemoveTree(Folder);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidPlaytestGameThreeAttempts, "SkidPatrol.Game.Playtest.ThreeAttempts", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidPlaytestGameThreeAttempts::RunTest(const FString& Parameters)
{
	const FString Folder = SkidPlaytestGameTest::MakeScratchFolder(TEXT("Three"));
	{
		SkidPlaytestGameTest::FRecorderScope Scope(Folder);
		USkidPlaytestRecorder* Recorder = Scope.Recorder;

		TArray<FString> Paths;
		for (int32 Attempt = 0; Attempt < 3; ++Attempt)
		{
			Recorder->BeginAttempt(0);
			const bool bWon = Attempt == 2;
			Recorder->FinishAttempt(bWon ? ESkidPlaytestOutcome::Won : ESkidPlaytestOutcome::Lost, bWon ? ESkidPlaytestCause::None : ESkidPlaytestCause::PlayerDestroyed, 40.f + Attempt, ESkidPlaytestScheme::Classic, 0);
			Paths.Add(Recorder->GetLastPath());
		}

		TestEqual(TEXT("three files, one per attempt"), SkidPlaytestGameTest::CountJsonFiles(Folder), 3);
		TestNotEqual(TEXT("attempts 1 and 2 are distinct files"), Paths[0], Paths[1]);
		TestNotEqual(TEXT("attempts 2 and 3 are distinct files"), Paths[1], Paths[2]);

		const int32 Expected[3] = {0, 1, 2};
		for (int32 Attempt = 0; Attempt < 3; ++Attempt)
		{
			FSkidPlaytestRecord Written;
			TestTrue(TEXT("the attempt's file reads back"), SkidPlaytestGameTest::ReadRecord(Paths[Attempt], Written));
			TestEqual(FString::Printf(TEXT("attempt %d has retries_so_far %d"), Attempt + 1, Expected[Attempt]), Written.Retries, Expected[Attempt]);
		}
	}
	SkidPlaytestGameTest::RemoveTree(Folder);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidPlaytestGameUnwritableFolderStillRestarts, "SkidPatrol.Game.Playtest.UnwritableFolderStillRestarts", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidPlaytestGameUnwritableFolderStillRestarts::RunTest(const FString& Parameters)
{
	const FString Root = SkidPlaytestGameTest::MakeScratchFolder(TEXT("Unwritable"));
	const FString Blocker = FPaths::Combine(Root, TEXT("blocker.txt"));
	TestTrue(TEXT("a file where the folder should be"), FFileHelper::SaveStringToFile(TEXT("not a folder"), *Blocker));

	{
		// A folder path that runs through a file cannot be made, so every write fails.
		SkidPlaytestGameTest::FRecorderScope Scope(FPaths::Combine(Blocker, TEXT("sub")));
		USkidPlaytestRecorder* Recorder = Scope.Recorder;

		Recorder->BeginAttempt(0);
		const bool bLostWritten = Recorder->FinishAttempt(ESkidPlaytestOutcome::Lost, ESkidPlaytestCause::GateCrossed, 30.f, ESkidPlaytestScheme::Classic, 0);
		// The retry still opens the next attempt: the recorder never stops the run.
		Recorder->BeginAttempt(0);

		TestFalse(TEXT("the loss is not written"), bLostWritten);
		TestEqual(TEXT("the failed write is counted (the writer logs its LogSkidPlaytest warning)"), Recorder->GetWriteFailures(), 1);
		TestTrue(TEXT("the retry opens attempt 2"), Recorder->IsAttemptOpen());
		TestEqual(TEXT("attempt 2 is the second begun"), Recorder->GetAttemptCount(), 2);
		TestTrue(TEXT("no path after a failed write"), Recorder->GetLastPath().IsEmpty());
	}
	SkidPlaytestGameTest::RemoveTree(Root);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidPlaytestGamePreSkippedAndScheme, "SkidPatrol.Game.Playtest.PreSkippedAndScheme", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidPlaytestGamePreSkippedAndScheme::RunTest(const FString& Parameters)
{
	const FString Folder = SkidPlaytestGameTest::MakeScratchFolder(TEXT("PreSkip"));
	{
		SkidPlaytestGameTest::FRecorderScope Scope(Folder);
		USkidPlaytestRecorder* Recorder = Scope.Recorder;

		// The pre-scene is skipped before the run starts; the controller has switched scheme 4 times by then.
		Recorder->NoteSceneSkipped(ESkidScenePhase::Pre);
		Recorder->NoteSceneEnded(ESkidScenePhase::Pre);
		Recorder->BeginAttempt(4);
		Recorder->FinishAttempt(ESkidPlaytestOutcome::Won, ESkidPlaytestCause::None, 58.f, ESkidPlaytestScheme::Modern, 6);

		FSkidPlaytestRecord Written;
		TestTrue(TEXT("the file reads back"), SkidPlaytestGameTest::ReadRecord(Recorder->GetLastPath(), Written));
		TestTrue(TEXT("pre_skipped is recorded"), Written.bPreSkipped);
		TestEqual(TEXT("scheme is modern"), Written.Scheme, ESkidPlaytestScheme::Modern);
		TestEqual(TEXT("two switches during the attempt (6 minus the 4 before it)"), Written.SchemeSwitches, 2);
	}
	SkidPlaytestGameTest::RemoveTree(Folder);
	return true;
}

#endif
