// Skid Patrol 2219

#include "Playtest/SkidPlaytestRecord.h"

#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

DEFINE_LOG_CATEGORY(LogSkidPlaytest);

namespace SkidPlaytestJsonKeys
{
	const TCHAR* const Schema = TEXT("schema");
	const TCHAR* const Mission = TEXT("mission");
	const TCHAR* const Outcome = TEXT("outcome");
	const TCHAR* const Cause = TEXT("cause");
	const TCHAR* const Route = TEXT("route");
	const TCHAR* const Retries = TEXT("retries");
	const TCHAR* const TimeSeconds = TEXT("time_seconds");
	const TCHAR* const PreSkipped = TEXT("pre_skipped");
	const TCHAR* const PostSkipped = TEXT("post_skipped");
	const TCHAR* const Scheme = TEXT("scheme");
	const TCHAR* const SchemeSwitches = TEXT("scheme_switches");
}

namespace
{
	// Keys in sorted order, so the bytes do not depend on insertion order.
	const TCHAR* const RecordKeys[] = {
		SkidPlaytestJsonKeys::Cause,
		SkidPlaytestJsonKeys::Mission,
		SkidPlaytestJsonKeys::Outcome,
		SkidPlaytestJsonKeys::PostSkipped,
		SkidPlaytestJsonKeys::PreSkipped,
		SkidPlaytestJsonKeys::Retries,
		SkidPlaytestJsonKeys::Route,
		SkidPlaytestJsonKeys::Schema,
		SkidPlaytestJsonKeys::Scheme,
		SkidPlaytestJsonKeys::SchemeSwitches,
		SkidPlaytestJsonKeys::TimeSeconds,
	};

	/** A file stem is a bare name: no separators, no drive colon, no "..". */
	bool IsBareStem(const FString& Stem)
	{
		if (Stem.IsEmpty() || Stem.Contains(TEXT("/")) || Stem.Contains(TEXT("\\")) || Stem.Contains(TEXT(":")) || Stem.Contains(TEXT("..")))
		{
			return false;
		}
		return true;
	}

	bool IsSameFile(const FString& A, const FString& B)
	{
		if (A.IsEmpty() || B.IsEmpty())
		{
			return false;
		}
		return FPaths::ConvertRelativePathToFull(A) == FPaths::ConvertRelativePathToFull(B);
	}
}

bool FSkidPlaytestRecord::operator==(const FSkidPlaytestRecord& Other) const
{
	return Mission == Other.Mission && Outcome == Other.Outcome && Cause == Other.Cause && Route == Other.Route && Retries == Other.Retries && bPreSkipped == Other.bPreSkipped && bPostSkipped == Other.bPostSkipped && Scheme == Other.Scheme && SchemeSwitches == Other.SchemeSwitches && FMath::IsNearlyEqual(FSkidPlaytestJson::RoundTime(TimeSeconds), FSkidPlaytestJson::RoundTime(Other.TimeSeconds), 1e-9);
}

double FSkidPlaytestJson::RoundTime(double Seconds)
{
	return FMath::RoundToDouble(Seconds * 100.0) / 100.0;
}

FString FSkidPlaytestJson::OutcomeName(ESkidPlaytestOutcome Outcome)
{
	switch (Outcome)
	{
		case ESkidPlaytestOutcome::Won:
			return TEXT("won");
		case ESkidPlaytestOutcome::Lost:
			return TEXT("lost");
		case ESkidPlaytestOutcome::Abandoned:
			return TEXT("abandoned");
	}
	return TEXT("abandoned");
}

FString FSkidPlaytestJson::CauseName(ESkidPlaytestCause Cause)
{
	switch (Cause)
	{
		case ESkidPlaytestCause::None:
			return TEXT("none");
		case ESkidPlaytestCause::PlayerDestroyed:
			return TEXT("player_destroyed");
		case ESkidPlaytestCause::GateCrossed:
			return TEXT("gate_crossed");
		case ESkidPlaytestCause::TimeOut:
			return TEXT("time_out");
		case ESkidPlaytestCause::Quit:
			return TEXT("quit");
	}
	return TEXT("none");
}

FString FSkidPlaytestJson::RouteName(ESkidPlaytestRoute Route)
{
	switch (Route)
	{
		case ESkidPlaytestRoute::Unknown:
			return TEXT("unknown");
		case ESkidPlaytestRoute::Main:
			return TEXT("main");
		case ESkidPlaytestRoute::Service:
			return TEXT("service");
	}
	return TEXT("unknown");
}

