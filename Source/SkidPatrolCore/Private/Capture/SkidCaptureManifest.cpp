// Skid Patrol 2219

#include "Capture/SkidCaptureManifest.h"
#include "Capture/SkidSha256.h"
#include "Capture/SkidCaptureConstants.h"

namespace
{
	/** Renders a JSON string literal with escapes. */
	FString Quote(const FString& Text)
	{
		FString Out = TEXT("\"");
		for (const TCHAR C : Text)
		{
			switch (C)
			{
				case TEXT('"'):
					Out += TEXT("\\\"");
					break;
				case TEXT('\\'):
					Out += TEXT("\\\\");
					break;
				case TEXT('\n'):
					Out += TEXT("\\n");
					break;
				case TEXT('\r'):
					Out += TEXT("\\r");
					break;
				case TEXT('\t'):
					Out += TEXT("\\t");
					break;
				default:
					if (C < 0x20)
					{
						Out += FString::Printf(TEXT("\\u%04x"), static_cast<uint32>(C));
					}
					else
					{
						Out.AppendChar(C);
					}
					break;
			}
		}
		Out += TEXT("\"");
		return Out;
	}

	FString Indent(int32 Depth)
	{
		return FString::ChrN(Depth * 2, TEXT(' '));
	}

	/** One key/value pair of a rendered object. The value is already rendered. */
	struct FManifestField
	{
		FString Key;
		FString Value;
	};

	FManifestField MakeField(const TCHAR* Key, FString Value)
	{
		FManifestField Result;
		Result.Key = Key;
		Result.Value = MoveTemp(Value);
		return Result;
	}

	/** Renders an object with its keys sorted. Values must already be rendered one level deeper. */
	FString RenderObject(int32 Depth, TArray<FManifestField> Fields)
	{
		if (Fields.IsEmpty())
		{
			return TEXT("{}");
		}
		Fields.Sort([](const FManifestField& A, const FManifestField& B)
			{ return A.Key.Compare(B.Key) < 0; });

		FString Out = TEXT("{\n");
		for (int32 Index = 0; Index < Fields.Num(); ++Index)
		{
			Out += Indent(Depth + 1) + Quote(Fields[Index].Key) + TEXT(": ") + Fields[Index].Value;
			Out += (Index + 1 < Fields.Num()) ? TEXT(",\n") : TEXT("\n");
		}
		Out += Indent(Depth) + TEXT("}");
		return Out;
	}

	/** Renders an array of already-rendered items (rendered one level deeper). */
	FString RenderArray(int32 Depth, const TArray<FString>& Items)
	{
		if (Items.IsEmpty())
		{
			return TEXT("[]");
		}
		FString Out = TEXT("[\n");
		for (int32 Index = 0; Index < Items.Num(); ++Index)
		{
			Out += Indent(Depth + 1) + Items[Index];
			Out += (Index + 1 < Items.Num()) ? TEXT(",\n") : TEXT("\n");
		}
		Out += Indent(Depth) + TEXT("]");
		return Out;
	}
}

bool FSkidCaptureManifest::IsBareFileName(FStringView Name)
{
	const FString Owned(Name);
	if (Owned.IsEmpty())
	{
		return false;
	}
	if (Owned.Contains(TEXT("/")) || Owned.Contains(TEXT("\\")) || Owned.Contains(TEXT(":")) || Owned.Contains(TEXT("..")))
	{
		return false;
	}
	return true;
}

bool FSkidCaptureManifest::ClaimName(const FString& Name, const TCHAR* Kind)
{
	if (Name.IsEmpty())
	{
		Errors.Add(FString::Printf(TEXT("%s has an empty name"), Kind));
		return false;
	}
	if (UsedNames.Contains(Name))
	{
		Errors.Add(FString::Printf(TEXT("%s name \"%s\" is used twice"), Kind, *Name));
		return false;
	}
	UsedNames.Add(Name);
	return true;
}

void FSkidCaptureManifest::SetRun(const FString& InMap, int32 InSeed, ESkidCaptureScheme InScheme, const FString& InEngineVersion, const TMap<FString, FString>& InRenderSettings)
{
	Map = InMap;
	Seed = InSeed;
	Scheme = InScheme;
	EngineVersion = InEngineVersion;
	RenderSettings = InRenderSettings;
}

void FSkidCaptureManifest::SetFrames(int32 InWarmupFrames, int32 InGameplayFrames)
{
	WarmupFrames = InWarmupFrames;
	GameplayFrames = InGameplayFrames;
}

void FSkidCaptureManifest::AddShot(const FString& Name, const FString& Criterion, int32 Frame, int32 Width, int32 Height, TConstArrayView<uint8> Png, const FString& SimHash)
{
	const FString FileName = Name + TEXT(".png");
	if (!IsBareFileName(FileName))
	{
		Errors.Add(FString::Printf(TEXT("shot \"%s\" is not a bare file name"), *Name));
		return;
	}
	if (!ClaimName(Name, TEXT("shot")))
	{
		return;
	}

	FFileEntry Entry;
	Entry.FileName = FileName;
	Entry.bIsClip = false;
	Entry.Name = Name;
	Entry.Criterion = Criterion;
	Entry.Frame = Frame;
	Entry.Width = Width;
	Entry.Height = Height;
	Entry.Bytes = Png.Num();
	Entry.Sha256 = FSkidSha256::HexOf(Png);
	Files.Add(Entry);

	FSimEntry Sim;
	Sim.Shot = Name;
	Sim.Hash = SimHash;
	SimStates.Add(Sim);
}

