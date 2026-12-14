// Skid Patrol 2219

#include "Misc/AutomationTest.h"
#include "SkidThreatScoring.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidThreatPick, "SkidPatrol.AI.Threat.PickTarget", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidThreatPick::RunTest(const FString& Parameters)
{
	const FSkidThreatWeights W;
	FSkidTargetCandidate Near{500.f, 0.f, false, true};
	FSkidTargetCandidate Far{5000.f, 0.f, false, true};
	FSkidTargetCandidate Player{2500.f, 0.3f, true, true};
	FSkidTargetCandidate Hidden{100.f, 1.f, true, false};
	FSkidTargetCandidate OutOfRange{9000.f, 1.f, true, true};

	TestEqual(TEXT("nearer wins when nothing else differs"), FSkidThreatScoring::PickTarget({Far, Near}, W), 1);
	TestEqual(TEXT("an active player beats a closer idle unit"), FSkidThreatScoring::PickTarget({Near, Player}, W), 1);
	TestEqual(TEXT("unseen and out-of-range targets are ignored"), FSkidThreatScoring::PickTarget({Hidden, OutOfRange}, W), INDEX_NONE);
	TestEqual(TEXT("empty list"), FSkidThreatScoring::PickTarget({}, W), INDEX_NONE);
	return true;
}

#endif
