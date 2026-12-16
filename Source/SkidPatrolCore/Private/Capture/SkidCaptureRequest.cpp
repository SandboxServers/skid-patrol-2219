// Skid Patrol 2219

#include "Capture/SkidCaptureRequest.h"
#include "Capture/SkidCaptureConstants.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	bool IsAsciiAlnum(TCHAR C)
	{
		return (C >= TEXT('a') && C <= TEXT('z')) || (C >= TEXT('A') && C <= TEXT('Z')) || (C >= TEXT('0') && C <= TEXT('9'));
	}

	/** Mirrors /^\/Game\/[A-Za-z0-9_/]{1,180}$/ in verify.mjs: the part after /Game/ is 1 to 180 characters. */
	bool IsMapPath(const FString& Map)
	{
		static const FString Prefix = TEXT("/Game/");
		if (!Map.StartsWith(Prefix))
		{
			return false;
		}
		const int32 TailLength = Map.Len() - Prefix.Len();
		if (TailLength < 1 || TailLength > SkidCapture::MaxMapPathLength)
		{
			return false;
		}
		for (int32 Index = Prefix.Len(); Index < Map.Len(); ++Index)
		{
			const TCHAR C = Map[Index];
			if (!IsAsciiAlnum(C) && C != TEXT('_') && C != TEXT('/'))
			{
				return false;
			}
		}
		return true;
	}

	/** Shot and clip names: [a-z0-9-], 1 to 40 characters. */
	bool IsEntryName(const FString& Name)
	{
		if (Name.IsEmpty() || Name.Len() > SkidCapture::MaxShotNameLength)
		{
			return false;
		}
		for (const TCHAR C : Name)
		{
			const bool bLower = C >= TEXT('a') && C <= TEXT('z');
			const bool bDigit = C >= TEXT('0') && C <= TEXT('9');
			if (!bLower && !bDigit && C != TEXT('-'))
			{
				return false;
			}
		}
		return true;
	}

	/** A whole number field: present, a JSON number, an exact integer, and within [Min, Max]. */
	bool ReadWhole(const FJsonObject& Object, const TCHAR* Key, double Min, double Max, int32& OutValue)
	{
		const TSharedPtr<FJsonValue> Field = Object.TryGetField(Key);
		if (!Field.IsValid() || Field->Type != EJson::Number)
		{
			return false;
		}
		const double Value = Field->AsNumber();
		if (Value != FMath::TruncToDouble(Value) || Value < Min || Value > Max)
		{
			return false;
		}
		OutValue = static_cast<int32>(Value);
		return true;
	}

	bool ReadCriterion(const FJsonObject& Object, const TCHAR* Kind, int32 Index, TArray<FString>& Errors, FString& OutCriterion)
	{
		FString Criterion;
		if (!Object.TryGetStringField(TEXT("criterion"), Criterion) || Criterion.IsEmpty() || Criterion.Len() > SkidCapture::MaxCriterionLength)
		{
			Errors.Add(FString::Printf(TEXT("%s[%d].criterion is required (1 to %d characters)"), Kind, Index, SkidCapture::MaxCriterionLength));
			return false;
		}
		OutCriterion = Criterion;
		return true;
	}

	/** Reads a shot or clip name, checking the pattern and uniqueness across shots and clips. */
	bool ReadEntryName(const FJsonObject& Object, const TCHAR* Kind, int32 Index, TSet<FString>& Names, TArray<FString>& Errors, FString& OutName)
	{
		FString Name;
		if (!Object.TryGetStringField(TEXT("name"), Name) || !IsEntryName(Name))
		{
			Errors.Add(FString::Printf(TEXT("%s[%d].name must match [a-z0-9-], at most %d characters"), Kind, Index, SkidCapture::MaxShotNameLength));
			return false;
		}
		if (Names.Contains(Name))
		{
			Errors.Add(FString::Printf(TEXT("duplicate name \"%s\" at %s[%d]"), *Name, Kind, Index));
			return false;
		}
		Names.Add(Name);
		OutName = Name;
		return true;
	}
}

