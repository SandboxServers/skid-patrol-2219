// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"

DECLARE_LOG_CATEGORY_EXTERN(LogSkidPlaytest, Log, All);

/** How a run ended. Spelled in JSON by FSkidPlaytestJson::OutcomeName. */
enum class ESkidPlaytestOutcome : uint8
{
	Won,
	Lost,
	Abandoned
};

/** Why a run ended the way it did. Ties settle in the order: player destroyed, gate crossed, then intercept (E1M01). */
enum class ESkidPlaytestCause : uint8
{
	None,
	PlayerDestroyed,
	GateCrossed,
	TimeOut,
	Quit
};

/** Which way the player took the courier: the safe main channel, the faster service lane, or not known. */
enum class ESkidPlaytestRoute : uint8
{
	Unknown,
	Main,
	Service
};

/** The control scheme an attempt was played on. Spelled in JSON as "classic" or "modern". */
enum class ESkidPlaytestScheme : uint8
{
	Classic,
	Modern
};

/** One attempt at one mission, as the playtest build records it. */
struct SKIDPATROLCORE_API FSkidPlaytestRecord
{
	/** Mission id such as "E1M01". */
	FString Mission;
	ESkidPlaytestOutcome Outcome = ESkidPlaytestOutcome::Abandoned;
	ESkidPlaytestCause Cause = ESkidPlaytestCause::None;
	ESkidPlaytestRoute Route = ESkidPlaytestRoute::Unknown;
	/** Retries before this attempt. The first attempt is 0. */
	int32 Retries = 0;
	/** Seconds from the start of play to the end of the run. Rounded to 0.01 when written. */
	double TimeSeconds = 0.0;
	/** The pre-scene was skipped (schema 2). */
	bool bPreSkipped = false;
	/** The post-scene was skipped (schema 2). Set once the post-scene ends. */
	bool bPostSkipped = false;
	/** The control scheme the attempt ended on (schema 2). */
	ESkidPlaytestScheme Scheme = ESkidPlaytestScheme::Classic;
	/** Scheme changes made during this attempt (schema 2). */
	int32 SchemeSwitches = 0;

	bool operator==(const FSkidPlaytestRecord& Other) const;
};

/** Current run-summary schema. Bump it when a key or spelling changes. */
namespace SkidPlaytestSchema
{
	inline constexpr int32 Version = 2;
}

/**
 * The run-summary JSON. Pure: no file IO. ToJson() has a fixed key order, a two-space indent and LF line ends, so
 * the same record gives the same bytes everywhere. Time is rounded to 0.01 s.
 */
struct SKIDPATROLCORE_API FSkidPlaytestJson
{
	/** The run summary as JSON text. */
	static FString ToJson(const FSkidPlaytestRecord& Record);

	/** Reads JSON written by ToJson. Fails on a wrong schema, a missing key or an unknown spelling. */
	static bool FromJson(const FString& Json, FSkidPlaytestRecord& OutRecord);

	static FString OutcomeName(ESkidPlaytestOutcome Outcome);
	static FString CauseName(ESkidPlaytestCause Cause);
	static FString RouteName(ESkidPlaytestRoute Route);
	static FString SchemeName(ESkidPlaytestScheme Scheme);

	static bool ParseOutcome(const FString& Name, ESkidPlaytestOutcome& OutOutcome);
	static bool ParseCause(const FString& Name, ESkidPlaytestCause& OutCause);
	static bool ParseRoute(const FString& Name, ESkidPlaytestRoute& OutRoute);
	static bool ParseScheme(const FString& Name, ESkidPlaytestScheme& OutScheme);

	/** Rounds seconds to the nearest 0.01. */
	static double RoundTime(double Seconds);
};

/**
 * Writes a run summary to disk. The file is written to a ".tmp" sibling and then renamed into place, so a reader
 * never sees half a file, and no ".tmp" is left behind on success or failure.
 *
 * Rules:
 * - The folder is created on demand. If it cannot be created or is not a folder, the write fails and
 *   LogSkidPlaytest logs a warning.
 * - A file that already exists at the target name is foreign and is never overwritten. The writer adds a suffix
 *   instead: run-E1M01.json, run-E1M01-2.json, run-E1M01-3.json and so on.
 * - The one exception is OwnPath: if the target is the path this writer returned earlier for the same attempt, it is
 *   replaced.
 */
struct SKIDPATROLCORE_API FSkidPlaytestWriter
{
	/**
	 * Writes Record to Folder as "<FileStem>.json" (with a suffix on a clash). Returns false, with a warning, if the
	 * folder is invalid, the stem is not a bare name, or the write or rename fails.
	 * @param OwnPath  Path this attempt wrote before, or empty. It may be replaced.
	 * @param OutPath  The path written, on success.
	 */
	static bool Write(const FString& Folder, const FString& FileStem, const FSkidPlaytestRecord& Record, const FString& OwnPath, FString& OutPath);
};

/**
 * The build stamp: what a playtest build is, for BUILD.txt. Plain data; the BUILD.txt writer lives with packaging.
 */
struct SKIDPATROLCORE_API FSkidPlaytestBuildStamp
{
	/** Full git SHA of the build. */
	FString GitSha;
	/** SHA-256 of lore-manifest.json. */
	FString LoreManifestHash;
	FString EngineVersion;
	/** Name of the tuning preset the build ships with. */
	FString TuningPreset;
	/** One line per control scheme or binding. */
	TArray<FString> Controls;
	/** The playtest question from factory/milestone.json. */
	FString PlaytestQuestion;
	/** Inspiration credit. Must name TD2192 and P-Squared Productions. */
	FString InspirationCredit;
};
