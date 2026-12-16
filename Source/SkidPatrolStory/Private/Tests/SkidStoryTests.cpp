// Skid Patrol 2219

#include "Engine/DataTable.h"
#include "Misc/AutomationTest.h"
#include "SkidScenePlayer.h"
#include "SkidStoryRows.h"
#include "SkidStoryStore.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidStoryCsvImport, "SkidPatrol.Story.Csv.ImportsCleanly", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidStoryCsvImport::RunTest(const FString& Parameters)
{
	TStrongObjectPtr<USkidStoryStore> Store(NewObject<USkidStoryStore>(GetTransientPackage()));
	if (!TestTrue(TEXT("the staged story loads"), Store->LoadDefault()))
	{
		AddError(Store->GetLastError());
		return false;
	}
	UDataTable* Factions = Store->GetFactions();
	UDataTable* Characters = Store->GetCharacters();
	if (!TestNotNull(TEXT("factions table"), Factions) || !TestNotNull(TEXT("characters table"), Characters))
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
