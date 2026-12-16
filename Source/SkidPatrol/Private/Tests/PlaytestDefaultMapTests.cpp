// Skid Patrol 2219

#include "Misc/AutomationTest.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/PackageName.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace SkidPatrolPlaytestMapTest
{
	static const TCHAR* GameMapsSection = TEXT("/Script/EngineSettings.GameMapsSettings");
	static const TCHAR* PackagingSection = TEXT("/Script/UnrealEd.ProjectPackagingSettings");
	static const TCHAR* EditorMapPackage = TEXT("/Game/Maps/L_Harborline_Course");
	static const TCHAR* PackagedMapPackage = TEXT("/Game/Maps/L_E1M01");
	static const TCHAR* RoutePackage = TEXT("/Game/Missions/E1M01/DA_E1M01_CourierRoute");

	/** Package part of an object path: /Game/Maps/L_E1M01.L_E1M01 becomes /Game/Maps/L_E1M01. */
	static FString PackageOf(const FString& ObjectPath)
	{
		int32 DotIndex = INDEX_NONE;
		return ObjectPath.FindLastChar(TEXT('.'), DotIndex) ? ObjectPath.Left(DotIndex) : ObjectPath;
	}

	/** Full path of a file under Config/, empty when it does not exist. */
	static FString ProjectConfigPath(const TCHAR* RelativePath)
	{
		const FString Path = FPaths::Combine(FPaths::ProjectConfigDir(), RelativePath);
		return FPaths::FileExists(Path) ? Path : FString();
	}

	/**
	 * Values of "+Key=" lines inside one section, as written in the file. The engine's config parser keeps the '+' in the
	 * key name, so GetArray cannot see appended entries; the file text is read directly instead.
	 */
	static TArray<FString> AppendedValues(const FString& Path, const TCHAR* Section, const TCHAR* Key)
	{
		TArray<FString> Lines;
		TArray<FString> Values;
		if (!FFileHelper::LoadFileToStringArray(Lines, *Path))
		{
			return Values;
		}
		const FString Header = FString::Printf(TEXT("[%s]"), Section);
		const FString Prefix = FString::Printf(TEXT("+%s="), Key);
		bool bInSection = false;
		for (const FString& Raw : Lines)
		{
			const FString Line = Raw.TrimStartAndEnd();
			if (Line.StartsWith(TEXT("[")))
			{
				bInSection = Line.Equals(Header, ESearchCase::CaseSensitive);
			}
			else if (bInSection && Line.StartsWith(Prefix))
			{
				Values.Add(Line.Mid(Prefix.Len()));
			}
		}
		return Values;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidPlaytestDefaultMapLayering, "SkidPatrol.Game.Playtest.DefaultMapLayering", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidPlaytestDefaultMapLayering::RunTest(const FString& Parameters)
{
	using namespace SkidPatrolPlaytestMapTest;

	// The editor opens the Harborline course: EditorStartupMap lives in the base engine config.
	const FString EnginePath = ProjectConfigPath(TEXT("DefaultEngine.ini"));
	if (TestTrue(TEXT("Config/DefaultEngine.ini is present"), !EnginePath.IsEmpty()))
	{
		FConfigFile EngineConfig;
		EngineConfig.Read(EnginePath);
		FString EditorStartup;
		if (TestTrue(TEXT("DefaultEngine.ini sets EditorStartupMap"), EngineConfig.GetString(GameMapsSection, TEXT("EditorStartupMap"), EditorStartup)))
		{
			TestEqual(TEXT("The editor opens the Harborline course"), PackageOf(EditorStartup), FString(EditorMapPackage));
		}
	}

	// The packaged exe boots into E1M01: the Windows override holds the packaged GameDefaultMap.
	const FString WindowsPath = ProjectConfigPath(TEXT("Windows/WindowsEngine.ini"));
	if (TestTrue(TEXT("Config/Windows/WindowsEngine.ini is present"), !WindowsPath.IsEmpty()))
	{
		FConfigFile WindowsConfig;
		WindowsConfig.Read(WindowsPath);
		FString PackagedDefault;
		if (TestTrue(TEXT("WindowsEngine.ini sets GameDefaultMap"), WindowsConfig.GetString(GameMapsSection, TEXT("GameDefaultMap"), PackagedDefault)))
		{
			TestEqual(TEXT("The packaged build boots into E1M01"), PackageOf(PackagedDefault), FString(PackagedMapPackage));
		}
	}

	// Both maps are cooked into the package, so the packaged build can reach the Harborline course too.
	const FString GamePath = ProjectConfigPath(TEXT("DefaultGame.ini"));
	if (TestTrue(TEXT("Config/DefaultGame.ini is present"), !GamePath.IsEmpty()))
	{
		const TArray<FString> MapsToCook = AppendedValues(GamePath, PackagingSection, TEXT("MapsToCook"));
		const auto Cooks = [&MapsToCook](const TCHAR* Package)
		{
			const FString Entry = FString::Printf(TEXT("(FilePath=\"%s\")"), Package);
			return MapsToCook.ContainsByPredicate([&Entry](const FString& Value)
				{ return Value == Entry; });
		};
		TestTrue(TEXT("MapsToCook lists L_E1M01"), Cooks(PackagedMapPackage));
		TestTrue(TEXT("MapsToCook lists L_Harborline_Course"), Cooks(EditorMapPackage));
	}

	// The packaged build needs the map and the route it reads. Both come from Lore; a checkout without them fails here.
	TestTrue(TEXT("Map L_E1M01 exists"), FPackageName::DoesPackageExist(FString(PackagedMapPackage)));
	TestTrue(TEXT("Route DA_E1M01_CourierRoute exists"), FPackageName::DoesPackageExist(FString(RoutePackage)));
	TestTrue(TEXT("Map L_Harborline_Course exists"), FPackageName::DoesPackageExist(FString(EditorMapPackage)));

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
