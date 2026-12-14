// Skid Patrol 2219

#include "Misc/AutomationTest.h"
#include "SkidMissionId.h"
#include "SkidPatrolSettings.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCoreSettingsDefaults, "SkidPatrol.Core.Settings.Defaults", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCoreSettingsDefaults::RunTest(const FString& Parameters)
{
	// The shipped defaults (constructor + Config/DefaultGame.ini) are what a new player gets.
	const USkidPatrolSettings& Settings = USkidPatrolSettings::Get();
	TestFalse(TEXT("mature content is off until the player opts in"), Settings.bMatureContent);
	TestTrue(TEXT("camera tilt is between 10 and 15 degrees"), Settings.CameraTiltDegrees >= 10.f && Settings.CameraTiltDegrees <= 15.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCoreMissionIdParse, "SkidPatrol.Core.MissionId.Parse", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCoreMissionIdParse::RunTest(const FString& Parameters)
{
	FSkidMissionId Id;
	TestTrue(TEXT("E1M01 parses"), FSkidMissionId::Parse(TEXT("E1M01"), Id));
	TestEqual(TEXT("episode"), Id.Episode, 1);
	TestEqual(TEXT("index"), Id.Index, 1);
	TestEqual(TEXT("round trip"), Id.ToString(), FString(TEXT("E1M01")));
	TestTrue(TEXT("E3M15 parses"), FSkidMissionId::Parse(TEXT("E3M15"), Id));
	TestEqual(TEXT("last mission is ordinal 44"), Id.CampaignOrdinal(), 44);
	for (const TCHAR* Bad : {TEXT("E4M01"), TEXT("E1M16"), TEXT("E1M00"), TEXT("E0M01"), TEXT("E1M1"), TEXT("X1M01"), TEXT("")})
	{
		TestFalse(FString::Printf(TEXT("%s rejected"), Bad), FSkidMissionId::Parse(Bad, Id));
	}
	return true;
}

#endif
