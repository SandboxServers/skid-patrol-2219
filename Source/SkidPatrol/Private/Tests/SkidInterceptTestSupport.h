// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"
#include "SkidCourierRoute.h"
#include "UObject/UObjectGlobals.h"

#if WITH_DEV_AUTOMATION_TESTS

/** Shared by the intercept sim tests and the intercept run tests. */
namespace SkidInterceptSimTestSupport
{
	/** The authored E1M01 courier route. Until it exists the E1M01 check warns and skips. */
	inline constexpr const TCHAR* E1M01RouteObjectPath = TEXT("/Game/Missions/E1M01/DA_E1M01_CourierRoute.DA_E1M01_CourierRoute");
	inline constexpr const TCHAR* E1M01RoutePackagePath = TEXT("/Game/Missions/E1M01/DA_E1M01_CourierRoute");

	/**
	 * The synthetic Harborline course, in centimetres: a 1,300 m courier line along +X, a gate at the path end, the
	 * service lane and the main channel as the reference pilots fly them, and the 350 m final straight from 950 m.
	 * The main channel is about 180 m longer than the service lane. Caller must RemoveFromRoot.
	 */
	inline USkidCourierRoute* MakeSyntheticRoute()
	{
		USkidCourierRoute* Route = NewObject<USkidCourierRoute>(GetTransientPackage());
		Route->AddToRoot();
		Route->PathCm = {FVector2D(0.f, 0.f), FVector2D(130000.f, 0.f)};
		Route->GateA = FVector2D(130000.f, -5000.f);
		Route->GateB = FVector2D(130000.f, 5000.f);
		Route->ForkCm = FVector2D(30000.f, 0.f);
		Route->CourierBranch = ESkidCourseBranch::ServiceLane;
		// Service lane: the bend at the fork, then a run at 12 m off the courier line. The clean drift covers the bend and
		// the run to index 3, about 252 m, which saves about 3.5 s over the same run at cruise.
		Route->ServiceLanePlayerPathCm = {FVector2D(-8000.f, 0.f), FVector2D(30000.f, 0.f), FVector2D(34000.f, 1200.f), FVector2D(55000.f, 1200.f), FVector2D(95000.f, 1200.f), FVector2D(95000.f, 0.f)};
		// Main channel: 160 m wide, about 180 m longer than the service lane. Its pilot reaches range of the courier after
		// the straight opens, so the fork choice changes the stop time.
		Route->MainChannelPlayerPathCm = {FVector2D(-8000.f, 0.f), FVector2D(30000.f, -16000.f), FVector2D(95000.f, -16000.f), FVector2D(95000.f, 0.f)};
		Route->ServiceLaneDriftStartIndex = 1;
		Route->ServiceLaneDriftEndIndex = 3;
		Route->CruiseSpeedCmPerSec = 2000.f;
		Route->StartLeadCm = 8000.f;
		Route->FinalStraightCm = 35000.f;
		// A botched service-lane run (no drift through the bend) loses this long at the bend entry: the wall scrape and
		// speed loss the brief describes. It must land after the main channel.
		Route->BotchedStallSeconds = 8.f;
		Route->ParSeconds = 50.f;
		return Route;
	}
}

#endif