TOptional<FSkidCaptureRequest> FSkidCaptureRequest::Parse(const FString& Json, TArray<FString>& OutErrors)
{
	const int32 ErrorsAtStart = OutErrors.Num();

	TSharedPtr<FJsonObject> Root;
	const TSharedRef<TJsonReader<TCHAR>> Reader = TJsonReaderFactory<TCHAR>::Create(Json);
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
	{
		OutErrors.Add(TEXT("capture request must be a JSON object"));
		return {};
	}

	FSkidCaptureRequest Request;

	// Map, seed, rate and resolution.
	FString Map;
	if (!Root->TryGetStringField(TEXT("map"), Map) || !IsMapPath(Map))
	{
		OutErrors.Add(TEXT("map must be a /Game/ path of letters, digits, _ and / (1 to 180 characters after /Game/)"));
	}
	else
	{
		Request.Map = Map;
	}

	if (!ReadWhole(*Root, TEXT("seed"), 0, SkidCapture::MaxSeed, Request.Seed))
	{
		OutErrors.Add(FString::Printf(TEXT("seed must be an integer from 0 to %d"), SkidCapture::MaxSeed));
	}

	int32 Fps = 0;
	if (!ReadWhole(*Root, TEXT("fixed_fps"), SkidCapture::FixedFps, SkidCapture::FixedFps, Fps))
	{
		OutErrors.Add(FString::Printf(TEXT("fixed_fps must be %d"), SkidCapture::FixedFps));
	}

	FString Resolution;
	if (!Root->TryGetStringField(TEXT("resolution"), Resolution) || !Resolution.Equals(SkidCapture::Resolution))
	{
		OutErrors.Add(FString::Printf(TEXT("resolution must be %s"), SkidCapture::Resolution));
	}

	// Optional scheme; classic unless the request says otherwise.
	if (const TSharedPtr<FJsonValue> SchemeField = Root->TryGetField(TEXT("scheme")); SchemeField.IsValid())
	{
		FString SchemeName;
		const TOptional<ESkidCaptureScheme> Scheme = SchemeField->TryGetString(SchemeName) ? SkidCaptureSchemes::FromName(SchemeName) : TOptional<ESkidCaptureScheme>();
		if (Scheme.IsSet())
		{
			Request.Scheme = Scheme.GetValue();
		}
		else
		{
			OutErrors.Add(TEXT("scheme must be \"classic\" or \"modern\""));
		}
	}

	// Inputs: optional, at most MaxInputs.
	if (const TSharedPtr<FJsonValue> InputsField = Root->TryGetField(TEXT("inputs")); InputsField.IsValid())
	{
		if (InputsField->Type != EJson::Array)
		{
			OutErrors.Add(TEXT("inputs must be a list"));
		}
		else
		{
			const TArray<TSharedPtr<FJsonValue>>& InputValues = InputsField->AsArray();
			if (InputValues.Num() > SkidCapture::MaxInputs)
			{
				OutErrors.Add(FString::Printf(TEXT("inputs must be a list of at most %d entries"), SkidCapture::MaxInputs));
			}
			for (int32 Index = 0; Index < InputValues.Num(); ++Index)
			{
				const TSharedPtr<FJsonObject> Input = InputValues[Index].IsValid() && InputValues[Index]->Type == EJson::Object ? InputValues[Index]->AsObject() : nullptr;
				if (!Input.IsValid())
				{
					OutErrors.Add(FString::Printf(TEXT("inputs[%d] must be an object"), Index));
					continue;
				}

				FSkidCaptureInput Entry;
				Entry.Index = Index;

				if (!ReadWhole(*Input, TEXT("frame"), 0, SkidCapture::MaxFrameIndex, Entry.Frame))
				{
					OutErrors.Add(FString::Printf(TEXT("inputs[%d].frame must be a whole frame number from 0 to %d"), Index, SkidCapture::MaxFrameIndex));
				}

				FString ActionName;
				if (!Input->TryGetStringField(TEXT("action"), ActionName))
				{
					OutErrors.Add(FString::Printf(TEXT("inputs[%d].action must be a string"), Index));
				}
				else if (const TOptional<ESkidCaptureAction> Action = SkidCaptureActions::FromName(ActionName); Action.IsSet())
				{
					Entry.Action = Action.GetValue();
				}
				else
				{
					OutErrors.Add(FString::Printf(TEXT("unknown action \"%s\" at inputs[%d]"), *ActionName, Index));
				}

				if (const TSharedPtr<FJsonValue> ValueField = Input->TryGetField(TEXT("value")); ValueField.IsValid())
				{
					if (ValueField->Type != EJson::Number)
					{
						OutErrors.Add(FString::Printf(TEXT("inputs[%d].value must be a number"), Index));
					}
					else
					{
						Entry.Value = static_cast<float>(ValueField->AsNumber());
					}
				}

				Request.Inputs.Add(Entry);
			}
		}
	}

	TSet<FString> EntryNames;

	// Shots: 1 to MaxShots.
	const TSharedPtr<FJsonValue> ShotsField = Root->TryGetField(TEXT("shots"));
	if (!ShotsField.IsValid() || ShotsField->Type != EJson::Array)
	{
		OutErrors.Add(FString::Printf(TEXT("shots must be a list of 1 to %d entries"), SkidCapture::MaxShots));
	}
	else
	{
		const TArray<TSharedPtr<FJsonValue>>& ShotValues = ShotsField->AsArray();
		if (ShotValues.Num() < 1 || ShotValues.Num() > SkidCapture::MaxShots)
		{
			OutErrors.Add(FString::Printf(TEXT("shots must be a list of 1 to %d entries"), SkidCapture::MaxShots));
		}
		for (int32 Index = 0; Index < ShotValues.Num(); ++Index)
		{
			const TSharedPtr<FJsonObject> Shot = ShotValues[Index].IsValid() && ShotValues[Index]->Type == EJson::Object ? ShotValues[Index]->AsObject() : nullptr;
			if (!Shot.IsValid())
			{
				OutErrors.Add(FString::Printf(TEXT("shots[%d] must be an object"), Index));
				continue;
			}

			FSkidCaptureShot Entry;
			ReadEntryName(*Shot, TEXT("shots"), Index, EntryNames, OutErrors, Entry.Name);
			ReadCriterion(*Shot, TEXT("shots"), Index, OutErrors, Entry.Criterion);

			const TSharedPtr<FJsonValue> AtFrameField = Shot->TryGetField(TEXT("at_frame"));
			const TSharedPtr<FJsonValue> AtEventField = Shot->TryGetField(TEXT("at_event"));
			if (AtFrameField.IsValid() == AtEventField.IsValid())
			{
				OutErrors.Add(FString::Printf(TEXT("shots[%d] needs exactly one of at_frame (a whole number) or at_event"), Index));
			}
			else if (AtFrameField.IsValid())
			{
				int32 Frame = 0;
				if (ReadWhole(*Shot, TEXT("at_frame"), 0, SkidCapture::MaxFrameIndex, Frame))
				{
					Entry.AtFrame = Frame;
				}
				else
				{
					OutErrors.Add(FString::Printf(TEXT("shots[%d].at_frame must be a whole frame number from 0 to %d"), Index, SkidCapture::MaxFrameIndex));
				}
			}
			else
			{
				FString EventName;
				if (!Shot->TryGetStringField(TEXT("at_event"), EventName))
				{
					OutErrors.Add(FString::Printf(TEXT("shots[%d].at_event must be a string"), Index));
				}
				else if (const TOptional<ESkidCaptureEvent> Event = SkidCaptureEvents::FromName(EventName); Event.IsSet())
				{
					Entry.AtEvent = Event.GetValue();
				}
				else
				{
					OutErrors.Add(FString::Printf(TEXT("unknown event \"%s\" for shot \"%s\""), *EventName, *Entry.Name));
				}
			}

			Request.Shots.Add(Entry);
		}
	}

	// Clips: optional, at most MaxClips.
	if (const TSharedPtr<FJsonValue> ClipsField = Root->TryGetField(TEXT("clips")); ClipsField.IsValid())
	{
		if (ClipsField->Type != EJson::Array)
		{
			OutErrors.Add(FString::Printf(TEXT("clips must be a list of at most %d entries"), SkidCapture::MaxClips));
		}
		else
		{
			const TArray<TSharedPtr<FJsonValue>>& ClipValues = ClipsField->AsArray();
			if (ClipValues.Num() > SkidCapture::MaxClips)
			{
				OutErrors.Add(FString::Printf(TEXT("clips must be a list of at most %d entries"), SkidCapture::MaxClips));
			}
			for (int32 Index = 0; Index < ClipValues.Num(); ++Index)
			{
				const TSharedPtr<FJsonObject> Clip = ClipValues[Index].IsValid() && ClipValues[Index]->Type == EJson::Object ? ClipValues[Index]->AsObject() : nullptr;
				if (!Clip.IsValid())
				{
					OutErrors.Add(FString::Printf(TEXT("clips[%d] must be an object"), Index));
					continue;
				}

				FSkidCaptureClip Entry;
				ReadEntryName(*Clip, TEXT("clips"), Index, EntryNames, OutErrors, Entry.Name);
				ReadCriterion(*Clip, TEXT("clips"), Index, OutErrors, Entry.Criterion);

				const bool bHaveFrames = ReadWhole(*Clip, TEXT("from_frame"), 0, SkidCapture::MaxFrameIndex, Entry.FromFrame) & ReadWhole(*Clip, TEXT("to_frame"), 0, SkidCapture::MaxFrameIndex, Entry.ToFrame);
				if (!bHaveFrames || Entry.ToFrame <= Entry.FromFrame)
				{
					OutErrors.Add(FString::Printf(TEXT("clips[%d] needs whole from_frame < to_frame"), Index));
				}
				else if (Entry.ToFrame - Entry.FromFrame > SkidCapture::MaxClipFrames)
				{
					OutErrors.Add(FString::Printf(TEXT("clips[%d] is longer than %d frames (8 seconds at 60 fps)"), Index, SkidCapture::MaxClipFrames));
				}

				Request.Clips.Add(Entry);
			}
		}
	}

	if (OutErrors.Num() > ErrorsAtStart)
	{
		return {};
	}
	return Request;
}
