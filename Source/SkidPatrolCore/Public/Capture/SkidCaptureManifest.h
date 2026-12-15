// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"
#include "Capture/SkidCaptureVocabulary.h"

/**
 * The capture manifest: what was captured, its hashes and what was missing. Pure: no file IO, and it does not
 * check that a PNG is really 1280x720 (the Node check in the adapter does that).
 *
 * ToJson() has sorted keys at every level, a two-space indent and LF line ends, so the same calls give the same
 * bytes everywhere. sha256 and bytes are computed here from the bytes that were passed in.
 */
struct SKIDPATROLCORE_API FSkidCaptureManifest
{
	void SetRun(const FString& Map, int32 Seed, ESkidCaptureScheme Scheme, const FString& EngineVersion, const TMap<FString, FString>& RenderSettings);
	void SetFrames(int32 WarmupFrames, int32 GameplayFrames);
	void AddShot(const FString& Name, const FString& Criterion, int32 Frame, int32 Width, int32 Height, TConstArrayView<uint8> Png, const FString& SimHash);
	void AddClip(const FString& Name, const FString& Criterion, int32 FromFrame, int32 Width, int32 Height, TConstArrayView<uint8> Gif);
	/** Records a shot or clip that could not be captured. Rejects an empty name or reason. */
	void AddMissing(const FString& Name, const FString& Reason);
	void AddSuppressed(const FString& Text);
	void SetHitch(bool bHitch);

	FString ToJson() const;

	/** Problems recorded by the Add calls: rejected names, reasons, duplicates. */
	const TArray<FString>& GetErrors() const { return Errors; }

	/** A file name with no directory part, no "..", no backslash and no colon. */
	static bool IsBareFileName(FStringView Name);

private:
	struct FFileEntry
	{
		FString FileName;
		bool bIsClip = false;
		FString Name;
		FString Criterion;
		int32 Frame = 0;
		int32 Width = 0;
		int32 Height = 0;
		int32 Bytes = 0;
		FString Sha256;
	};

	struct FSimEntry
	{
		FString Shot;
		FString Hash;
	};

	struct FMissingEntry
	{
		FString Name;
		FString Reason;
	};

	bool ClaimName(const FString& Name, const TCHAR* Kind);

	FString Map;
	int32 Seed = 0;
	ESkidCaptureScheme Scheme = ESkidCaptureScheme::Classic;
	FString EngineVersion;
	TMap<FString, FString> RenderSettings;
	int32 WarmupFrames = 0;
	int32 GameplayFrames = 0;
	bool bHitch = false;

	TArray<FFileEntry> Files;
	TArray<FSimEntry> SimStates;
	TArray<FMissingEntry> Missing;
	TArray<FString> Suppressed;
	TSet<FString> UsedNames;
	TArray<FString> Errors;
};
