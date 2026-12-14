// Skid Patrol 2219

#include "Misc/AutomationTest.h"
#include "SkidMissionScore.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidMissionGrades, "SkidPatrol.Missions.Score.Grades", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidMissionGrades::RunTest(const FString& Parameters)
{
	FSkidMissionResult Perfect;
	Perfect.ObjectivesTotal = 3;
	Perfect.ObjectivesComplete = 3;
	Perfect.bPrimaryComplete = true;
	Perfect.Seconds = 200.f;
	TestEqual(TEXT("flawless run scores 1000"), FSkidMissionScore::Points(Perfect), 1000);
	TestEqual(TEXT("flawless run is S"), FSkidMissionScore::Grade(Perfect), ESkidMissionGrade::S);

	FSkidMissionResult Messy = Perfect;
	Messy.ObjectivesComplete = 1;
	Messy.HullLost = 0.8f;
	Messy.CiviliansLost = 2;
	TestTrue(TEXT("a messy run grades below B"), FSkidMissionScore::Grade(Messy) > ESkidMissionGrade::B);

	FSkidMissionResult Failed = Perfect;
	Failed.bPrimaryComplete = false;
	TestEqual(TEXT("failing the primary objective fails the mission"), FSkidMissionScore::Grade(Failed), ESkidMissionGrade::Failed);
	TestEqual(TEXT("and scores nothing"), FSkidMissionScore::Points(Failed), 0);
	return true;
}

#endif
