// Skid Patrol 2219

#include "Misc/AutomationTest.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/OutputDeviceRedirector.h"
#include "Misc/Paths.h"
#include "Playtest/SkidPlaytestRecord.h"
#include "SkidCourier.h"
#include "SkidCourierRoute.h"
#include "SkidCourseLanes.h"
#include "SkidGameTestWorld.h"
#include "SkidHullComponent.h"
#include "SkidInterceptRun.h"
#include "SkidInterceptTestSupport.h"
#include "SkidPatrolGameMode.h"
#include "SkidPawn.h"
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

// The tests below drive the real game mode (StartIntercept, NotifyRetry, NotifyQuit, EndPlay, NotifyPlaytestLane,
// SkipScene) in a game world, so the wiring is exercised and not only the recorder.
namespace SkidPlaytestGameWorld
{
	/** A floor, a PlayerStart 80 m behind the synthetic course start, and the game mode: a practice course until a run starts. */
	ASkidPatrolGameMode* StartCourse(FSkidGameWorld& W)
	{
		W.SpawnFloor();
		W.SpawnPlayerStart(FVector(-8000.f, 0.f, 0.f));
		if (!W.Start())
		{
			return nullptr;
		}
		return W.World->GetAuthGameMode<ASkidPatrolGameMode>();
	}

	/**
	 * Sets the output folder, then starts the run. The game mode makes its recorder, and reads the folder, on the first
	 * StartIntercept, so the folder must be set before it.
	 */
	USkidInterceptRun* StartRun(ASkidPatrolGameMode* Mode, const FString& Folder, USkidCourierRoute* Route)
	{
		if (!Mode)
		{
			return nullptr;
		}
		Mode->PlaytestOutputFolder = Folder;
		return Mode->StartIntercept(Route) ? Mode->GetInterceptRun() : nullptr;
	}

	/** Keeps the synthetic route alive for one test. */
	struct FGameRouteHandle
	{
		explicit FGameRouteHandle(USkidCourierRoute* InRoute) : Route(InRoute) {}
		~FGameRouteHandle()
		{
			if (Route)
			{
				Route->RemoveFromRoot();
			}
		}
		USkidCourierRoute* Route = nullptr;
	};

	/** Wrecks the skid, as a hull loss does. The run records the loss on the next step. */
	void DestroySkid(const FSkidGameWorld& W)
	{
		if (ASkidPawn* Skid = W.Controller ? Cast<ASkidPawn>(W.Controller->GetPawn()) : nullptr)
		{
			Skid->GetHull()->ApplyDamage(1000.f);
		}
	}

	/** Twenty 8-point hits stop the courier, which wins the run on the next step. */
	void StopCourier(USkidInterceptRun* Run)
	{
		ASkidCourier* Courier = Run->GetCourier();
		for (int32 Index = 0; Index < 20 && Courier; ++Index)
		{
			Courier->ReceiveShot(8.f, FVector2D(1.f, 0.f));
		}
	}

