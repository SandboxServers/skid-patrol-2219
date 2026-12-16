// Skid Patrol 2219

#include "Engine/DataTable.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "SkidScenePlayer.h"
#include "SkidStoryRows.h"
#include "SkidStoryStore.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/WeakObjectPtr.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	// Each test writes its fixture under Saved/AutomationTests/SkidStory/<Name>, rebuilt from scratch every run.
	FString FixtureDir(const TCHAR* Name)
	{
		return FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("AutomationTests"), TEXT("SkidStory"), Name);
	}

	// A complete story directory: the real Factions, Characters and Missions CSVs, plus the given dialogue text.
	// An empty DialogueCsv with bWriteDialogue false leaves Dialogue.csv out entirely.
	bool WriteFixture(FAutomationTestBase& Test, const FString& Dir, const FString& DialogueCsv, bool bWriteDialogue = true)
	{
		IFileManager& Files = IFileManager::Get();
		Files.DeleteDirectory(*Dir, false, true);
		if (!Files.MakeDirectory(*Dir, true))
		{
			Test.AddError(FString::Printf(TEXT("cannot create fixture %s"), *Dir));
			return false;
		}

		const FString RealDir = USkidStoryStore::GetDefaultStoryDirectory();
		const TCHAR* const Copied[] = {TEXT("Factions.csv"), TEXT("Characters.csv"), TEXT("Missions.csv")};
		for (const TCHAR* File : Copied)
		{
			FString Csv;
			if (!Test.TestTrue(FString::Printf(TEXT("%s is readable from the staged story"), File), FFileHelper::LoadFileToString(Csv, *FPaths::Combine(RealDir, File))))
			{
				return false;
			}
			if (!FFileHelper::SaveStringToFile(Csv, *FPaths::Combine(Dir, File)))
			{
				Test.AddError(FString::Printf(TEXT("cannot write %s"), File));
				return false;
			}
		}
		if (bWriteDialogue && !FFileHelper::SaveStringToFile(DialogueCsv, *FPaths::Combine(Dir, TEXT("Dialogue.csv"))))
		{
			Test.AddError(TEXT("cannot write Dialogue.csv"));
			return false;
		}
		return true;
	}

	TStrongObjectPtr<USkidStoryStore> NewStore()
	{
		return TStrongObjectPtr<USkidStoryStore>(NewObject<USkidStoryStore>(GetTransientPackage()));
	}

	// FPaths::MakeStandardFilename works in place and returns void; this returns the normalized copy.
	FString Standard(FString Path)
	{
		FPaths::MakeStandardFilename(Path);
		return Path;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidStoryStoreLoadsStagedTables, "SkidPatrol.Story.Store.LoadsStagedTables", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidStoryStoreLoadsStagedTables::RunTest(const FString& Parameters)
{
	TStrongObjectPtr<USkidStoryStore> Store = NewStore();
	if (!TestTrue(TEXT("the default directory loads"), Store->LoadDefault()))
	{
		AddError(Store->GetLastError());
		return false;
	}
	TestTrue(TEXT("available after a load"), Store->IsAvailable());
	TestTrue(TEXT("no error after a load"), Store->GetLastError().IsEmpty());

	const TArray<UDataTable*> Tables = {Store->GetFactions(), Store->GetCharacters(), Store->GetMissions(), Store->GetDialogue()};
	const TCHAR* const Names[] = {TEXT("Factions"), TEXT("Characters"), TEXT("Missions"), TEXT("Dialogue")};
	for (int32 I = 0; I < Tables.Num(); ++I)
	{
		if (TestNotNull(*FString::Printf(TEXT("%s table"), Names[I]), Tables[I]))
		{
			TestTrue(*FString::Printf(TEXT("%s has rows"), Names[I]), Tables[I]->GetRowNames().Num() > 0);
			// NoStoryLoaded counts tables by "/Story/" in the path; the store's tables must stay out of that count.
			TestFalse(*FString::Printf(TEXT("%s is not under /Story/"), Names[I]), Tables[I]->GetPathName().Contains(TEXT("/Story/")));
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidStoryStoreDefaultDir, "SkidPatrol.Story.Store.DefaultDirIsContentDataStory", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidStoryStoreDefaultDir::RunTest(const FString& Parameters)
{
	const FString Dir = Standard(USkidStoryStore::GetDefaultStoryDirectory());
	const FString ContentDir = Standard(FPaths::ProjectContentDir());
	TestTrue(TEXT("the default directory is inside the project content directory"), Dir.StartsWith(ContentDir));
	TestTrue(TEXT("the default directory is Data/Story under content"), Dir.EndsWith(TEXT("/Data/Story")));
	TestTrue(TEXT("Dialogue.csv is in the default directory"), IFileManager::Get().FileExists(*FPaths::Combine(Dir, TEXT("Dialogue.csv"))));

	TStrongObjectPtr<USkidStoryStore> Store = NewStore();
	TestTrue(TEXT("LoadDefault loads from the default directory"), Store->LoadDefault());
	TestEqual(TEXT("the loaded directory is the default"), Standard(Store->GetLoadedDirectory()), Dir);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidStoryStoreSurvivesGC, "SkidPatrol.Story.Store.SurvivesGarbageCollection", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidStoryStoreSurvivesGC::RunTest(const FString& Parameters)
{
	TStrongObjectPtr<USkidStoryStore> Store = NewStore();
	if (!TestTrue(TEXT("the default directory loads"), Store->LoadDefault()))
	{
		AddError(Store->GetLastError());
		return false;
	}
	TWeakObjectPtr<UDataTable> Dialogue = Store->GetDialogue();
	TWeakObjectPtr<UDataTable> Factions = Store->GetFactions();

	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS, true);

	TestTrue(TEXT("the store is still available"), Store->IsAvailable());
	TestTrue(TEXT("the dialogue table survives a full collection while the store is held"), Dialogue.IsValid());
	TestTrue(TEXT("the factions table survives a full collection while the store is held"), Factions.IsValid());
	TestEqual(TEXT("scene lines still resolve after collection"), Store->LinesForScene(TEXT("E1M01_pre"), false).Num(), 6);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidStoryStoreReload, "SkidPatrol.Story.Store.ReloadReplacesTables", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidStoryStoreReload::RunTest(const FString& Parameters)
{
	TStrongObjectPtr<USkidStoryStore> Store = NewStore();
	if (!TestTrue(TEXT("the default directory loads"), Store->LoadDefault()))
	{
		AddError(Store->GetLastError());
		return false;
	}
	UDataTable* Before = Store->GetDialogue();
	TWeakObjectPtr<UDataTable> OldDialogue = Before;

	const FString Dir = FixtureDir(TEXT("Reload"));
	const FString OneLine = TEXT("Name,Scene,Seq,Speaker,Line,Mood,Mature\nR1,ReloadScene,1,A,only line,Calm,False\n");
	if (!WriteFixture(*this, Dir, OneLine))
	{
		return false;
	}
	TestTrue(TEXT("the fixture loads"), Store->LoadFromDirectory(Dir));

	UDataTable* After = Store->GetDialogue();
	TestTrue(TEXT("reload swaps in a new dialogue table"), After != nullptr && After != Before);
	if (After)
	{
		TestEqual(TEXT("the new table has the fixture's one row"), After->GetRowNames().Num(), 1);
	}
	TestEqual(TEXT("the old scene lines are gone"), Store->LinesForScene(TEXT("E1M01_pre"), false).Num(), 0);
	TestEqual(TEXT("the new scene resolves"), Store->LinesForScene(TEXT("ReloadScene"), false).Num(), 1);
	TestEqual(TEXT("the loaded directory is the fixture"), Store->GetLoadedDirectory(), Dir);

	CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS, true);
	TestFalse(TEXT("the replaced table is collected"), OldDialogue.IsValid());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidStoryStoreMissingCsv, "SkidPatrol.Story.Store.MissingCsvReportsUnavailable", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidStoryStoreMissingCsv::RunTest(const FString& Parameters)
{
	const FString Dir = FixtureDir(TEXT("Missing"));
	if (!WriteFixture(*this, Dir, FString(), /*bWriteDialogue=*/false))
	{
		return false;
	}

	TStrongObjectPtr<USkidStoryStore> Store = NewStore();
	AddExpectedError(TEXT("Dialogue.csv"), EAutomationExpectedErrorFlags::Contains, 1);
	TestFalse(TEXT("a directory without Dialogue.csv does not load"), Store->LoadFromDirectory(Dir));
	TestFalse(TEXT("unavailable"), Store->IsAvailable());
	TestTrue(TEXT("the error names the missing file"), Store->GetLastError().Contains(TEXT("Dialogue.csv")));
	TestNull(TEXT("no dialogue table"), Store->GetDialogue());
	TestNull(TEXT("no factions table, all or nothing"), Store->GetFactions());
	TestEqual(TEXT("no scene lines when unavailable"), Store->LinesForScene(TEXT("E1M01_pre"), true).Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidStoryStoreMalformedCsv, "SkidPatrol.Story.Store.MalformedCsvReportsUnavailable", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidStoryStoreMalformedCsv::RunTest(const FString& Parameters)
{
	// A good load first, so the failed one has something to clear.
	TStrongObjectPtr<USkidStoryStore> Store = NewStore();
	if (!TestTrue(TEXT("the default directory loads"), Store->LoadDefault()))
	{
		AddError(Store->GetLastError());
		return false;
	}

	// The Mature column is missing from the header, so the importer reports it and the load must fail.
	const FString Dir = FixtureDir(TEXT("Malformed"));
	const FString NoMature = TEXT("Name,Scene,Seq,Speaker,Line,Mood\nM1,MalformedScene,1,A,line,Calm\n");
	if (!WriteFixture(*this, Dir, NoMature))
	{
		return false;
	}

	AddExpectedError(TEXT("Dialogue.csv is malformed"), EAutomationExpectedErrorFlags::Contains, 1);
	TestFalse(TEXT("a malformed Dialogue.csv does not load"), Store->LoadFromDirectory(Dir));
	TestFalse(TEXT("unavailable"), Store->IsAvailable());
	TestTrue(TEXT("the error names the malformed file"), Store->GetLastError().Contains(TEXT("Dialogue.csv")));
	TestNull(TEXT("the previous dialogue table is dropped, not kept"), Store->GetDialogue());
	TestEqual(TEXT("no scene lines when unavailable"), Store->LinesForScene(TEXT("E1M01_pre"), true).Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidStoryStoreScenes, "SkidPatrol.Story.Store.ScenesUseLinesForScene", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidStoryStoreScenes::RunTest(const FString& Parameters)
{
	TStrongObjectPtr<USkidStoryStore> Unloaded = NewStore();
	TestEqual(TEXT("an unloaded store has no lines"), Unloaded->LinesForScene(TEXT("E1M01_pre"), true).Num(), 0);

	TStrongObjectPtr<USkidStoryStore> Store = NewStore();
	if (!TestTrue(TEXT("the default directory loads"), Store->LoadDefault()))
	{
		AddError(Store->GetLastError());
		return false;
	}
	const TArray<const FSkidDialogueRow*> Forwarded = Store->LinesForScene(TEXT("E1M01_pre"), false);
	const TArray<const FSkidDialogueRow*> Direct = FSkidScenePlayer::LinesForScene(*Store->GetDialogue(), TEXT("E1M01_pre"), false);
	TestEqual(TEXT("the store forwards to FSkidScenePlayer"), Forwarded.Num(), Direct.Num());
	TestEqual(TEXT("unknown scenes are empty"), Store->LinesForScene(TEXT("NoSuchScene"), true).Num(), 0);
	return true;
}

// The E1M01 counts are the acceptance numbers: pre has 6 lines and none are mature; post has 8, of which Seq 5 is mature.

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidStoryE1M01PreMatureOff, "SkidPatrol.Story.E1M01.PreSceneMatureOffShowsClue", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidStoryE1M01PreMatureOff::RunTest(const FString& Parameters)
{
	TStrongObjectPtr<USkidStoryStore> Store = NewStore();
	if (!TestTrue(TEXT("the default directory loads"), Store->LoadDefault()))
	{
		AddError(Store->GetLastError());
		return false;
	}
	const TArray<const FSkidDialogueRow*> Lines = Store->LinesForScene(TEXT("E1M01_pre"), false);
	if (!TestEqual(TEXT("pre-scene, mature off: 6 lines"), Lines.Num(), 6))
	{
		return false;
	}
	bool bPulseClue = false;
	for (const FSkidDialogueRow* Row : Lines)
	{
		TestFalse(TEXT("no mature line shows with mature off"), Row->Mature);
		if (Row->Speaker == TEXT("Pick") && Row->Line.ToString().Contains(TEXT("pulse")))
		{
			bPulseClue = true;
		}
	}
	TestTrue(TEXT("the floodgate pulse clue is in the pre-scene"), bPulseClue);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidStoryE1M01MatureOnAddsPost005, "SkidPatrol.Story.E1M01.MatureOnAddsPost005", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidStoryE1M01MatureOnAddsPost005::RunTest(const FString& Parameters)
{
	TStrongObjectPtr<USkidStoryStore> Store = NewStore();
	if (!TestTrue(TEXT("the default directory loads"), Store->LoadDefault()))
	{
		AddError(Store->GetLastError());
		return false;
	}
	TestEqual(TEXT("post-scene, mature off: 7 lines"), Store->LinesForScene(TEXT("E1M01_post"), false).Num(), 7);

	const TArray<const FSkidDialogueRow*> On = Store->LinesForScene(TEXT("E1M01_post"), true);
	if (!TestEqual(TEXT("post-scene, mature on: 8 lines"), On.Num(), 8))
	{
		return false;
	}
	for (int32 I = 0; I < On.Num(); ++I)
	{
		TestEqual(TEXT("post-scene lines stay in Seq order"), On[I]->Seq, I + 1);
	}
	TestTrue(TEXT("the mature line E1M01_post_005 is the fifth line"), On[4]->Mature && On[4]->Seq == 5 && On[4]->Speaker == TEXT("Rhea"));
	return true;
}

#endif