FString FSkidPlaytestJson::SchemeName(ESkidPlaytestScheme Scheme)
{
	switch (Scheme)
	{
		case ESkidPlaytestScheme::Classic:
			return TEXT("classic");
		case ESkidPlaytestScheme::Modern:
			return TEXT("modern");
	}
	return TEXT("classic");
}

bool FSkidPlaytestJson::ParseScheme(const FString& Name, ESkidPlaytestScheme& OutScheme)
{
	for (ESkidPlaytestScheme Candidate : {ESkidPlaytestScheme::Classic, ESkidPlaytestScheme::Modern})
	{
		if (Name.Equals(SchemeName(Candidate), ESearchCase::CaseSensitive))
		{
			OutScheme = Candidate;
			return true;
		}
	}
	return false;
}

bool FSkidPlaytestJson::ParseOutcome(const FString& Name, ESkidPlaytestOutcome& OutOutcome)
{
	for (ESkidPlaytestOutcome Candidate : {ESkidPlaytestOutcome::Won, ESkidPlaytestOutcome::Lost, ESkidPlaytestOutcome::Abandoned})
	{
		if (Name.Equals(OutcomeName(Candidate), ESearchCase::CaseSensitive))
		{
			OutOutcome = Candidate;
			return true;
		}
	}
	return false;
}

bool FSkidPlaytestJson::ParseCause(const FString& Name, ESkidPlaytestCause& OutCause)
{
	for (ESkidPlaytestCause Candidate : {ESkidPlaytestCause::None, ESkidPlaytestCause::PlayerDestroyed, ESkidPlaytestCause::GateCrossed, ESkidPlaytestCause::TimeOut, ESkidPlaytestCause::Quit})
	{
		if (Name.Equals(CauseName(Candidate), ESearchCase::CaseSensitive))
		{
			OutCause = Candidate;
			return true;
		}
	}
	return false;
}

bool FSkidPlaytestJson::ParseRoute(const FString& Name, ESkidPlaytestRoute& OutRoute)
{
	for (ESkidPlaytestRoute Candidate : {ESkidPlaytestRoute::Unknown, ESkidPlaytestRoute::Main, ESkidPlaytestRoute::Service})
	{
		if (Name.Equals(RouteName(Candidate), ESearchCase::CaseSensitive))
		{
			OutRoute = Candidate;
			return true;
		}
	}
	return false;
}

FString FSkidPlaytestJson::ToJson(const FSkidPlaytestRecord& Record)
{
	TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	// Keys are added in sorted order (RecordKeys), so the output is stable.
	Root->SetStringField(SkidPlaytestJsonKeys::Cause, CauseName(Record.Cause));
	Root->SetStringField(SkidPlaytestJsonKeys::Mission, Record.Mission);
	Root->SetStringField(SkidPlaytestJsonKeys::Outcome, OutcomeName(Record.Outcome));
	Root->SetNumberField(SkidPlaytestJsonKeys::Retries, Record.Retries);
	Root->SetBoolField(SkidPlaytestJsonKeys::PostSkipped, Record.bPostSkipped);
	Root->SetBoolField(SkidPlaytestJsonKeys::PreSkipped, Record.bPreSkipped);
	Root->SetStringField(SkidPlaytestJsonKeys::Route, RouteName(Record.Route));
	Root->SetNumberField(SkidPlaytestJsonKeys::Schema, SkidPlaytestSchema::Version);
	Root->SetStringField(SkidPlaytestJsonKeys::Scheme, SchemeName(Record.Scheme));
	Root->SetNumberField(SkidPlaytestJsonKeys::SchemeSwitches, Record.SchemeSwitches);
	Root->SetNumberField(SkidPlaytestJsonKeys::TimeSeconds, RoundTime(Record.TimeSeconds));

	FString Out;
	const TSharedRef<TJsonWriter<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>> Writer = TJsonWriterFactory<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>::Create(&Out);
	FJsonSerializer::Serialize(Root, Writer);
	return Out;
}