	/**
	 * Starts a run, feeds the game mode these skid positions the way the controller's tick does, quits, and reads back the
	 * route the attempt's file records. False when no file was written or it does not parse.
	 */
	bool RouteAfterSamples(const TCHAR* Name, const TArray<FVector2D>& Samples, ESkidPlaytestRoute& OutRoute)
	{
		const FString Folder = SkidPlaytestGameTest::MakeScratchFolder(Name);
		bool bOk = false;
		{
			FSkidGameWorld W;
			ASkidPatrolGameMode* Mode = StartCourse(W);
			FGameRouteHandle Handle(SkidInterceptSimTestSupport::MakeSyntheticRoute());
			if (StartRun(Mode, Folder, Handle.Route))
			{
				for (const FVector2D& Sample : Samples)
				{
					Mode->NotifyPlaytestLane(Sample);
				}
				Mode->NotifyQuit();
				FSkidPlaytestRecord Written;
				bOk = SkidPlaytestGameTest::ReadRecord(Mode->GetPlaytestRecorder()->GetLastPath(), Written);
				OutRoute = Written.Route;
			}
		}
		SkidPlaytestGameTest::RemoveTree(Folder);
		return bOk;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidPlaytestGameLossThenRetryUnwritable, "SkidPatrol.Game.Playtest.LossThenRetryUnwritableRestarts", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidPlaytestGameLossThenRetryUnwritable::RunTest(const FString& Parameters)
{
	using namespace SkidPlaytestGameWorld;
	const FString Root = SkidPlaytestGameTest::MakeScratchFolder(TEXT("GameUnwritable"));
	const FString Blocker = FPaths::Combine(Root, TEXT("blocker.txt"));
	TestTrue(TEXT("a file where the output folder should be"), FFileHelper::SaveStringToFile(TEXT("not a folder"), *Blocker));
	{
		FSkidGameWorld W;
		ASkidPatrolGameMode* Mode = StartCourse(W);
		FGameRouteHandle Handle(SkidInterceptSimTestSupport::MakeSyntheticRoute());
		// A folder path that runs through a file cannot be made, so the loss write fails.
		USkidInterceptRun* Run = StartRun(Mode, FPaths::Combine(Blocker, TEXT("sub")), Handle.Route);
		if (!TestNotNull(TEXT("the run starts"), Run))
		{
			return false;
		}
		USkidPlaytestRecorder* Recorder = Mode->GetPlaytestRecorder();
		if (!TestNotNull(TEXT("the recorder is made with the run"), Recorder))
		{
			return false;
		}

		SkidPlaytestGameTest::FSkidPlaytestWarningCapture Warnings;
		GLog->AddOutputDevice(&Warnings);
		DestroySkid(W);
		W.Tick(2);
		TestTrue(TEXT("the run is lost"), Run->GetState() == ESkidInterceptState::FailedDestroyed);
		// Past the results delay and the retry lockout.
		W.Tick(60);
		TestTrue(TEXT("the retry is accepted after a failed write"), Mode->NotifyRetry());
		GLog->RemoveOutputDevice(&Warnings);

		TestEqual(TEXT("the failed loss logs exactly one LogSkidPlaytest warning"), Warnings.Warnings, 1);
		TestEqual(TEXT("one failed write is counted"), Recorder->GetWriteFailures(), 1);
		TestTrue(TEXT("the run is running again"), Run->GetState() == ESkidInterceptState::Running);
		TestEqual(TEXT("the run restarted once"), Run->GetRestartCount(), 1);
		TestFalse(TEXT("the restarted run is not held"), Run->IsHeld());
		TestTrue(TEXT("attempt 2 is open after the retry"), Recorder->IsAttemptOpen());
		TestEqual(TEXT("two attempts begun"), Recorder->GetAttemptCount(), 2);
		TestTrue(TEXT("no file was written"), Recorder->GetLastPath().IsEmpty());
	}
	SkidPlaytestGameTest::RemoveTree(Root);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidPlaytestGameRetriesWriteThreeFiles, "SkidPatrol.Game.Playtest.RetriesWriteThreeFiles", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidPlaytestGameRetriesWriteThreeFiles::RunTest(const FString& Parameters)
{
	using namespace SkidPlaytestGameWorld;
	const FString Folder = SkidPlaytestGameTest::MakeScratchFolder(TEXT("GameRetries"));
	{
		FSkidGameWorld W;
		ASkidPatrolGameMode* Mode = StartCourse(W);
		FGameRouteHandle Handle(SkidInterceptSimTestSupport::MakeSyntheticRoute());
		USkidInterceptRun* Run = StartRun(Mode, Folder, Handle.Route);
		if (!TestNotNull(TEXT("the run starts"), Run))
		{
			return false;
		}
		USkidPlaytestRecorder* Recorder = Mode->GetPlaytestRecorder();
		if (!TestNotNull(TEXT("the recorder is made with the run"), Recorder))
		{
			return false;
		}

		TArray<FString> Paths;
		// Attempts 1 and 2 each run live for two seconds, then retry: the retry abandons the live attempt through the real call.
		for (int32 Attempt = 0; Attempt < 2; ++Attempt)
		{
			W.Tick(120);
			TestTrue(TEXT("a live run can be retried"), Mode->NotifyRetry());
			Paths.Add(Recorder->GetLastPath());
		}
		// Attempt 3 is won, and the win is written when the run ends.
		W.Tick(60);
		StopCourier(Run);
		W.Tick(2);
		TestTrue(TEXT("attempt 3 is won"), Run->GetState() == ESkidInterceptState::Won);
		Paths.Add(Recorder->GetLastPath());

		TestEqual(TEXT("three files, one per attempt"), SkidPlaytestGameTest::CountJsonFiles(Folder), 3);
		TestNotEqual(TEXT("attempts 1 and 2 are distinct files"), Paths[0], Paths[1]);
		TestNotEqual(TEXT("attempts 2 and 3 are distinct files"), Paths[1], Paths[2]);

		const ESkidPlaytestOutcome Outcomes[3] = {ESkidPlaytestOutcome::Abandoned, ESkidPlaytestOutcome::Abandoned, ESkidPlaytestOutcome::Won};
		for (int32 Index = 0; Index < 3; ++Index)
		{
			FSkidPlaytestRecord Written;
			if (!TestTrue(FString::Printf(TEXT("attempt %d's file reads back"), Index + 1), SkidPlaytestGameTest::ReadRecord(Paths[Index], Written)))
			{
				continue;
			}
			TestEqual(FString::Printf(TEXT("attempt %d has retries_so_far %d"), Index + 1, Index), Written.Retries, Index);
			TestEqual(FString::Printf(TEXT("attempt %d outcome"), Index + 1), Written.Outcome, Outcomes[Index]);
		}

		// A retry abandons with no cause, and the abandoned attempt keeps its run time: it is taken before the restart resets the clock.
		FSkidPlaytestRecord FirstAbandon;
		if (SkidPlaytestGameTest::ReadRecord(Paths[0], FirstAbandon))
		{
			TestEqual(TEXT("a retry abandons with cause none"), FirstAbandon.Cause, ESkidPlaytestCause::None);
			TestTrue(TEXT("the abandoned attempt keeps about two seconds of run time"), FirstAbandon.TimeSeconds > 1.0 && FirstAbandon.TimeSeconds < 3.0);
		}
	}
	SkidPlaytestGameTest::RemoveTree(Folder);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidPlaytestGameQuitWritesOnce, "SkidPatrol.Game.Playtest.QuitWritesOnce", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidPlaytestGameQuitWritesOnce::RunTest(const FString& Parameters)
{
	using namespace SkidPlaytestGameWorld;
	// The controller's quit and the teardown EndPlay both reach NotifyQuit; the open attempt is written once.
	const FString Folder = SkidPlaytestGameTest::MakeScratchFolder(TEXT("GameQuit"));
	FString QuitPath;
	{
		FSkidGameWorld W;
		ASkidPatrolGameMode* Mode = StartCourse(W);
		FGameRouteHandle Handle(SkidInterceptSimTestSupport::MakeSyntheticRoute());
		if (!TestNotNull(TEXT("the run starts"), StartRun(Mode, Folder, Handle.Route)))
		{
			return false;
		}
		W.Tick(60);
		Mode->NotifyQuit();
		QuitPath = Mode->GetPlaytestRecorder()->GetLastPath();
		TestEqual(TEXT("quit writes the open attempt"), SkidPlaytestGameTest::CountJsonFiles(Folder), 1);
		Mode->NotifyQuit();
		TestEqual(TEXT("a second quit writes nothing"), SkidPlaytestGameTest::CountJsonFiles(Folder), 1);
	}
	// Tearing the world down runs EndPlay, which calls NotifyQuit again. Nothing is left open, so nothing is written.
	TestEqual(TEXT("the teardown EndPlay adds no file"), SkidPlaytestGameTest::CountJsonFiles(Folder), 1);
	FSkidPlaytestRecord Written;
	TestTrue(TEXT("the quit file reads back"), SkidPlaytestGameTest::ReadRecord(QuitPath, Written));
	TestEqual(TEXT("outcome abandoned"), Written.Outcome, ESkidPlaytestOutcome::Abandoned);
	TestEqual(TEXT("cause quit"), Written.Cause, ESkidPlaytestCause::Quit);
	TestTrue(TEXT("about one second of run time before the quit"), Written.TimeSeconds > 0.5 && Written.TimeSeconds < 2.0);
	SkidPlaytestGameTest::RemoveTree(Folder);

	// A run still open when the world is torn down is written by EndPlay as abandoned on quit.
	const FString OpenFolder = SkidPlaytestGameTest::MakeScratchFolder(TEXT("GameQuitOpen"));
	{
		FSkidGameWorld W;
		ASkidPatrolGameMode* Mode = StartCourse(W);
		FGameRouteHandle Handle(SkidInterceptSimTestSupport::MakeSyntheticRoute());
		if (!TestNotNull(TEXT("the run starts"), StartRun(Mode, OpenFolder, Handle.Route)))
		{
			return false;
		}
		W.Tick(60);
	}
	TestEqual(TEXT("EndPlay writes the open attempt once"), SkidPlaytestGameTest::CountJsonFiles(OpenFolder), 1);
	SkidPlaytestGameTest::RemoveTree(OpenFolder);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidPlaytestGameWonPostSkipRewritten, "SkidPatrol.Game.Playtest.WonPostSkipRewritten", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidPlaytestGameWonPostSkipRewritten::RunTest(const FString& Parameters)
{
	using namespace SkidPlaytestGameWorld;
	const FString Folder = SkidPlaytestGameTest::MakeScratchFolder(TEXT("GameWonSkip"));
	{
		FSkidGameWorld W;
		ASkidPatrolGameMode* Mode = StartCourse(W);
		FGameRouteHandle Handle(SkidInterceptSimTestSupport::MakeSyntheticRoute());
		USkidInterceptRun* Run = StartRun(Mode, Folder, Handle.Route);
		if (!TestNotNull(TEXT("the run starts"), Run))
		{
			return false;
		}
		USkidPlaytestRecorder* Recorder = Mode->GetPlaytestRecorder();
		if (!TestNotNull(TEXT("the recorder is made with the run"), Recorder))
		{
			return false;
		}

		TestTrue(TEXT("the pre-scene starts"), Mode->StartMissionScenes());
		TestTrue(TEXT("the pre-scene is skipped"), Mode->SkipScene());
		StopCourier(Run);
		W.Tick(2);
		TestTrue(TEXT("a win starts the post-scene"), Mode->IsSceneActive());
		const FString WonPath = Recorder->GetLastPath();

		FSkidPlaytestRecord WonRecord;
		TestTrue(TEXT("the won file reads back"), SkidPlaytestGameTest::ReadRecord(WonPath, WonRecord));
		TestEqual(TEXT("outcome won"), WonRecord.Outcome, ESkidPlaytestOutcome::Won);
		TestTrue(TEXT("pre_skipped is recorded"), WonRecord.bPreSkipped);
		TestFalse(TEXT("post_skipped is false until the post-scene ends"), WonRecord.bPostSkipped);

		TestTrue(TEXT("the post-scene is skipped"), Mode->SkipScene());
		TestFalse(TEXT("the post-scene is no longer on screen"), Mode->IsSceneActive());
		FSkidPlaytestRecord Rewritten;
		TestTrue(TEXT("the rewritten file reads back"), SkidPlaytestGameTest::ReadRecord(WonPath, Rewritten));
		TestTrue(TEXT("post_skipped is true once the skipped post-scene ends"), Rewritten.bPostSkipped);
		TestTrue(TEXT("pre_skipped is still recorded"), Rewritten.bPreSkipped);
		TestEqual(TEXT("the rewrite keeps one file"), SkidPlaytestGameTest::CountJsonFiles(Folder), 1);
	}
	SkidPlaytestGameTest::RemoveTree(Folder);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidPlaytestGameLaneSampledAfterFork, "SkidPatrol.Game.Playtest.LaneSampledAfterFork", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidPlaytestGameLaneSampledAfterFork::RunTest(const FString& Parameters)
{
	using namespace SkidPlaytestGameWorld;
	// The synthetic fork is at 300 m. Before it the two lanes coincide, so a sample there commits nothing.
	const FVector2D BeforeFork(0.f, 0.f);
	const FVector2D MainPast(90000.f, -16000.f);
	const FVector2D ServicePast(90000.f, 1200.f);
	// Outside both lanes' half-width: the nearest lane is 78 m away, past the 15 m half-width, so it is no lane at all.
	const FVector2D OffLanes(90000.f, 9000.f);

	ESkidPlaytestRoute Route = ESkidPlaytestRoute::Unknown;
	TestTrue(TEXT("the main-channel run is written"), RouteAfterSamples(TEXT("LaneMain"), TArray<FVector2D>{BeforeFork, MainPast, OffLanes}, Route));
	TestEqual(TEXT("the main channel past the fork is committed; an off-lane sample does not reset it"), Route, ESkidPlaytestRoute::Main);

	Route = ESkidPlaytestRoute::Unknown;
	TestTrue(TEXT("the service-lane run is written"), RouteAfterSamples(TEXT("LaneService"), TArray<FVector2D>{BeforeFork, ServicePast, OffLanes}, Route));
	TestEqual(TEXT("the service lane past the fork is committed"), Route, ESkidPlaytestRoute::Service);

	Route = ESkidPlaytestRoute::Unknown;
	TestTrue(TEXT("the no-lane run is written"), RouteAfterSamples(TEXT("LaneNone"), TArray<FVector2D>{BeforeFork, OffLanes}, Route));
	TestEqual(TEXT("no lane committed past the fork is recorded as unknown"), Route, ESkidPlaytestRoute::Unknown);
	return true;
}

#endif
