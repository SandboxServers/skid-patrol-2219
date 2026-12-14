// Skid Patrol 2219

#include "Engine/DataTable.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "SkidScenePlayer.h"
#include "SkidStoryRows.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	UDataTable* LoadStoryCsv(FAutomationTestBase& Test, UScriptStruct* RowStruct, const TCHAR* File)
	{
		FString Csv;
		const FString Path = FPaths::ProjectContentDir() / TEXT("Data/Story") / File;
		if (!Test.TestTrue(FString::Printf(TEXT("%s is readable"), File), FFileHelper::LoadFileToString(Csv, *Path)))
		{
			return nullptr;
		}
		UDataTable* Table = NewObject<UDataTable>();
		Table->RowStruct = RowStruct;
		const TArray<FString> Problems = Table->CreateTableFromCSVString(Csv);
		for (const FString& Problem : Problems)
		{
			Test.AddError(FString::Printf(TEXT("%s: %s"), File, *Problem));
		}
		return Table;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidStoryCsvImport, "SkidPatrol.Story.Csv.ImportsCleanly", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidStoryCsvImport::RunTest(const FString& Parameters)
{
	UDataTable* Factions = LoadStoryCsv(*this, FSkidFactionRow::StaticStruct(), TEXT("Factions.csv"));
	UDataTable* Characters = LoadStoryCsv(*this, FSkidCharacterRow::StaticStruct(), TEXT("Characters.csv"));
	LoadStoryCsv(*this, FSkidMissionRow::StaticStruct(), TEXT("Missions.csv"));
	LoadStoryCsv(*this, FSkidDialogueRow::StaticStruct(), TEXT("Dialogue.csv"));
	if (!Factions || !Characters)
	{
		return false;
	}
	TestNotNull(TEXT("Rhea is a character"), Characters->FindRow<FSkidCharacterRow>(TEXT("Rhea"), TEXT("test"), false));
	Characters->ForeachRow<FSkidCharacterRow>(TEXT("test"), [&](const FName& Name, const FSkidCharacterRow& Row)
		{ TestNotNull(FString::Printf(TEXT("%s's faction %s exists"), *Name.ToString(), *Row.Faction.ToString()), Factions->FindRow<FSkidFactionRow>(Row.Faction, TEXT("test"), false)); });
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidStorySceneMature, "SkidPatrol.Story.ScenePlayer.OrdersAndFiltersMature", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidStorySceneMature::RunTest(const FString& Parameters)
{
	// Synthetic rows only: real dialogue is written through /write-scene.
	UDataTable* Table = NewObject<UDataTable>();
	Table->RowStruct = FSkidDialogueRow::StaticStruct();
	const TArray<FString> Problems = Table->CreateTableFromCSVString(TEXT(
		"Name,Scene,Seq,Speaker,Line,Mood,Mature\n"
		"T3,TestScene,3,A,third,Calm,False\n"
		"T1,TestScene,1,A,first,Calm,False\n"
		"T2,TestScene,2,B,second,Angry,True\n"
		"X1,OtherScene,1,A,elsewhere,Calm,False\n"));
	TestEqual(TEXT("synthetic CSV imports"), Problems.Num(), 0);

	const TArray<const FSkidDialogueRow*> All = FSkidScenePlayer::LinesForScene(*Table, TEXT("TestScene"), true);
	if (TestEqual(TEXT("mature on: all three lines"), All.Num(), 3))
	{
		TestEqual(TEXT("ordered by Seq"), All[0]->Seq, 1);
		TestEqual(TEXT("ordered by Seq"), All[2]->Seq, 3);
	}
	const TArray<const FSkidDialogueRow*> Clean = FSkidScenePlayer::LinesForScene(*Table, TEXT("TestScene"), false);
	TestEqual(TEXT("mature off: the mature line is dropped"), Clean.Num(), 2);
	return true;
}

#endif
