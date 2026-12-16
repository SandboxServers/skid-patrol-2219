// Skid Patrol 2219

#include "Misc/AutomationTest.h"
#include "Components/StaticMeshComponent.h"
#include "EngineUtils.h"
#include "Engine/World.h"
#include "SkidCourier.h"
#include "SkidCourierRoute.h"
#include "SkidFalseSign.h"
#include "SkidGameTestWorld.h"
#include "SkidGateMarker.h"
#include "SkidInterceptRun.h"
#include "SkidInterceptTestSupport.h"
#include "SkidMovementModel.h"
#include "SkidPatrolGameMode.h"
#include "SkidWayfindingCues.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace SkidFalseSignTestSupport
{
	/** The PlayerStart the practice course spawns, in centimetres. */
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

	/** A floor, a PlayerStart behind the course start, and the game mode: a practice course with no route yet. */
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

	int32 CountFalseSigns(UWorld* World)
	{
		int32 Count = 0;
		for (TActorIterator<ASkidFalseSign> It(World); It; ++It)
		{
			++Count;
		}
		return Count;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidFalseSignFlipsOnceAtShare, "SkidPatrol.Game.FalseSign.FlipsOnceAtShare", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidFalseSignFlipsOnceAtShare::RunTest(const FString& Parameters)
{
	FSkidGameWorld W;
	ASkidFalseSign* Sign = W.World->SpawnActor<ASkidFalseSign>();
	if (!TestNotNull(TEXT("sign spawned"), Sign))
	{
		return false;
	}

	Sign->Configure(ESkidCourseBranch::ServiceLane, FTransform(FVector(30000.f, 1800.f, 0.f)), 0.55f);
	TestFalse(TEXT("a new sign has not flipped"), Sign->IsFlipped());
	TestEqual(TEXT("the decoy points the other way from the courier"), Sign->GetShownBranch(), ESkidCourseBranch::MainChannel);

	Sign->SetProgress(0.54f);
	TestFalse(TEXT("progress just under the share does not flip"), Sign->IsFlipped());
	TestEqual(TEXT("no flip is counted under the share"), Sign->GetFlipCount(), 0);

	Sign->SetProgress(0.55f);
	TestTrue(TEXT("progress at the share flips"), Sign->IsFlipped());
	TestEqual(TEXT("the flip shows the true branch"), Sign->GetShownBranch(), ESkidCourseBranch::ServiceLane);
	TestEqual(TEXT("the flip is counted once"), Sign->GetFlipCount(), 1);
	TestTrue(TEXT("the flash starts on the flip"), Sign->IsFlashing());

	Sign->SetProgress(0.9f);
	Sign->SetProgress(1.f);
	Sign->SetProgress(0.2f);
	TestEqual(TEXT("later progress never flips it again"), Sign->GetFlipCount(), 1);
	TestEqual(TEXT("it keeps the true branch"), Sign->GetShownBranch(), ESkidCourseBranch::ServiceLane);

	Sign->Tick(0.1f);
	TestTrue(TEXT("the flash is still on at 0.1 s"), Sign->IsFlashing());
	Sign->Tick(0.25f);
	TestFalse(TEXT("the flash has settled after 0.3 s"), Sign->IsFlashing());

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidFalseSignRestartRebuildsTrue, "SkidPatrol.Game.FalseSign.RestartRebuildsTrue", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidFalseSignRestartRebuildsTrue::RunTest(const FString& Parameters)
{
	using namespace SkidFalseSignTestSupport;
	FSkidGameWorld W;
	ASkidPatrolGameMode* Mode = StartPracticeCourse(W);
	FRouteHandle Handle(SkidInterceptSimTestSupport::MakeSyntheticRoute());
	USkidInterceptRun* Run = StartRun(Mode, Handle.Route);
	if (!TestNotNull(TEXT("run starts"), Run))
	{
		return false;
	}
	ASkidFalseSign* Sign = Run->GetFalseSign();
	if (!TestNotNull(TEXT("the run has a sign"), Sign))
	{
		return false;
	}
	TestEqual(TEXT("one sign on the first run"), CountFalseSigns(W.World), 1);

	Sign->SetProgress(1.f);
	TestTrue(TEXT("the sign flipped before the restart"), Sign->IsFlipped());

	Run->RequestRestart(true);
	TestEqual(TEXT("the restart ran"), Run->GetRestartCount(), 1);
	TestTrue(TEXT("the restart keeps the same sign"), Run->GetFalseSign() == Sign);
	TestFalse(TEXT("the restarted sign is unflipped"), Sign->IsFlipped());
	TestEqual(TEXT("the restarted sign has no flips counted"), Sign->GetFlipCount(), 0);
	TestEqual(TEXT("the restarted sign points the decoy way again"), Sign->GetShownBranch(), ESkidCourseBranch::MainChannel);
	TestEqual(TEXT("still one sign after the restart"), CountFalseSigns(W.World), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidFalseSignMarkerStaysTrue, "SkidPatrol.Game.FalseSign.MarkerStaysTrue", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidFalseSignMarkerStaysTrue::RunTest(const FString& Parameters)
{
	using namespace SkidFalseSignTestSupport;
	FSkidGameWorld W;
	ASkidPatrolGameMode* Mode = StartPracticeCourse(W);
	FRouteHandle Handle(SkidInterceptSimTestSupport::MakeSyntheticRoute());
	Handle.Route->MarkerTransforms = {FTransform(FVector(30000.f, 0.f, 0.f))};
	USkidInterceptRun* Run = StartRun(Mode, Handle.Route);
	if (!TestNotNull(TEXT("run starts"), Run) || !TestEqual(TEXT("one marker at the fork"), Run->GetMarkers().Num(), 1))
	{
		return false;
	}
	ASkidGateMarker* Marker = Run->GetMarkers()[0].Get();
	if (!TestNotNull(TEXT("marker spawned"), Marker) || !TestNotNull(TEXT("sign spawned"), Run->GetFalseSign()))
	{
		return false;
	}

	TestEqual(TEXT("the marker shows the courier's true branch"), Marker->GetShownBranch(), Handle.Route->CourierBranch);
	TestTrue(TEXT("the marker pulses on the pulse cue's period"), FMath::IsNearlyEqual(Marker->PulsePeriodSeconds, SkidWayfindingCues::PulseCue().PulsePeriodSeconds, 1e-6f));

	Run->GetFalseSign()->SetProgress(1.f);
	TestEqual(TEXT("the sign flip leaves the marker on the true branch"), Marker->GetShownBranch(), Handle.Route->CourierBranch);

	Run->RequestRestart(true);
	TestEqual(TEXT("after a restart the marker still shows the true branch"), Marker->GetShownBranch(), Handle.Route->CourierBranch);
	TestTrue(TEXT("the marker is the same actor after the restart"), Run->GetMarkers()[0].Get() == Marker);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidFalseSignCuesDifferInShapeAndRhythm, "SkidPatrol.Game.FalseSign.CuesDifferInShapeAndRhythm", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidFalseSignCuesDifferInShapeAndRhythm::RunTest(const FString& Parameters)
{
	const FSkidCueStyle Pulse = SkidWayfindingCues::PulseCue();
	const FSkidCueStyle Sign = SkidWayfindingCues::SignCue();
	const FSkidCueStyle Flip = SkidWayfindingCues::SignFlipCue();

	TestTrue(TEXT("the pulse and the sign differ in shape"), Pulse.Shape != Sign.Shape);
	TestTrue(TEXT("the sign and its flip differ in shape"), Sign.Shape != Flip.Shape);
	TestTrue(TEXT("the pulse and the flip differ in shape"), Pulse.Shape != Flip.Shape);

	TestTrue(TEXT("the pulse cue pulses"), Pulse.bPulses && Pulse.PulsePeriodSeconds > 0.f);
	TestFalse(TEXT("the sign holds still before its flip"), Sign.bPulses);
	TestFalse(TEXT("the flip does not pulse"), Flip.bPulses);
	TestTrue(TEXT("the flip flashes for 0.3 s"), FMath::IsNearlyEqual(Flip.FlashSeconds, 0.3f, 1e-6f));
	TestTrue(TEXT("the pulse does not flash"), Pulse.FlashSeconds == 0.f);
	TestTrue(TEXT("the sign does not flash before it flips"), Sign.FlashSeconds == 0.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidFalseSignPlacedFromRouteBinding, "SkidPatrol.Game.FalseSign.PlacedFromRouteBinding", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidFalseSignPlacedFromRouteBinding::RunTest(const FString& Parameters)
{
	using namespace SkidFalseSignTestSupport;
	FSkidGameWorld W;
	ASkidPatrolGameMode* Mode = StartPracticeCourse(W);
	FRouteHandle Handle(SkidInterceptSimTestSupport::MakeSyntheticRoute());
	USkidInterceptRun* Run = StartRun(Mode, Handle.Route);
	if (!TestNotNull(TEXT("run starts"), Run) || !TestNotNull(TEXT("sign spawned"), Run->GetFalseSign()))
	{
		return false;
	}

	const FTransform Expected = Handle.Route->GetFalseSignTransform();
	const FVector Placed = Run->GetFalseSign()->GetActorLocation();
	TestTrue(TEXT("the sign stands where the route puts it"), FVector2D::Distance(FVector2D(Placed.X, Placed.Y), FVector2D(Expected.GetLocation().X, Expected.GetLocation().Y)) < 1.f);
	TestTrue(TEXT("the sign faces the route's direction at the fork"), FMath::IsNearlyEqual(Run->GetFalseSign()->GetActorRotation().Yaw, Expected.Rotator().Yaw, 0.5f));

	const FVector2D Fork = Handle.Route->ForkCm;
	TestTrue(TEXT("the sign is the route's offset from the fork"), FMath::IsNearlyEqual(FVector2D::Distance(FVector2D(Placed.X, Placed.Y), Fork), Handle.Route->FalseSignOffsetCm, 1.f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidFalseSignCosmetic, "SkidPatrol.Game.FalseSign.Cosmetic", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidFalseSignCosmetic::RunTest(const FString& Parameters)
{
	using namespace SkidFalseSignTestSupport;
	FSkidGameWorld W;
	ASkidPatrolGameMode* Mode = StartPracticeCourse(W);
	FRouteHandle Handle(SkidInterceptSimTestSupport::MakeSyntheticRoute());
	USkidInterceptRun* Run = StartRun(Mode, Handle.Route);
	if (!TestNotNull(TEXT("run starts"), Run) || !TestNotNull(TEXT("sign spawned"), Run->GetFalseSign()))
	{
		return false;
	}
	ASkidFalseSign* Sign = Run->GetFalseSign();

	TArray<UStaticMeshComponent*> Meshes;
	Sign->GetComponents(Meshes);
	TestTrue(TEXT("the sign has mesh components"), Meshes.Num() > 0);
	for (UStaticMeshComponent* Mesh : Meshes)
	{
		TestTrue(TEXT("no sign mesh collides"), Mesh->GetCollisionEnabled() == ECollisionEnabled::NoCollision);
	}

	const float DistanceBefore = Run->GetCourier()->GetDistanceCm();
	const float ShieldBefore = Run->GetCourier()->GetModel().Damage.Shield;
	const double SecondsBefore = Run->GetSimSeconds();
	const ESkidInterceptState StateBefore = Run->GetState();

	Sign->SetProgress(1.f);
	Sign->Tick(0.1f);
	Sign->Tick(0.5f);

	TestEqual(TEXT("the flip does not move the courier"), Run->GetCourier()->GetDistanceCm(), DistanceBefore);
	TestEqual(TEXT("the flip does not change the courier's shield"), Run->GetCourier()->GetModel().Damage.Shield, ShieldBefore);
	TestTrue(TEXT("the flip does not move the run's clock"), Run->GetSimSeconds() == SecondsBefore);
	TestTrue(TEXT("the flip does not change the run's state"), Run->GetState() == StateBefore);
	TestTrue(TEXT("the courier still takes shots"), Run->GetCourier()->CanReceiveShot());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidFalseSignWarningAtBoostSpeed, "SkidPatrol.Game.FalseSign.WarningAtBoostSpeed", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidFalseSignWarningAtBoostSpeed::RunTest(const FString& Parameters)
{
	USkidCourierRoute* Route = SkidInterceptSimTestSupport::MakeSyntheticRoute();
	const FSkidMovementParams Params;
	const float BoostSpeed = Params.MaxSpeed * Params.BoostMultiplier;

	// The fork is 300 m along the synthetic course and the flip is at 55 % of the approach: 135 m of warning. At boost
	// that is 3.75 s, well over the 1.5 s the route asks for.
	const float Warning = Route->GetFalseSignWarningSecondsAt(BoostSpeed);
	TestTrue(TEXT("the flip leads the fork by at least the minimum warning at boost speed"), Warning >= Route->FalseSignMinWarningSeconds);
	TestTrue(TEXT("the warning at boost is 3.75 s on the synthetic course"), FMath::IsNearlyEqual(Warning, 3.75f, 0.01f));

	TestTrue(TEXT("a zero speed gives no warning rather than infinity"), Route->GetFalseSignWarningSecondsAt(0.f) == 0.f);

	Route->RemoveFromRoot();
	return true;
}

#endif
