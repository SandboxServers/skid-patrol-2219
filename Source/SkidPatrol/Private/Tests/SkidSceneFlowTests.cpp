// Skid Patrol 2219

#include "Misc/AutomationTest.h"
#include "SkidCourier.h"
#include "SkidCourierRoute.h"
#include "SkidGameTestWorld.h"
#include "SkidHullComponent.h"
#include "SkidInterceptRun.h"
#include "SkidInterceptTestSupport.h"
#include "SkidPatrolGameMode.h"
#include "SkidPatrolPlayerController.h"
#include "SkidPawn.h"
#include "SkidSceneFlow.h"
#include "SkidStoryRows.h"
#include "SkidStoryStore.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace SkidSceneFlowTestSupport
{
	/** The PlayerStart the practice-course helper spawns, in centimetres. The synthetic course starts 80 m ahead of it. */
	const FVector2D PlayerStartCm(-8000.f, 0.f);

	/** Keeps a test route alive for one test: the route roots itself, and this drops the root on exit. */
	struct FRouteHandle
	{
		explicit FRouteHandle(USkidCourierRoute* InRoute) : Route(InRoute) {}
		~FRouteHandle()
		{
			if (Route)
			{
				Route->RemoveFromRoot();
			}
		}
		USkidCourierRoute* Route = nullptr;
	};

	/** A scene flow kept alive for one test. */
	struct FRootedFlow
	{
		FRootedFlow() : Flow(NewObject<USkidSceneFlow>(GetTransientPackage()))
		{
			Flow->AddToRoot();
		}
		~FRootedFlow()
		{
			Flow->RemoveFromRoot();
		}
		USkidSceneFlow* Flow = nullptr;
	};

	/** A floor, a PlayerStart behind the course start, and the game mode with no route set: a practice course. */
	ASkidPatrolGameMode* StartPracticeCourse(FSkidGameWorld& W)
	{
		W.SpawnFloor();
		W.SpawnPlayerStart(FVector(PlayerStartCm.X, PlayerStartCm.Y, 0.f));
		if (!W.Start())
		{
			return nullptr;
		}
		return W.World->GetAuthGameMode<ASkidPatrolGameMode>();
	}

	USkidInterceptRun* StartRun(ASkidPatrolGameMode* Mode, USkidCourierRoute* Route)
	{
		if (!Mode || !Mode->StartIntercept(Route))
		{
			return nullptr;
		}
		return Mode->GetInterceptRun();
	}

	ASkidPawn* PossessedSkid(const FSkidGameWorld& W)
	{
		return W.Controller ? Cast<ASkidPawn>(W.Controller->GetPawn()) : nullptr;
	}

	/** Wrecks the skid outright. The hull's own event raises into the run on the next step. */
	void DestroySkid(const FSkidGameWorld& W)
	{
		if (ASkidPawn* Skid = PossessedSkid(W))
		{
			Skid->GetHull()->ApplyDamage(1000.f);
		}
	}

	/** Twenty 8-point hits, the courier's own shot path. Its stop is raised at once and settles on the next step. */
	void StopCourier(USkidInterceptRun* Run)
	{
		ASkidCourier* Courier = Run->GetCourier();
		for (int32 Index = 0; Index < 20 && Courier; ++Index)
		{
			Courier->ReceiveShot(8.f, FVector2D(1.f, 0.f));
		}
	}

	/** Counts a flow's scene ends by phase, in the order they fired. */
	struct FEndLog
	{
		void Bind(USkidSceneFlow* Flow)
		{
			Flow->OnSceneEnded.AddLambda([this](ESkidScenePhase Phase)
				{ Ends.Add(Phase); });
		}
		int32 Count(ESkidScenePhase Phase) const
		{
			int32 Total = 0;
			for (ESkidScenePhase Ended : Ends)
			{
				Total += Ended == Phase ? 1 : 0;
			}
			return Total;
		}
		TArray<ESkidScenePhase> Ends;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidSceneFlowEmptySceneEndsSameFrame, "SkidPatrol.Game.SceneFlow.EmptySceneEndsSameFrame", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidSceneFlowEmptySceneEndsSameFrame::RunTest(const FString& Parameters)
{
	using namespace SkidSceneFlowTestSupport;
	FRootedFlow Rooted;
	USkidSceneFlow* Flow = Rooted.Flow;
	Flow->SetScenes(FName(TEXT("E1M01_pre")), FName(TEXT("E1M01_post")));
	FEndLog Log;
	Log.Bind(Flow);

	TestTrue(TEXT("an empty pre-scene begins"), Flow->BeginScene(ESkidScenePhase::Pre, 0));
	TestFalse(TEXT("the empty scene is already over when BeginScene returns"), Flow->IsActive());
	TestEqual(TEXT("it ended exactly once"), Log.Ends.Num(), 1);
	TestTrue(TEXT("it ended as the pre-scene"), Log.Count(ESkidScenePhase::Pre) == 1);
	TestFalse(TEXT("there is nothing to skip"), Flow->Skip());
	TestFalse(TEXT("there is nothing to advance"), Flow->Advance());
	TestEqual(TEXT("no further ends fired"), Log.Ends.Num(), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidSceneFlowRetrySkipsPre, "SkidPatrol.Game.SceneFlow.RetrySkipsPre", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidSceneFlowRetrySkipsPre::RunTest(const FString& Parameters)
{
	using namespace SkidSceneFlowTestSupport;
	FRootedFlow Rooted;
	USkidSceneFlow* Flow = Rooted.Flow;
	Flow->SetScenes(FName(TEXT("E1M01_pre")), FName(TEXT("E1M01_post")));
	FEndLog Log;
	Log.Bind(Flow);

	TestTrue(TEXT("the pre-scene begins"), Flow->BeginScene(ESkidScenePhase::Pre, 3));
	TestTrue(TEXT("a retry cancels it"), Flow->Cancel());
	TestEqual(TEXT("the cancel ended it once"), Log.Count(ESkidScenePhase::Pre), 1);
	TestTrue(TEXT("the pre-scene counts as seen"), Flow->HasSeenPre());
	TestFalse(TEXT("the pre-scene is not replayed on the retry"), Flow->BeginScene(ESkidScenePhase::Pre, 3));
	TestFalse(TEXT("nothing is active after the refused replay"), Flow->IsActive());

	TestTrue(TEXT("the post-scene still begins"), Flow->BeginScene(ESkidScenePhase::Post, 2));
	TestFalse(TEXT("a pre-scene is refused while a post-scene is active"), Flow->BeginScene(ESkidScenePhase::Pre, 3));
	TestTrue(TEXT("the post-scene is the active one"), Flow->GetPhase() == ESkidScenePhase::Post);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidSceneFlowRetrySkipsPreInGame, "SkidPatrol.Game.SceneFlow.RetrySkipsPreInGame", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidSceneFlowRetrySkipsPreInGame::RunTest(const FString& Parameters)
{
	using namespace SkidSceneFlowTestSupport;
	FSkidGameWorld W;
	ASkidPatrolGameMode* Mode = StartPracticeCourse(W);
	FRouteHandle Handle(SkidInterceptSimTestSupport::MakeSyntheticRoute());
	USkidInterceptRun* Run = StartRun(Mode, Handle.Route);
	if (!TestNotNull(TEXT("run starts"), Run) || !TestTrue(TEXT("the pre-scene starts"), Mode->StartMissionScenes()))
	{
		return false;
	}

	// The briefing is skipped, then the run is lost: a loss starts no post-scene and the retry must not bring the briefing back.
	TestTrue(TEXT("skip the briefing"), Mode->SkipScene());
	DestroySkid(W);
	W.Tick(2);
	TestTrue(TEXT("the run is lost"), Run->GetState() == ESkidInterceptState::FailedDestroyed);
	TestFalse(TEXT("a loss starts no scene"), Mode->IsSceneActive());

	// Past the retry lockout (results delay plus 0.3 s of real time).
	W.Tick(60);
	TestTrue(TEXT("the retry is accepted"), Mode->NotifyRetry());
	TestEqual(TEXT("the run restarted once"), Run->GetRestartCount(), 1);
	TestTrue(TEXT("the restarted run is running"), Run->GetState() == ESkidInterceptState::Running);
	TestFalse(TEXT("no scene after the retry"), Mode->IsSceneActive());
	TestFalse(TEXT("the run is not held after the retry"), Run->IsHeld());
	TestFalse(TEXT("the briefing does not replay"), Mode->StartMissionScenes());
	TestFalse(TEXT("still no scene"), Mode->IsSceneActive());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidSceneFlowSceneNamesFromMissionRow, "SkidPatrol.Game.SceneFlow.SceneNamesFromMissionRow", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidSceneFlowSceneNamesFromMissionRow::RunTest(const FString& Parameters)
{
	using namespace SkidSceneFlowTestSupport;
	FSkidGameWorld W;
	ASkidPatrolGameMode* Mode = StartPracticeCourse(W);
	FRouteHandle Handle(SkidInterceptSimTestSupport::MakeSyntheticRoute());
	USkidInterceptRun* Run = StartRun(Mode, Handle.Route);
	if (!TestNotNull(TEXT("run starts"), Run) || !TestTrue(TEXT("the mission scenes start"), Mode->StartMissionScenes()))
	{
		return false;
	}

	const USkidSceneFlow* Flow = Mode->GetSceneFlow();
	if (!TestNotNull(TEXT("the flow exists"), Flow))
	{
		return false;
	}
	TestEqual(TEXT("the pre-scene name comes from E1M01"), Flow->GetSceneName(ESkidScenePhase::Pre).ToString(), FString(TEXT("E1M01_pre")));
	TestEqual(TEXT("the post-scene name comes from E1M01"), Flow->GetSceneName(ESkidScenePhase::Post).ToString(), FString(TEXT("E1M01_post")));
	TestTrue(TEXT("the pre-scene is the active one"), Flow->GetPhase() == ESkidScenePhase::Pre);
	TestTrue(TEXT("the run is held by the pre-scene"), Run->IsHeld());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidSceneFlowLineCounts, "SkidPatrol.Game.SceneFlow.LineCounts", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidSceneFlowLineCounts::RunTest(const FString& Parameters)
{
	using namespace SkidSceneFlowTestSupport;
	FSkidGameWorld W;
	ASkidPatrolGameMode* Mode = StartPracticeCourse(W);
	FRouteHandle Handle(SkidInterceptSimTestSupport::MakeSyntheticRoute());
	USkidInterceptRun* Run = StartRun(Mode, Handle.Route);
	if (!TestNotNull(TEXT("run starts"), Run) || !TestTrue(TEXT("the mission scenes start"), Mode->StartMissionScenes()))
	{
		return false;
	}
	const USkidStoryStore* Store = Mode->GetStoryStore();
	const USkidSceneFlow* Flow = Mode->GetSceneFlow();
	if (!TestNotNull(TEXT("the store exists"), Store) || !TestNotNull(TEXT("the flow exists"), Flow))
	{
		return false;
	}

	const FName Pre = Flow->GetSceneName(ESkidScenePhase::Pre);
	const FName Post = Flow->GetSceneName(ESkidScenePhase::Post);
	TestEqual(TEXT("pre-scene has six lines, mature off"), Store->LinesForScene(Pre, false).Num(), 6);
	TestEqual(TEXT("pre-scene has six lines, mature on"), Store->LinesForScene(Pre, true).Num(), 6);
	TestEqual(TEXT("post-scene has seven lines, mature off"), Store->LinesForScene(Post, false).Num(), 7);
	TestEqual(TEXT("post-scene has eight lines, mature on"), Store->LinesForScene(Post, true).Num(), 8);

	// The panel's first line of the pre-scene, copied out of the table.
	FName Speaker;
	FText Line;
	int32 Index = -1;
	int32 Count = -1;
	TestTrue(TEXT("the active scene has a line"), Mode->GetSceneLine(Speaker, Line, Index, Count));
	TestEqual(TEXT("the first line is index zero"), Index, 0);
	TestEqual(TEXT("the line count is the pre-scene's six"), Count, 6);
	TestFalse(TEXT("the first line has no empty text"), Line.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidSceneFlowSkipPreEndsSceneAndReleasesRun, "SkidPatrol.Game.SceneFlow.SkipPreEndsSceneAndReleasesRun", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidSceneFlowSkipPreEndsSceneAndReleasesRun::RunTest(const FString& Parameters)
{
	using namespace SkidSceneFlowTestSupport;
	FSkidGameWorld W;
	ASkidPatrolGameMode* Mode = StartPracticeCourse(W);
	FRouteHandle Handle(SkidInterceptSimTestSupport::MakeSyntheticRoute());
	USkidInterceptRun* Run = StartRun(Mode, Handle.Route);
	if (!TestNotNull(TEXT("run starts"), Run) || !TestTrue(TEXT("the pre-scene starts"), Mode->StartMissionScenes()))
	{
		return false;
	}

	const double Before = Run->GetSimSeconds();
	W.Tick(60);
	TestTrue(TEXT("the held run's clock does not move under the briefing"), Run->GetSimSeconds() == Before);

	TestTrue(TEXT("skip ends the briefing"), Mode->SkipScene());
	TestFalse(TEXT("the scene is no longer active"), Mode->IsSceneActive());
	TestFalse(TEXT("the skip releases the run"), Run->IsHeld());
	TestTrue(TEXT("the pre-scene counts as seen"), Mode->GetSceneFlow()->HasSeenPre());

	W.Tick(60);
	TestTrue(TEXT("the released run advances"), Run->GetSimSeconds() > Before);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidSceneFlowSkipPostEndsSceneOnce, "SkidPatrol.Game.SceneFlow.SkipPostEndsSceneOnce", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidSceneFlowSkipPostEndsSceneOnce::RunTest(const FString& Parameters)
{
	using namespace SkidSceneFlowTestSupport;
	FSkidGameWorld W;
	ASkidPatrolGameMode* Mode = StartPracticeCourse(W);
	FRouteHandle Handle(SkidInterceptSimTestSupport::MakeSyntheticRoute());
	USkidInterceptRun* Run = StartRun(Mode, Handle.Route);
	if (!TestNotNull(TEXT("run starts"), Run) || !TestTrue(TEXT("the pre-scene starts"), Mode->StartMissionScenes()))
	{
		return false;
	}
	FEndLog Log;
	Log.Bind(Mode->GetSceneFlow());
	TestTrue(TEXT("skip the briefing"), Mode->SkipScene());

	StopCourier(Run);
	W.Tick(2);
	TestTrue(TEXT("a win starts the post-scene"), Mode->IsSceneActive());
	TestTrue(TEXT("the post-scene is the active one"), Mode->GetSceneFlow()->GetPhase() == ESkidScenePhase::Post);
	TestTrue(TEXT("the post-scene holds the run"), Run->IsHeld());

	TestTrue(TEXT("skip ends the post-scene"), Mode->SkipScene());
	TestEqual(TEXT("the post-scene ended exactly once"), Log.Count(ESkidScenePhase::Post), 1);
	TestFalse(TEXT("a second skip does nothing"), Mode->SkipScene());
	TestFalse(TEXT("an advance after the skip does nothing"), Mode->AdvanceScene());
	TestEqual(TEXT("still exactly one post end"), Log.Count(ESkidScenePhase::Post), 1);
	TestFalse(TEXT("the run is released"), Run->IsHeld());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidSceneFlowSkipWhenIdleIsNoop, "SkidPatrol.Game.SceneFlow.SkipWhenIdleIsNoop", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidSceneFlowSkipWhenIdleIsNoop::RunTest(const FString& Parameters)
{
	using namespace SkidSceneFlowTestSupport;
	FSkidGameWorld W;
	ASkidPatrolGameMode* Mode = StartPracticeCourse(W);
	FRouteHandle Handle(SkidInterceptSimTestSupport::MakeSyntheticRoute());
	USkidInterceptRun* Run = StartRun(Mode, Handle.Route);
	if (!TestNotNull(TEXT("run starts"), Run))
	{
		return false;
	}

	// Before any scene: no flow, so skip and advance both report nothing to do.
	TestFalse(TEXT("skip with no flow is a no-op"), Mode->SkipScene());
	TestFalse(TEXT("advance with no flow is a no-op"), Mode->AdvanceScene());
	TestFalse(TEXT("no scene is active"), Mode->IsSceneActive());
	TestFalse(TEXT("the run is not held"), Run->IsHeld());

	// After a scene has ended: skip and advance are still no-ops, and the run is not touched.
	TestTrue(TEXT("the pre-scene starts"), Mode->StartMissionScenes());
	TestTrue(TEXT("skip the briefing"), Mode->SkipScene());
	const double Before = Run->GetSimSeconds();
	TestFalse(TEXT("skip after the scene is a no-op"), Mode->SkipScene());
	TestFalse(TEXT("advance after the scene is a no-op"), Mode->AdvanceScene());
	TestFalse(TEXT("still no scene"), Mode->IsSceneActive());
	W.Tick(60);
	TestTrue(TEXT("the run advances normally after the no-ops"), Run->GetSimSeconds() > Before);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidSceneFlowMashInputsNeverStick, "SkidPatrol.Game.SceneFlow.MashInputsNeverStick", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidSceneFlowMashInputsNeverStick::RunTest(const FString& Parameters)
{
	using namespace SkidSceneFlowTestSupport;
	FSkidGameWorld W;
	ASkidPatrolGameMode* Mode = StartPracticeCourse(W);
	FRouteHandle Handle(SkidInterceptSimTestSupport::MakeSyntheticRoute());
	USkidInterceptRun* Run = StartRun(Mode, Handle.Route);
	ASkidPatrolPlayerController* Controller = W.Controller;
	if (!TestNotNull(TEXT("run starts"), Run) || !TestNotNull(TEXT("the controller exists"), Controller))
	{
		return false;
	}

	// Mash advance and skip through the controller, as a player would, on the briefing.
	TestTrue(TEXT("the pre-scene starts"), Mode->StartMissionScenes());
	for (int32 Press = 0; Press < 50; ++Press)
	{
		Controller->OnAdvancePressed();
		Controller->OnSkipPressed();
	}
	TestFalse(TEXT("the briefing is over after the mash"), Mode->IsSceneActive());
	TestFalse(TEXT("the run is released after the mash"), Run->IsHeld());
	TestTrue(TEXT("the briefing counts as seen"), Mode->GetSceneFlow()->HasSeenPre());

	// Win, then mash advance on the debrief: it ends on its own last line and nothing sticks.
	StopCourier(Run);
	W.Tick(2);
	TestTrue(TEXT("the win starts the debrief"), Mode->IsSceneActive());
	for (int32 Press = 0; Press < 50; ++Press)
	{
		Controller->OnAdvancePressed();
	}
	TestFalse(TEXT("the debrief is over after the mash"), Mode->IsSceneActive());
	TestFalse(TEXT("the run is released after the debrief"), Run->IsHeld());

	// The game still answers: after the lockout a press restarts the run.
	W.Tick(60);
	TestTrue(TEXT("the run still accepts a retry"), Mode->NotifyRetry());
	TestTrue(TEXT("the restarted run is running"), Run->GetState() == ESkidInterceptState::Running);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidSceneFlowFocusLost, "SkidPatrol.Game.SceneFlow.FocusLost", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidSceneFlowFocusLost::RunTest(const FString& Parameters)
{
	using namespace SkidSceneFlowTestSupport;
	FSkidGameWorld W;
	ASkidPatrolGameMode* Mode = StartPracticeCourse(W);
	FRouteHandle Handle(SkidInterceptSimTestSupport::MakeSyntheticRoute());
	USkidInterceptRun* Run = StartRun(Mode, Handle.Route);
	ASkidPatrolPlayerController* Controller = W.Controller;
	if (!TestNotNull(TEXT("run starts"), Run) || !TestNotNull(TEXT("the controller exists"), Controller))
	{
		return false;
	}
	TestTrue(TEXT("the pre-scene starts"), Mode->StartMissionScenes());

	// Alt-tabbed away: presses are ignored, so the briefing neither advances nor ends.
	Controller->SetWindowFocused(false);
	TestFalse(TEXT("the window reports unfocused"), Controller->IsWindowFocused());
	Controller->OnAdvancePressed();
	Controller->OnSkipPressed();
	TestTrue(TEXT("the briefing is still up while unfocused"), Mode->IsSceneActive());
	TestEqual(TEXT("no line advanced while unfocused"), Mode->GetSceneFlow()->GetLineIndex(), 0);
	TestTrue(TEXT("the run stays held while unfocused"), Run->IsHeld());

	// Back in focus: the same press now advances.
	Controller->SetWindowFocused(true);
	Controller->OnAdvancePressed();
	TestEqual(TEXT("the press advances once focus returns"), Mode->GetSceneFlow()->GetLineIndex(), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidSceneFlowRestartMidScene, "SkidPatrol.Game.SceneFlow.RestartMidScene", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidSceneFlowRestartMidScene::RunTest(const FString& Parameters)
{
	using namespace SkidSceneFlowTestSupport;
	FSkidGameWorld W;
	ASkidPatrolGameMode* Mode = StartPracticeCourse(W);
	FRouteHandle Handle(SkidInterceptSimTestSupport::MakeSyntheticRoute());
	USkidInterceptRun* Run = StartRun(Mode, Handle.Route);
	if (!TestNotNull(TEXT("run starts"), Run) || !TestTrue(TEXT("the pre-scene starts"), Mode->StartMissionScenes()))
	{
		return false;
	}
	TestTrue(TEXT("skip the briefing"), Mode->SkipScene());

	// Win, and the debrief is up part way through when the retry comes.
	StopCourier(Run);
	W.Tick(2);
	TestTrue(TEXT("the debrief is up"), Mode->IsSceneActive());
	TestTrue(TEXT("one line in"), Mode->AdvanceScene());
	FEndLog Log;
	Log.Bind(Mode->GetSceneFlow());

	// Past the lockout, the retry cancels the debrief and restarts the run with no briefing.
	W.Tick(60);
	TestTrue(TEXT("the retry is accepted mid-debrief"), Mode->NotifyRetry());
	TestFalse(TEXT("the debrief is gone"), Mode->IsSceneActive());
	TestEqual(TEXT("the cancel ended the debrief once"), Log.Count(ESkidScenePhase::Post), 1);
	TestFalse(TEXT("the run is released"), Run->IsHeld());
	TestTrue(TEXT("the run restarted"), Run->GetState() == ESkidInterceptState::Running);
	TestEqual(TEXT("one restart"), Run->GetRestartCount(), 1);
	TestFalse(TEXT("no briefing on the restart"), Mode->StartMissionScenes());
	TestFalse(TEXT("still no scene after the restart"), Mode->IsSceneActive());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidSceneFlowGameModeGatesRun, "SkidPatrol.Game.SceneFlow.GameModeGatesRun", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidSceneFlowGameModeGatesRun::RunTest(const FString& Parameters)
{
	using namespace SkidSceneFlowTestSupport;

	// A win: the run is held under the briefing, released by its skip, then held again under the debrief.
	{
		FSkidGameWorld W;
		ASkidPatrolGameMode* Mode = StartPracticeCourse(W);
		FRouteHandle Handle(SkidInterceptSimTestSupport::MakeSyntheticRoute());
		USkidInterceptRun* Run = StartRun(Mode, Handle.Route);
		if (!TestNotNull(TEXT("run starts"), Run) || !TestTrue(TEXT("the pre-scene starts"), Mode->StartMissionScenes()))
		{
			return false;
		}

		const double Before = Run->GetSimSeconds();
		W.Tick(60);
		TestTrue(TEXT("held: the clock does not advance"), Run->GetSimSeconds() == Before);
		TestTrue(TEXT("held: the run is still running"), Run->GetState() == ESkidInterceptState::Running);

		TestTrue(TEXT("release by skipping the briefing"), Mode->SkipScene());
		W.Tick(60);
		TestTrue(TEXT("released: the clock advances"), Run->GetSimSeconds() > Before);

		StopCourier(Run);
		W.Tick(2);
		TestTrue(TEXT("a win starts the post-scene"), Mode->IsSceneActive());
		TestTrue(TEXT("the debrief holds the run"), Run->IsHeld());
		TestTrue(TEXT("the debrief is the post-scene"), Mode->GetSceneFlow()->GetPhase() == ESkidScenePhase::Post);
		Mode->SkipScene();
		TestFalse(TEXT("the debrief releases the run"), Run->IsHeld());
	}

	// A loss: no post-scene starts and nothing is held.
	{
		FSkidGameWorld W;
		ASkidPatrolGameMode* Mode = StartPracticeCourse(W);
		FRouteHandle Handle(SkidInterceptSimTestSupport::MakeSyntheticRoute());
		USkidInterceptRun* Run = StartRun(Mode, Handle.Route);
		if (!TestNotNull(TEXT("run starts"), Run) || !TestTrue(TEXT("the pre-scene starts"), Mode->StartMissionScenes()))
		{
			return false;
		}
		TestTrue(TEXT("skip the briefing"), Mode->SkipScene());

		DestroySkid(W);
		W.Tick(2);
		TestTrue(TEXT("the run is lost"), Run->GetState() == ESkidInterceptState::FailedDestroyed);
		TestFalse(TEXT("a loss starts no scene"), Mode->IsSceneActive());
		TestTrue(TEXT("no post-scene phase is set"), Mode->GetSceneFlow()->GetPhase() == ESkidScenePhase::None);
		TestFalse(TEXT("nothing is held after a loss"), Run->IsHeld());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidSceneFlowNewRunHeldDuringScene, "SkidPatrol.Game.SceneFlow.NewRunHeldDuringScene", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidSceneFlowNewRunHeldDuringScene::RunTest(const FString& Parameters)
{
	using namespace SkidSceneFlowTestSupport;
	FSkidGameWorld W;
	ASkidPatrolGameMode* Mode = StartPracticeCourse(W);
	FRouteHandle Handle(SkidInterceptSimTestSupport::MakeSyntheticRoute());
	if (!TestNotNull(TEXT("run starts"), StartRun(Mode, Handle.Route)) || !TestTrue(TEXT("the pre-scene starts"), Mode->StartMissionScenes()))
	{
		return false;
	}
	USkidInterceptRun* Second = StartRun(Mode, Handle.Route);
	if (!TestNotNull(TEXT("a second run starts"), Second))
	{
		return false;
	}
	TestTrue(TEXT("the new run is held while the scene is active"), Second->IsHeld());
	TestTrue(TEXT("skip ends the scene"), Mode->SkipScene());
	TestFalse(TEXT("the skip releases the new run"), Second->IsHeld());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidSceneFlowScriptedInputSkipsBriefing, "SkidPatrol.Game.SceneFlow.ScriptedInputSkipsBriefing", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidSceneFlowScriptedInputSkipsBriefing::RunTest(const FString& Parameters)
{
	using namespace SkidSceneFlowTestSupport;
	FSkidGameWorld W;
	ASkidPatrolGameMode* Mode = StartPracticeCourse(W);
	FRouteHandle Handle(SkidInterceptSimTestSupport::MakeSyntheticRoute());
	USkidInterceptRun* Run = StartRun(Mode, Handle.Route);
	if (!TestNotNull(TEXT("run starts"), Run) || !TestTrue(TEXT("the pre-scene starts"), Mode->StartMissionScenes()))
	{
		return false;
	}
	TestTrue(TEXT("the briefing holds the run"), Run->IsHeld());
	W.Controller->SetScriptedInputSource([](FSkidFrameInput&)
		{ return false; });
	TestFalse(TEXT("scripting the controller ends the briefing"), Mode->IsSceneActive());
	TestFalse(TEXT("the run is released"), Run->IsHeld());
	W.Controller->ClearScriptedInputSource();
	return true;
}

#endif