bool FSkidPlaytestJson::FromJson(const FString& Json, FSkidPlaytestRecord& OutRecord)
{
	TSharedPtr<FJsonObject> Root;
	const TSharedRef<TJsonReader<TCHAR>> Reader = TJsonReaderFactory<TCHAR>::Create(Json);
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
	{
		return false;
	}

	int32 Schema = 0;
	if (!Root->TryGetNumberField(SkidPlaytestJsonKeys::Schema, Schema) || Schema != SkidPlaytestSchema::Version)
	{
		return false;
	}

	FSkidPlaytestRecord Parsed;
	FString OutcomeText, CauseText, RouteText, SchemeText;
	double Time = 0.0;
	double RetryCount = 0.0;
	double SwitchCount = 0.0;
	if (!Root->TryGetStringField(SkidPlaytestJsonKeys::Mission, Parsed.Mission) || !Root->TryGetStringField(SkidPlaytestJsonKeys::Outcome, OutcomeText) || !Root->TryGetStringField(SkidPlaytestJsonKeys::Cause, CauseText) || !Root->TryGetStringField(SkidPlaytestJsonKeys::Route, RouteText) || !Root->TryGetNumberField(SkidPlaytestJsonKeys::Retries, RetryCount) || !Root->TryGetNumberField(SkidPlaytestJsonKeys::TimeSeconds, Time) || !Root->TryGetBoolField(SkidPlaytestJsonKeys::PreSkipped, Parsed.bPreSkipped) || !Root->TryGetBoolField(SkidPlaytestJsonKeys::PostSkipped, Parsed.bPostSkipped) || !Root->TryGetStringField(SkidPlaytestJsonKeys::Scheme, SchemeText) || !Root->TryGetNumberField(SkidPlaytestJsonKeys::SchemeSwitches, SwitchCount))
	{
		return false;
	}
	if (!ParseOutcome(OutcomeText, Parsed.Outcome) || !ParseCause(CauseText, Parsed.Cause) || !ParseRoute(RouteText, Parsed.Route) || !ParseScheme(SchemeText, Parsed.Scheme))
	{
		return false;
	}
	Parsed.Retries = static_cast<int32>(RetryCount);
	Parsed.SchemeSwitches = static_cast<int32>(SwitchCount);
	Parsed.TimeSeconds = RoundTime(Time);
	OutRecord = Parsed;
	return true;
}

bool FSkidPlaytestWriter::Write(const FString& Folder, const FString& FileStem, const FSkidPlaytestRecord& Record, const FString& OwnPath, FString& OutPath)
{
	OutPath.Reset();
	IPlatformFile& PlatformFile = FPlatformFileManager::Get().GetPlatformFile();

	if (Folder.IsEmpty() || !IsBareStem(FileStem))
	{
		UE_LOG(LogSkidPlaytest, Warning, TEXT("Run summary not written: folder '%s' or name '%s' is invalid."), *Folder, *FileStem);
		return false;
	}

	// The folder is made on demand. A file where the folder should be makes this fail.
	if (!PlatformFile.DirectoryExists(*Folder) && !PlatformFile.CreateDirectoryTree(*Folder))
	{
		UE_LOG(LogSkidPlaytest, Warning, TEXT("Run summary not written: cannot create folder '%s'."), *Folder);
		return false;
	}
	if (!PlatformFile.DirectoryExists(*Folder))
	{
		UE_LOG(LogSkidPlaytest, Warning, TEXT("Run summary not written: '%s' is not a folder."), *Folder);
		return false;
	}

	// Pick the target: the first free name, or OwnPath when this attempt wrote it before.
	FString Target;
	for (int32 Attempt = 1; Attempt < 10000 && Target.IsEmpty(); ++Attempt)
	{
		const FString Name = Attempt == 1 ? FString::Printf(TEXT("%s.json"), *FileStem) : FString::Printf(TEXT("%s-%d.json"), *FileStem, Attempt);
		const FString Candidate = FPaths::Combine(Folder, Name);
		if (!PlatformFile.FileExists(*Candidate) || IsSameFile(Candidate, OwnPath))
		{
			Target = Candidate;
		}
	}
	if (Target.IsEmpty())
	{
		UE_LOG(LogSkidPlaytest, Warning, TEXT("Run summary not written: no free name for '%s' in '%s'."), *FileStem, *Folder);
		return false;
	}

	const FString Temp = Target + TEXT(".tmp");
	const FString Json = FSkidPlaytestJson::ToJson(Record);
	if (!FFileHelper::SaveStringToFile(Json, *Temp, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		PlatformFile.DeleteFile(*Temp);
		UE_LOG(LogSkidPlaytest, Warning, TEXT("Run summary not written: cannot write '%s'."), *Temp);
		return false;
	}

	// Move replaces only when the target is OwnPath; the name search above never picks a foreign file.
	// Replace only when the target is OwnPath. Anywhere else a file that appeared since the search makes the rename fail.
	const bool bReplace = IsSameFile(Target, OwnPath);
	if (!IFileManager::Get().Move(*Target, *Temp, bReplace))
	{
		PlatformFile.DeleteFile(*Temp);
		UE_LOG(LogSkidPlaytest, Warning, TEXT("Run summary not written: cannot rename '%s' to '%s'."), *Temp, *Target);
		return false;
	}

	OutPath = Target;
	return true;
}
