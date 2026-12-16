// Skid Patrol 2219

#include "Misc/AutomationTest.h"
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/OutputDeviceRedirector.h"
#include "Misc/Paths.h"
#include "Playtest/SkidPlaytestRecord.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace SkidPlaytestTest
{
	FString MakeScratchRoot(const TCHAR* Name)
	{
		return FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("AutomationTests"), TEXT("PlaytestRecord"), FString::Printf(TEXT("%s-%s"), Name, *FGuid::NewGuid().ToString(EGuidFormats::Digits)));
	}

	void RemoveTree(const FString& Root)
	{
		FPlatformFileManager::Get().GetPlatformFile().DeleteDirectoryRecursively(*Root);
	}

	FSkidPlaytestRecord SampleRecord()
	{
		FSkidPlaytestRecord Record;
		Record.Mission = TEXT("E1M01");
		Record.Outcome = ESkidPlaytestOutcome::Lost;
		Record.Cause = ESkidPlaytestCause::GateCrossed;
		Record.Route = ESkidPlaytestRoute::Main;
		Record.Retries = 2;
		Record.TimeSeconds = 74.5049;
		Record.bPreSkipped = true;
		Record.bPostSkipped = false;
		Record.Scheme = ESkidPlaytestScheme::Modern;
		Record.SchemeSwitches = 3;
		return Record;
	}

	bool ReadRecord(const FString& Path, FSkidPlaytestRecord& OutRecord)
	{
		FString Text;
		return FFileHelper::LoadFileToString(Text, *Path) && FSkidPlaytestJson::FromJson(Text, OutRecord);
	}

	/** Counts LogSkidPlaytest warnings while it is registered on GLog. */
	class FSkidPlaytestWarningCapture : public FOutputDevice
	{
	public:
		int32 Warnings = 0;

		virtual void Serialize(const TCHAR* V, ELogVerbosity::Type Verbosity, const FName& Category) override
		{
			if (Category == FName(TEXT("LogSkidPlaytest")) && Verbosity == ELogVerbosity::Warning)
			{
				++Warnings;
			}
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidPlaytestJsonKeysAndSchema, "SkidPatrol.Core.Playtest.JsonKeysAndSchema", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidPlaytestJsonKeysAndSchema::RunTest(const FString& Parameters)
{
	const FString Json = FSkidPlaytestJson::ToJson(SkidPlaytestTest::SampleRecord());
	TSharedPtr<FJsonObject> Root;
	TestTrue(TEXT("json parses"), FJsonSerializer::Deserialize(TJsonReaderFactory<TCHAR>::Create(Json), Root) && Root.IsValid());
	if (!Root.IsValid())
	{
		return false;
	}

	TestEqual(TEXT("exactly eleven keys"), Root->Values.Num(), 11);
	for (const TCHAR* Key : {TEXT("schema"), TEXT("mission"), TEXT("outcome"), TEXT("cause"), TEXT("route"), TEXT("retries"), TEXT("time_seconds"), TEXT("pre_skipped"), TEXT("post_skipped"), TEXT("scheme"), TEXT("scheme_switches")})
	{
		TestTrue(FString::Printf(TEXT("key %s present"), Key), Root->HasField(Key));
	}
	TestEqual(TEXT("schema is 2"), static_cast<int32>(Root->GetNumberField(TEXT("schema"))), 2);
	TestEqual(TEXT("scheme is modern"), Root->GetStringField(TEXT("scheme")), FString(TEXT("modern")));
	TestEqual(TEXT("scheme switches written"), static_cast<int32>(Root->GetNumberField(TEXT("scheme_switches"))), 3);
	TestTrue(TEXT("pre_skipped is a boolean true"), Root->GetBoolField(TEXT("pre_skipped")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidPlaytestEnumSpellings, "SkidPatrol.Core.Playtest.EnumSpellings", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidPlaytestEnumSpellings::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("won"), FSkidPlaytestJson::OutcomeName(ESkidPlaytestOutcome::Won), FString(TEXT("won")));
	TestEqual(TEXT("lost"), FSkidPlaytestJson::OutcomeName(ESkidPlaytestOutcome::Lost), FString(TEXT("lost")));
	TestEqual(TEXT("abandoned"), FSkidPlaytestJson::OutcomeName(ESkidPlaytestOutcome::Abandoned), FString(TEXT("abandoned")));
	TestEqual(TEXT("player_destroyed"), FSkidPlaytestJson::CauseName(ESkidPlaytestCause::PlayerDestroyed), FString(TEXT("player_destroyed")));
	TestEqual(TEXT("gate_crossed"), FSkidPlaytestJson::CauseName(ESkidPlaytestCause::GateCrossed), FString(TEXT("gate_crossed")));
	TestEqual(TEXT("time_out"), FSkidPlaytestJson::CauseName(ESkidPlaytestCause::TimeOut), FString(TEXT("time_out")));
	TestEqual(TEXT("route main"), FSkidPlaytestJson::RouteName(ESkidPlaytestRoute::Main), FString(TEXT("main")));
	TestEqual(TEXT("route service"), FSkidPlaytestJson::RouteName(ESkidPlaytestRoute::Service), FString(TEXT("service")));

	ESkidPlaytestCause Cause = ESkidPlaytestCause::None;
	TestTrue(TEXT("time_out parses"), FSkidPlaytestJson::ParseCause(TEXT("time_out"), Cause));
	TestEqual(TEXT("time_out round trips"), Cause, ESkidPlaytestCause::TimeOut);
	TestFalse(TEXT("hyphenated cause is not a spelling"), FSkidPlaytestJson::ParseCause(TEXT("gate-crossed"), Cause));
	ESkidPlaytestOutcome Outcome = ESkidPlaytestOutcome::Won;
	TestFalse(TEXT("unknown outcome rejected"), FSkidPlaytestJson::ParseOutcome(TEXT("draw"), Outcome));
	ESkidPlaytestRoute Route = ESkidPlaytestRoute::Unknown;
	TestFalse(TEXT("unknown route rejected"), FSkidPlaytestJson::ParseRoute(TEXT("Main"), Route));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidPlaytestTimeRoundsToHundredths, "SkidPatrol.Core.Playtest.TimeRoundsToHundredths", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidPlaytestTimeRoundsToHundredths::RunTest(const FString& Parameters)
{
	TestTrue(TEXT("74.5049 rounds to 74.50"), FMath::IsNearlyEqual(FSkidPlaytestJson::RoundTime(74.5049), 74.50, 1e-9));
	TestTrue(TEXT("74.996 rounds to 75.00"), FMath::IsNearlyEqual(FSkidPlaytestJson::RoundTime(74.996), 75.00, 1e-9));

	FSkidPlaytestRecord Parsed;
	const FString Json = FSkidPlaytestJson::ToJson(SkidPlaytestTest::SampleRecord());
	TestTrue(TEXT("written time is the rounded value"), FSkidPlaytestJson::FromJson(Json, Parsed));
	TestTrue(TEXT("time is 74.50 in the file"), FMath::IsNearlyEqual(Parsed.TimeSeconds, 74.50, 1e-9));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidPlaytestRoundTrip, "SkidPatrol.Core.Playtest.RoundTrip", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidPlaytestRoundTrip::RunTest(const FString& Parameters)
{
	const FSkidPlaytestRecord Original = SkidPlaytestTest::SampleRecord();
	FSkidPlaytestRecord Back;
	TestTrue(TEXT("reads back"), FSkidPlaytestJson::FromJson(FSkidPlaytestJson::ToJson(Original), Back));
	TestTrue(TEXT("same record, time compared at 0.01"), Back == Original);
	TestEqual(TEXT("retries kept"), Back.Retries, 2);
	TestEqual(TEXT("mission kept"), Back.Mission, FString(TEXT("E1M01")));
	TestTrue(TEXT("pre_skipped kept"), Back.bPreSkipped);
	TestFalse(TEXT("post_skipped kept"), Back.bPostSkipped);
	TestEqual(TEXT("scheme kept"), Back.Scheme, ESkidPlaytestScheme::Modern);
	TestEqual(TEXT("scheme switches kept"), Back.SchemeSwitches, 3);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidPlaytestRejectsBadJson, "SkidPatrol.Core.Playtest.RejectsBadJson", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidPlaytestRejectsBadJson::RunTest(const FString& Parameters)
{
	FSkidPlaytestRecord Out;
	const TCHAR* const Tail = TEXT(",\"pre_skipped\":false,\"post_skipped\":true,\"scheme\":\"classic\",\"scheme_switches\":1,\"time_seconds\":61.2}");
	TestTrue(TEXT("a complete schema 2 record is accepted"), FSkidPlaytestJson::FromJson(FString(TEXT("{\"schema\":2,\"mission\":\"E1M01\",\"outcome\":\"won\",\"cause\":\"none\",\"route\":\"service\",\"retries\":0")) + Tail, Out));
	TestFalse(TEXT("schema 1 rejected"), FSkidPlaytestJson::FromJson(FString(TEXT("{\"schema\":1,\"mission\":\"E1M01\",\"outcome\":\"won\",\"cause\":\"none\",\"route\":\"service\",\"retries\":0")) + Tail, Out));
	TestFalse(TEXT("schema 3 rejected"), FSkidPlaytestJson::FromJson(FString(TEXT("{\"schema\":3,\"mission\":\"E1M01\",\"outcome\":\"won\",\"cause\":\"none\",\"route\":\"service\",\"retries\":0")) + Tail, Out));
	TestFalse(TEXT("missing schema rejected"), FSkidPlaytestJson::FromJson(FString(TEXT("{\"mission\":\"E1M01\",\"outcome\":\"won\",\"cause\":\"none\",\"route\":\"service\",\"retries\":0")) + Tail, Out));
	TestFalse(TEXT("missing mission rejected"), FSkidPlaytestJson::FromJson(FString(TEXT("{\"schema\":2,\"outcome\":\"won\",\"cause\":\"none\",\"route\":\"service\",\"retries\":0")) + Tail, Out));
	TestFalse(TEXT("missing post_skipped rejected"), FSkidPlaytestJson::FromJson(TEXT("{\"schema\":2,\"mission\":\"E1M01\",\"outcome\":\"won\",\"cause\":\"none\",\"route\":\"service\",\"retries\":0,\"pre_skipped\":false,\"scheme\":\"classic\",\"scheme_switches\":0,\"time_seconds\":61.2}"), Out));
	TestFalse(TEXT("unknown scheme rejected"), FSkidPlaytestJson::FromJson(FString(TEXT("{\"schema\":2,\"mission\":\"E1M01\",\"outcome\":\"won\",\"cause\":\"none\",\"route\":\"service\",\"retries\":0,\"pre_skipped\":false,\"post_skipped\":false,\"scheme\":\"Modern\",\"scheme_switches\":0,\"time_seconds\":61.2}")), Out));
	TestFalse(TEXT("unknown outcome rejected"), FSkidPlaytestJson::FromJson(FString(TEXT("{\"schema\":2,\"mission\":\"E1M01\",\"outcome\":\"draw\",\"cause\":\"none\",\"route\":\"service\",\"retries\":0")) + Tail, Out));
	TestFalse(TEXT("not JSON rejected"), FSkidPlaytestJson::FromJson(TEXT("run summary"), Out));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidPlaytestWriteCreatesFolder, "SkidPatrol.Core.Playtest.WriteCreatesFolder", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidPlaytestWriteCreatesFolder::RunTest(const FString& Parameters)
{
	const FString Root = SkidPlaytestTest::MakeScratchRoot(TEXT("CreatesFolder"));
	const FString Folder = FPaths::Combine(Root, TEXT("a"), TEXT("b"));

	FString Path;
	TestTrue(TEXT("write into a folder that does not exist yet"), FSkidPlaytestWriter::Write(Folder, TEXT("run-E1M01"), SkidPlaytestTest::SampleRecord(), TEXT(""), Path));
	TestEqual(TEXT("path is folder/run-E1M01.json"), Path, FPaths::Combine(Folder, TEXT("run-E1M01.json")));
	TestTrue(TEXT("file exists"), FPlatformFileManager::Get().GetPlatformFile().FileExists(*Path));

	FSkidPlaytestRecord Read;
	TestTrue(TEXT("file reads back as a record"), SkidPlaytestTest::ReadRecord(Path, Read));
	SkidPlaytestTest::RemoveTree(Root);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidPlaytestWriteSuffixesOnClash, "SkidPatrol.Core.Playtest.WriteSuffixesOnClash", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidPlaytestWriteSuffixesOnClash::RunTest(const FString& Parameters)
{
	const FString Root = SkidPlaytestTest::MakeScratchRoot(TEXT("Clash"));
	const FString Foreign = FPaths::Combine(Root, TEXT("run-E1M01.json"));
	TestTrue(TEXT("foreign file created"), FFileHelper::SaveStringToFile(TEXT("not ours"), *Foreign));

	FString First, Second;
	TestTrue(TEXT("first write succeeds"), FSkidPlaytestWriter::Write(Root, TEXT("run-E1M01"), SkidPlaytestTest::SampleRecord(), TEXT(""), First));
	TestEqual(TEXT("first write takes the suffix"), First, FPaths::Combine(Root, TEXT("run-E1M01-2.json")));
	TestTrue(TEXT("second write succeeds"), FSkidPlaytestWriter::Write(Root, TEXT("run-E1M01"), SkidPlaytestTest::SampleRecord(), TEXT(""), Second));
	TestEqual(TEXT("second write takes the next suffix"), Second, FPaths::Combine(Root, TEXT("run-E1M01-3.json")));

	FString ForeignText;
	TestTrue(TEXT("foreign file still readable"), FFileHelper::LoadFileToString(ForeignText, *Foreign));
	TestEqual(TEXT("foreign file untouched"), ForeignText, FString(TEXT("not ours")));
	SkidPlaytestTest::RemoveTree(Root);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidPlaytestWriteReplacesOwnPath, "SkidPatrol.Core.Playtest.WriteReplacesOwnPath", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidPlaytestWriteReplacesOwnPath::RunTest(const FString& Parameters)
{
	const FString Root = SkidPlaytestTest::MakeScratchRoot(TEXT("OwnPath"));
	FSkidPlaytestRecord Record = SkidPlaytestTest::SampleRecord();

	FString First;
	TestTrue(TEXT("first write succeeds"), FSkidPlaytestWriter::Write(Root, TEXT("run-E1M01"), Record, TEXT(""), First));

	Record.Retries = 3;
	FString Second;
	TestTrue(TEXT("rewrite of the same attempt succeeds"), FSkidPlaytestWriter::Write(Root, TEXT("run-E1M01"), Record, First, Second));
	TestEqual(TEXT("same path, no suffix"), Second, First);
	TestFalse(TEXT("no suffixed copy was made"), FPlatformFileManager::Get().GetPlatformFile().FileExists(*FPaths::Combine(Root, TEXT("run-E1M01-2.json"))));

	FSkidPlaytestRecord Read;
	TestTrue(TEXT("replaced file reads back"), SkidPlaytestTest::ReadRecord(Second, Read));
	TestEqual(TEXT("replaced content is the new record"), Read.Retries, 3);
	SkidPlaytestTest::RemoveTree(Root);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidPlaytestWriteLeavesNoTmp, "SkidPatrol.Core.Playtest.WriteLeavesNoTmp", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidPlaytestWriteLeavesNoTmp::RunTest(const FString& Parameters)
{
	const FString Root = SkidPlaytestTest::MakeScratchRoot(TEXT("NoTmp"));
	FString Path;
	TestTrue(TEXT("write succeeds"), FSkidPlaytestWriter::Write(Root, TEXT("run-E1M01"), SkidPlaytestTest::SampleRecord(), TEXT(""), Path));

	// A stem with a separator is refused before anything is written.
	FString Refused;
	TestFalse(TEXT("stem with a separator refused"), FSkidPlaytestWriter::Write(Root, TEXT("../escape"), SkidPlaytestTest::SampleRecord(), TEXT(""), Refused));

	TArray<FString> Tmp;
	IFileManager::Get().FindFiles(Tmp, *FPaths::Combine(Root, TEXT("*.tmp")), true, false);
	TestEqual(TEXT("no .tmp left behind"), Tmp.Num(), 0);
	SkidPlaytestTest::RemoveTree(Root);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidPlaytestInvalidFolderWarns, "SkidPatrol.Core.Playtest.InvalidFolderWarns", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidPlaytestInvalidFolderWarns::RunTest(const FString& Parameters)
{
	const FString Root = SkidPlaytestTest::MakeScratchRoot(TEXT("InvalidFolder"));
	const FString Blocker = FPaths::Combine(Root, TEXT("blocker.txt"));
	TestTrue(TEXT("blocker file created"), FFileHelper::SaveStringToFile(TEXT("a file, not a folder"), *Blocker));

	// A folder path that runs through a file cannot be created.
	const FString InvalidFolder = FPaths::Combine(Blocker, TEXT("sub"));
	SkidPlaytestTest::FSkidPlaytestWarningCapture Capture;
	GLog->AddOutputDevice(&Capture);

	FString Path;
	const bool bWritten = FSkidPlaytestWriter::Write(InvalidFolder, TEXT("run-E1M01"), SkidPlaytestTest::SampleRecord(), TEXT(""), Path);
	const bool bEmptyFolderWritten = FSkidPlaytestWriter::Write(TEXT(""), TEXT("run-E1M01"), SkidPlaytestTest::SampleRecord(), TEXT(""), Path);

	GLog->RemoveOutputDevice(&Capture);

	TestFalse(TEXT("invalid folder returns false"), bWritten);
	TestFalse(TEXT("empty folder returns false"), bEmptyFolderWritten);
	TestTrue(TEXT("LogSkidPlaytest warned"), Capture.Warnings >= 1);
	TestTrue(TEXT("no output path set on failure"), Path.IsEmpty());
	SkidPlaytestTest::RemoveTree(Root);
	return true;
}

#endif