void FSkidCaptureManifest::AddClip(const FString& Name, const FString& Criterion, int32 FromFrame, int32 Width, int32 Height, TConstArrayView<uint8> Gif)
{
	const FString FileName = Name + TEXT(".gif");
	if (!IsBareFileName(FileName))
	{
		Errors.Add(FString::Printf(TEXT("clip \"%s\" is not a bare file name"), *Name));
		return;
	}
	if (!ClaimName(Name, TEXT("clip")))
	{
		return;
	}

	FFileEntry Entry;
	Entry.FileName = FileName;
	Entry.bIsClip = true;
	Entry.Name = Name;
	Entry.Criterion = Criterion;
	Entry.Frame = FromFrame;
	Entry.Width = Width;
	Entry.Height = Height;
	Entry.Bytes = Gif.Num();
	Entry.Sha256 = FSkidSha256::HexOf(Gif);
	Files.Add(Entry);
}

void FSkidCaptureManifest::AddMissing(const FString& Name, const FString& Reason)
{
	if (Reason.IsEmpty())
	{
		Errors.Add(FString::Printf(TEXT("missing entry \"%s\" has no reason"), *Name));
		return;
	}
	if (!ClaimName(Name, TEXT("missing")))
	{
		return;
	}

	FMissingEntry Entry;
	Entry.Name = Name;
	Entry.Reason = Reason;
	Missing.Add(Entry);
}

void FSkidCaptureManifest::AddSuppressed(const FString& Text)
{
	Suppressed.Add(Text);
}

void FSkidCaptureManifest::SetHitch(bool bInHitch)
{
	bHitch = bInHitch;
}

FString FSkidCaptureManifest::ToJson() const
{
	// Files, rendered at depth 2 (inside the top-level array value at depth 1).
	TArray<FString> FileItems;
	for (const FFileEntry& File : Files)
	{
		TArray<FManifestField> Fields;
		Fields.Add(MakeField(TEXT("bytes"), FString::Printf(TEXT("%d"), File.Bytes)));
		if (File.bIsClip)
		{
			Fields.Add(MakeField(TEXT("clip"), Quote(File.Name)));
		}
		else
		{
			Fields.Add(MakeField(TEXT("shot"), Quote(File.Name)));
		}
		Fields.Add(MakeField(TEXT("criterion"), Quote(File.Criterion)));
		Fields.Add(MakeField(TEXT("file"), Quote(File.FileName)));
		Fields.Add(MakeField(TEXT("frame"), FString::Printf(TEXT("%d"), File.Frame)));
		Fields.Add(MakeField(TEXT("height"), FString::Printf(TEXT("%d"), File.Height)));
		Fields.Add(MakeField(TEXT("sha256"), Quote(File.Sha256)));
		Fields.Add(MakeField(TEXT("width"), FString::Printf(TEXT("%d"), File.Width)));
		FileItems.Add(RenderObject(2, Fields));
	}

	TArray<FString> SimItems;
	for (const FSimEntry& Sim : SimStates)
	{
		TArray<FManifestField> Fields;
		Fields.Add(MakeField(TEXT("hash"), Quote(Sim.Hash)));
		Fields.Add(MakeField(TEXT("shot"), Quote(Sim.Shot)));
		SimItems.Add(RenderObject(2, Fields));
	}

	TArray<FString> MissingItems;
	for (const FMissingEntry& Entry : Missing)
	{
		TArray<FManifestField> Fields;
		Fields.Add(MakeField(TEXT("name"), Quote(Entry.Name)));
		Fields.Add(MakeField(TEXT("reason"), Quote(Entry.Reason)));
		MissingItems.Add(RenderObject(2, Fields));
	}

	TArray<FString> SuppressedItems;
	for (const FString& Text : Suppressed)
	{
		SuppressedItems.Add(Quote(Text));
	}

	TArray<FManifestField> SettingFields;
	for (const TPair<FString, FString>& Pair : RenderSettings)
	{
		SettingFields.Add(MakeField(*Pair.Key, Quote(Pair.Value)));
	}

	TArray<FManifestField> Top;
	Top.Add(MakeField(TEXT("engine_version"), Quote(EngineVersion)));
	Top.Add(MakeField(TEXT("files"), RenderArray(1, FileItems)));
	Top.Add(MakeField(TEXT("fixed_fps"), FString::Printf(TEXT("%d"), SkidCapture::FixedFps)));
	Top.Add(MakeField(TEXT("gameplay_frames"), FString::Printf(TEXT("%d"), GameplayFrames)));
	Top.Add(MakeField(TEXT("hitch"), bHitch ? TEXT("true") : TEXT("false")));
	Top.Add(MakeField(TEXT("map"), Quote(Map)));
	Top.Add(MakeField(TEXT("missing"), RenderArray(1, MissingItems)));
	Top.Add(MakeField(TEXT("render_settings"), RenderObject(1, SettingFields)));
	Top.Add(MakeField(TEXT("resolution"), Quote(SkidCapture::Resolution)));
	Top.Add(MakeField(TEXT("schema"), FString::Printf(TEXT("%d"), SkidCapture::ManifestSchema)));
	Top.Add(MakeField(TEXT("scheme"), Quote(SkidCaptureSchemes::ToName(Scheme))));
	Top.Add(MakeField(TEXT("seed"), FString::Printf(TEXT("%d"), Seed)));
	Top.Add(MakeField(TEXT("sim_state"), RenderArray(1, SimItems)));
	Top.Add(MakeField(TEXT("suppressed"), RenderArray(1, SuppressedItems)));
	Top.Add(MakeField(TEXT("warmup_frames"), FString::Printf(TEXT("%d"), WarmupFrames)));

	return RenderObject(0, Top) + TEXT("\n");
}
