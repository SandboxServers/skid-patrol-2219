// Skid Patrol 2219

#include "Misc/AutomationTest.h"
#include "Math/RandomStream.h"
#include "Capture/SkidCaptureRequest.h"
#include "Capture/SkidCaptureSchedule.h"
#include "Capture/SkidCaptureInputState.h"
#include "Capture/SkidCaptureWarmupGate.h"
#include "Capture/SkidFrameStepAudit.h"
#include "Capture/SkidSha256.h"
#include "Capture/SkidSimStateHasher.h"
#include "Capture/SkidGifWriter.h"
#include "Capture/SkidCaptureManifest.h"
#include "Capture/SkidCaptureConstants.h"
#include "SkidFixedStepClock.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include <cmath>
#include <limits>

#if WITH_DEV_AUTOMATION_TESTS

namespace SkidCaptureTests
{
	const TCHAR* TestMapPath = TEXT("/Game/Maps/Course/L_Harborline_Course");

	/** A JSON array of Count copies of Item. */
	FString JsonList(int32 Count, const FString& Item)
	{
		FString Out = TEXT("[");
		for (int32 Index = 0; Index < Count; ++Index)
		{
			if (Index > 0)
			{
				Out += TEXT(",");
			}
			Out += Item;
		}
		return Out + TEXT("]");
	}

	/** A JSON array of Count shots named s-0 .. s-(Count-1), each due at its own index. */
	FString NumberedShots(int32 Count)
	{
		FString Out = TEXT("[");
		for (int32 Index = 0; Index < Count; ++Index)
		{
			if (Index > 0)
			{
				Out += TEXT(",");
			}
			Out += FString::Printf(TEXT("{\"name\":\"s-%d\",\"criterion\":\"c\",\"at_frame\":%d}"), Index, Index);
		}
		return Out + TEXT("]");
	}

	FString BuildRequest(const FString& Map, const FString& Seed, const FString& Fps, const FString& Resolution, const FString& Shots, const FString& Extra = FString())
	{
		return FString::Printf(TEXT("{\"map\":\"%s\",\"seed\":%s,\"fixed_fps\":%s,\"resolution\":\"%s\",\"shots\":%s%s}"),
			*Map, *Seed, *Fps, *Resolution, *Shots, *Extra);
	}

	const FString DefaultShots = TEXT("[{\"name\":\"shot-a\",\"criterion\":\"skid on the dock\",\"at_frame\":10}]");

	FString ValidRequest(const FString& Extra = FString())
	{
		return BuildRequest(TestMapPath, TEXT("7"), TEXT("60"), TEXT("1280x720"), DefaultShots, Extra);
	}

	FSkidCaptureInput MakeInput(int32 Frame, ESkidCaptureAction Action, float Value = 1.f, int32 Index = 0)
	{
		FSkidCaptureInput Input;
		Input.Frame = Frame;
		Input.Action = Action;
		Input.Value = Value;
		Input.Index = Index;
		return Input;
	}

	FSkidCaptureWarmupGate::FSignals CleanSignals(double WallMs = 16.7)
	{
		FSkidCaptureWarmupGate::FSignals Signals;
		Signals.bLevelLoaded = true;
		Signals.bStreamingIdle = true;
		Signals.bNoPendingShaderCompiles = true;
		Signals.bNoPendingPsoCompiles = true;
		Signals.WallMs = WallMs;
		return Signals;
	}

	TArray<uint8> AsciiBytes(const FString& Text)
	{
		TArray<uint8> Out;
		for (const TCHAR C : Text)
		{
			Out.Add(static_cast<uint8>(C));
		}
		return Out;
	}

	TSharedPtr<FJsonObject> ParseJsonObject(const FString& Text)
	{
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<TCHAR>> Reader = TJsonReaderFactory<TCHAR>::Create(Text);
		FJsonSerializer::Deserialize(Reader, Root);
		return Root;
	}

	// ---- GIF reading: a block walker and a standard LZW decoder, written independently of the writer. ----

	struct FGifWalk
	{
		bool bOk = false;
		bool bNetscape = false;
		int32 GraphicControls = 0;
		int32 Descriptors = 0;
		TArray<uint16> Delays;
		TArray<uint8> MinCodeSizes;
		TArray<TArray<uint8>> Frames;
	};

	bool ReadSubBlocks(const TArray<uint8>& Gif, int32& Pos, TArray<uint8>& Out)
	{
		while (true)
		{
			if (Pos >= Gif.Num())
			{
				return false;
			}
			const int32 Size = Gif[Pos++];
			if (Size == 0)
			{
				return true;
			}
			if (Pos + Size > Gif.Num())
			{
				return false;
			}
			Out.Append(&Gif[Pos], Size);
			Pos += Size;
		}
	}

	FGifWalk WalkGif(const TArray<uint8>& Gif)
	{
		FGifWalk Walk;
		if (Gif.Num() < 13 || FMemory::Memcmp(Gif.GetData(), "GIF89a", 6) != 0)
		{
			return Walk;
		}
		const uint8 Packed = Gif[10];
		int32 Pos = 13;
		if (Packed & 0x80)
		{
			Pos += 3 * (1 << ((Packed & 7) + 1));
		}

		while (Pos < Gif.Num())
		{
			const uint8 Introducer = Gif[Pos++];
			if (Introducer == 0x3B)
			{
				Walk.bOk = (Pos == Gif.Num());
				return Walk;
			}
			if (Introducer == 0x21)
			{
				if (Pos >= Gif.Num())
				{
					return Walk;
				}
				const uint8 Label = Gif[Pos++];
				TArray<uint8> Data;
				if (!ReadSubBlocks(Gif, Pos, Data))
				{
					return Walk;
				}
				if (Label == 0xF9 && Data.Num() == 4)
				{
					++Walk.GraphicControls;
					Walk.Delays.Add(static_cast<uint16>(Data[1] | (Data[2] << 8)));
				}
				else if (Label == 0xFF && Data.Num() >= 11 && FMemory::Memcmp(Data.GetData(), "NETSCAPE2.0", 11) == 0)
				{
					Walk.bNetscape = true;
				}
			}
			else if (Introducer == 0x2C)
			{
				if (Pos + 10 > Gif.Num() || (Gif[Pos + 8] & 0x80))
				{
					return Walk;
				}
				Pos += 9;
				const uint8 MinCode = Gif[Pos++];
				TArray<uint8> Data;
				if (!ReadSubBlocks(Gif, Pos, Data))
				{
					return Walk;
				}
				++Walk.Descriptors;
				Walk.MinCodeSizes.Add(MinCode);
				Walk.Frames.Add(MoveTemp(Data));
			}
			else
			{
				return Walk;
			}
		}
		return Walk;
	}

	struct FLzwResult
	{
		TArray<uint8> Pixels;
		int32 Clears = 0;
		int32 MaxWidth = 0;
		bool bOk = false;
	};

	/** Standard GIF LZW decode: the table grows one entry per code after the first, and the width grows once the table is full at 2^width. */
	FLzwResult DecodeLzw(const TArray<uint8>& Data, int32 MinCodeSize, int32 PixelCount)
	{
		FLzwResult Result;
		const int32 ClearCode = 1 << MinCodeSize;
		const int32 EndCode = ClearCode + 1;

		TArray<int32> Prefix;
		TArray<uint8> Suffix;
		TArray<uint8> First;
		TArray<int32> Length;
		Prefix.SetNumZeroed(4096);
		Suffix.SetNumZeroed(4096);
		First.SetNumZeroed(4096);
		Length.SetNumZeroed(4096);
		for (int32 Index = 0; Index < ClearCode; ++Index)
		{
			Prefix[Index] = -1;
			Suffix[Index] = static_cast<uint8>(Index);
			First[Index] = static_cast<uint8>(Index);
			Length[Index] = 1;
		}

		int32 Avail = EndCode + 1;
		int32 Width = MinCodeSize + 1;
		int32 Prev = -1;
		uint32 Accumulator = 0;
		int32 Bits = 0;
		int32 Pos = 0;
		Result.MaxWidth = Width;

		while (Result.Pixels.Num() < PixelCount)
		{
			while (Bits < Width)
			{
				if (Pos >= Data.Num())
				{
					return Result;
				}
				Accumulator |= static_cast<uint32>(Data[Pos++]) << Bits;
				Bits += 8;
			}
			const int32 Code = static_cast<int32>(Accumulator & ((1u << Width) - 1));
			Accumulator >>= Width;
			Bits -= Width;
			Result.MaxWidth = FMath::Max(Result.MaxWidth, Width);

			if (Code == ClearCode)
			{
				++Result.Clears;
				Avail = EndCode + 1;
				Width = MinCodeSize + 1;
				Prev = -1;
				continue;
			}
			if (Code == EndCode)
			{
				break;
			}
			if (Prev == -1)
			{
				if (Code >= ClearCode)
				{
					return Result;
				}
				Result.Pixels.Add(static_cast<uint8>(Code));
				Prev = Code;
				continue;
			}

			uint8 FirstChar = 0;
			if (Code < Avail)
			{
				FirstChar = First[Code];
			}
			else if (Code == Avail)
			{
				FirstChar = First[Prev];
			}
			else
			{
				return Result;
			}

			if (Avail < 4096)
			{
				Prefix[Avail] = Prev;
				Suffix[Avail] = FirstChar;
				First[Avail] = First[Prev];
				Length[Avail] = Length[Prev] + 1;
				++Avail;
			}
			if (Avail >= (1 << Width) && Width < 12)
			{
				++Width;
			}

			const int32 Start = Result.Pixels.Num();
			const int32 Len = Length[Code];
			Result.Pixels.AddUninitialized(Len);
			int32 Cursor = Code;
			for (int32 Index = Len - 1; Index >= 0; --Index)
			{
				Result.Pixels[Start + Index] = Suffix[Cursor];
				Cursor = Prefix[Cursor];
			}
			Prev = Code;
		}

		Result.bOk = (Result.Pixels.Num() == PixelCount);
		return Result;
	}
}

// ---- Request parsing ----

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCaptureRequestParsesValid, "SkidPatrol.Core.Capture.Request.ParsesValid", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCaptureRequestParsesValid::RunTest(const FString& Parameters)
{
	using namespace SkidCaptureTests;

	// No scheme, no value on the first input, an unknown top-level key, 3 at_frame shots and 1 at_event shot, 1 clip.
	const FString Json = FString::Printf(TEXT("{\"map\":\"%s\",\"seed\":1234,\"fixed_fps\":60,\"resolution\":\"1280x720\",\"future_field\":1,")
											 TEXT("\"inputs\":[{\"frame\":3,\"action\":\"throttle.press\"},{\"frame\":5,\"action\":\"move.x\",\"value\":-0.5}],")
												 TEXT("\"shots\":[{\"name\":\"shot-a\",\"criterion\":\"skid on the dock\",\"at_frame\":10},")
													 TEXT("{\"name\":\"shot-b\",\"criterion\":\"the gate\",\"at_frame\":20},")
														 TEXT("{\"name\":\"shot-c\",\"criterion\":\"the rain\",\"at_frame\":30},")
															 TEXT("{\"name\":\"shot-d\",\"criterion\":\"the win\",\"at_event\":\"mission.won\"}],")
																 TEXT("\"clips\":[{\"name\":\"clip-a\",\"criterion\":\"the chase\",\"from_frame\":100,\"to_frame\":220}]}"),
		TestMapPath);
	TArray<FString> Errors;
	const TOptional<FSkidCaptureRequest> Parsed = FSkidCaptureRequest::Parse(Json, Errors);
	TestTrue(TEXT("a valid request parses"), Parsed.IsSet());
	TestEqual(TEXT("no errors for a valid request, unknown top-level key ignored"), Errors.Num(), 0);
	if (!Parsed.IsSet())
	{
		return true;
	}
	const FSkidCaptureRequest& Request = Parsed.GetValue();
	TestEqual(TEXT("map"), Request.Map, FString(TestMapPath));
	TestEqual(TEXT("seed"), Request.Seed, 1234);
	TestTrue(TEXT("scheme defaults to classic when omitted"), Request.Scheme == ESkidCaptureScheme::Classic);

	TestEqual(TEXT("two inputs"), Request.Inputs.Num(), 2);
	if (Request.Inputs.Num() == 2)
	{
		TestTrue(TEXT("first input is throttle.press, request order kept"), Request.Inputs[0].Action == ESkidCaptureAction::ThrottlePress && Request.Inputs[0].Frame == 3);
		TestTrue(TEXT("value defaults to 1 when omitted"), FMath::IsNearlyEqual(Request.Inputs[0].Value, 1.f));
		TestTrue(TEXT("second input is move.x"), Request.Inputs[1].Action == ESkidCaptureAction::MoveX && Request.Inputs[1].Frame == 5);
		TestTrue(TEXT("move value kept"), FMath::IsNearlyEqual(Request.Inputs[1].Value, -0.5f));
	}

	TestEqual(TEXT("four shots"), Request.Shots.Num(), 4);
	if (Request.Shots.Num() == 4)
	{
		TestTrue(TEXT("shot-a is at frame 10"), Request.Shots[0].AtFrame.IsSet() && Request.Shots[0].AtFrame.GetValue() == 10);
		TestTrue(TEXT("shot-b is at frame 20"), Request.Shots[1].AtFrame.IsSet() && Request.Shots[1].AtFrame.GetValue() == 20);
		TestTrue(TEXT("shot-c is at frame 30"), Request.Shots[2].AtFrame.IsSet() && Request.Shots[2].AtFrame.GetValue() == 30);
		TestFalse(TEXT("at_frame shots have no event"), Request.Shots[2].AtEvent.IsSet());
		TestFalse(TEXT("at_event shot has no frame"), Request.Shots[3].AtFrame.IsSet());
		TestTrue(TEXT("shot-d is at_event mission.won"), Request.Shots[3].AtEvent.IsSet() && Request.Shots[3].AtEvent.GetValue() == ESkidCaptureEvent::MissionWon);
	}

	TestEqual(TEXT("one clip"), Request.Clips.Num(), 1);
	TestEqual(TEXT("clip to_frame"), Request.Clips.Num() == 1 ? Request.Clips[0].ToFrame : -1, 220);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCaptureRequestParsesModernScheme, "SkidPatrol.Core.Capture.Request.ParsesModernScheme", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCaptureRequestParsesModernScheme::RunTest(const FString& Parameters)
{
	using namespace SkidCaptureTests;
	TArray<FString> Errors;
	const TOptional<FSkidCaptureRequest> Parsed = FSkidCaptureRequest::Parse(ValidRequest(TEXT(",\"scheme\":\"modern\"")), Errors);
	TestEqual(TEXT("no errors for an explicit modern scheme"), Errors.Num(), 0);
	TestTrue(TEXT("scheme is modern"), Parsed.IsSet() && Parsed.GetValue().Scheme == ESkidCaptureScheme::Modern);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCaptureRequestMirrorsContract, "SkidPatrol.Core.Capture.Request.MirrorsContract", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCaptureRequestMirrorsContract::RunTest(const FString& Parameters)
{
	using namespace SkidCaptureTests;
	struct FBadCase
	{
		const TCHAR* Label;
		FString Json;
	};

	const FString Shot = TEXT("[{\"name\":\"shot-a\",\"criterion\":\"c\",\"at_frame\":10}]");
	TArray<FBadCase> Cases;
	Cases.Add({TEXT("map outside /Game/"), BuildRequest(TEXT("/Maps/L_Course"), TEXT("7"), TEXT("60"), TEXT("1280x720"), Shot)});
	Cases.Add({TEXT("empty map tail"), BuildRequest(TEXT("/Game/"), TEXT("7"), TEXT("60"), TEXT("1280x720"), Shot)});
	Cases.Add({TEXT("map with a dash"), BuildRequest(TEXT("/Game/Maps/a-b"), TEXT("7"), TEXT("60"), TEXT("1280x720"), Shot)});
	Cases.Add({TEXT("map tail of 181"), BuildRequest(FString(TEXT("/Game/")) + FString::ChrN(181, TEXT('a')), TEXT("7"), TEXT("60"), TEXT("1280x720"), Shot)});
	Cases.Add({TEXT("seed -1"), BuildRequest(TestMapPath, TEXT("-1"), TEXT("60"), TEXT("1280x720"), Shot)});
	Cases.Add({TEXT("seed 2147483648"), BuildRequest(TestMapPath, TEXT("2147483648"), TEXT("60"), TEXT("1280x720"), Shot)});
	Cases.Add({TEXT("seed 1.5"), BuildRequest(TestMapPath, TEXT("1.5"), TEXT("60"), TEXT("1280x720"), Shot)});
	Cases.Add({TEXT("seed as a string"), BuildRequest(TestMapPath, TEXT("\"7\""), TEXT("60"), TEXT("1280x720"), Shot)});
	Cases.Add({TEXT("fixed_fps 30"), BuildRequest(TestMapPath, TEXT("7"), TEXT("30"), TEXT("1280x720"), Shot)});
	Cases.Add({TEXT("resolution 1920x1080"), BuildRequest(TestMapPath, TEXT("7"), TEXT("60"), TEXT("1920x1080"), Shot)});
	Cases.Add({TEXT("unknown scheme"), BuildRequest(TestMapPath, TEXT("7"), TEXT("60"), TEXT("1280x720"), Shot, TEXT(",\"scheme\":\"warp\""))});
	Cases.Add({TEXT("no shots"), BuildRequest(TestMapPath, TEXT("7"), TEXT("60"), TEXT("1280x720"), TEXT("[]"))});
	Cases.Add({TEXT("25 shots"), BuildRequest(TestMapPath, TEXT("7"), TEXT("60"), TEXT("1280x720"), NumberedShots(25))});
	Cases.Add({TEXT("shot name Bad_Name"), BuildRequest(TestMapPath, TEXT("7"), TEXT("60"), TEXT("1280x720"), TEXT("[{\"name\":\"Bad_Name\",\"criterion\":\"c\",\"at_frame\":1}]"))});
	Cases.Add({TEXT("shot name of 41"), BuildRequest(TestMapPath, TEXT("7"), TEXT("60"), TEXT("1280x720"), FString(TEXT("[{\"name\":\"")) + FString::ChrN(41, TEXT('a')) + TEXT("\",\"criterion\":\"c\",\"at_frame\":1}]"))});
	Cases.Add({TEXT("empty criterion"), BuildRequest(TestMapPath, TEXT("7"), TEXT("60"), TEXT("1280x720"), TEXT("[{\"name\":\"shot-a\",\"criterion\":\"\",\"at_frame\":1}]"))});
	Cases.Add({TEXT("criterion of 401"), BuildRequest(TestMapPath, TEXT("7"), TEXT("60"), TEXT("1280x720"), FString(TEXT("[{\"name\":\"shot-a\",\"criterion\":\"")) + FString::ChrN(401, TEXT('c')) + TEXT("\",\"at_frame\":1}]"))});
	Cases.Add({TEXT("both at_frame and at_event"), BuildRequest(TestMapPath, TEXT("7"), TEXT("60"), TEXT("1280x720"), TEXT("[{\"name\":\"shot-a\",\"criterion\":\"c\",\"at_frame\":1,\"at_event\":\"mission.won\"}]"))});
	Cases.Add({TEXT("at_frame 1.5"), BuildRequest(TestMapPath, TEXT("7"), TEXT("60"), TEXT("1280x720"), TEXT("[{\"name\":\"shot-a\",\"criterion\":\"c\",\"at_frame\":1.5}]"))});
	Cases.Add({TEXT("unknown event"), BuildRequest(TestMapPath, TEXT("7"), TEXT("60"), TEXT("1280x720"), TEXT("[{\"name\":\"shot-a\",\"criterion\":\"c\",\"at_event\":\"boss.dead\"}]"))});
	Cases.Add({TEXT("three clips"), BuildRequest(TestMapPath, TEXT("7"), TEXT("60"), TEXT("1280x720"), Shot, TEXT(",\"clips\":[{\"name\":\"c-0\",\"criterion\":\"c\",\"from_frame\":0,\"to_frame\":10},{\"name\":\"c-1\",\"criterion\":\"c\",\"from_frame\":0,\"to_frame\":10},{\"name\":\"c-2\",\"criterion\":\"c\",\"from_frame\":0,\"to_frame\":10}]"))});
	Cases.Add({TEXT("clip from equals to"), BuildRequest(TestMapPath, TEXT("7"), TEXT("60"), TEXT("1280x720"), Shot, TEXT(",\"clips\":[{\"name\":\"clip-a\",\"criterion\":\"c\",\"from_frame\":50,\"to_frame\":50}]"))});
	Cases.Add({TEXT("clip of 481 frames"), BuildRequest(TestMapPath, TEXT("7"), TEXT("60"), TEXT("1280x720"), Shot, TEXT(",\"clips\":[{\"name\":\"clip-a\",\"criterion\":\"c\",\"from_frame\":0,\"to_frame\":481}]"))});
	Cases.Add({TEXT("2001 inputs"), BuildRequest(TestMapPath, TEXT("7"), TEXT("60"), TEXT("1280x720"), Shot, TEXT(",\"inputs\":") + JsonList(2001, TEXT("{\"frame\":0,\"action\":\"fire.press\"}")))});
	Cases.Add({TEXT("unknown action"), BuildRequest(TestMapPath, TEXT("7"), TEXT("60"), TEXT("1280x720"), Shot, TEXT(",\"inputs\":[{\"frame\":0,\"action\":\"warp.press\"}]"))});
	Cases.Add({TEXT("input frame -1"), BuildRequest(TestMapPath, TEXT("7"), TEXT("60"), TEXT("1280x720"), Shot, TEXT(",\"inputs\":[{\"frame\":-1,\"action\":\"fire.press\"}]"))});
	Cases.Add({TEXT("shot and clip share a name"), BuildRequest(TestMapPath, TEXT("7"), TEXT("60"), TEXT("1280x720"), TEXT("[{\"name\":\"x\",\"criterion\":\"c\",\"at_frame\":1}]"), TEXT(",\"clips\":[{\"name\":\"x\",\"criterion\":\"c\",\"from_frame\":0,\"to_frame\":10}]"))});
	Cases.Add({TEXT("shot without a criterion"), BuildRequest(TestMapPath, TEXT("7"), TEXT("60"), TEXT("1280x720"), TEXT("[{\"name\":\"shot-a\",\"at_frame\":1}]"))});

	for (const FBadCase& Case : Cases)
	{
		TArray<FString> Errors;
		const TOptional<FSkidCaptureRequest> Parsed = FSkidCaptureRequest::Parse(Case.Json, Errors);
		TestFalse(FString::Printf(TEXT("rejects: %s"), Case.Label), Parsed.IsSet());
		TestTrue(FString::Printf(TEXT("names the fault: %s"), Case.Label), Errors.Num() > 0);
	}

	// Three faults at once: every one is reported, not just the first.
	TArray<FString> Errors;
	const TOptional<FSkidCaptureRequest> Parsed = FSkidCaptureRequest::Parse(BuildRequest(TEXT("/Maps/x"), TEXT("-1"), TEXT("30"), TEXT("bad"), Shot), Errors);
	TestFalse(TEXT("three faults reject the request"), Parsed.IsSet());
	TestTrue(TEXT("three faults give at least three errors"), Errors.Num() >= 3);

	// The limits themselves are allowed.
	TArray<FString> LimitErrors;
	const TOptional<FSkidCaptureRequest> AtLimit = FSkidCaptureRequest::Parse(
		ValidRequest(TEXT(",\"clips\":[{\"name\":\"clip-a\",\"criterion\":\"c\",\"from_frame\":0,\"to_frame\":480}]")), LimitErrors);
	TestTrue(TEXT("a 480-frame clip (8 seconds) is accepted"), AtLimit.IsSet());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCaptureRequestUnknownActionNamed, "SkidPatrol.Core.Capture.Request.UnknownActionNamed", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCaptureRequestUnknownActionNamed::RunTest(const FString& Parameters)
{
	using namespace SkidCaptureTests;
	const FString Json = ValidRequest(TEXT(",\"inputs\":[{\"frame\":0,\"action\":\"throttle.press\"},{\"frame\":1,\"action\":\"fire.press\"},{\"frame\":2,\"action\":\"boost.press\"},{\"frame\":3,\"action\":\"warp.press\"}]"));
	TArray<FString> Errors;
	TestFalse(TEXT("unknown action rejects the request"), FSkidCaptureRequest::Parse(Json, Errors).IsSet());
	TestTrue(TEXT("error names the action and its index exactly"), Errors.Contains(TEXT("unknown action \"warp.press\" at inputs[3]")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCaptureRequestUnknownEventNamed, "SkidPatrol.Core.Capture.Request.UnknownEventNamed", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCaptureRequestUnknownEventNamed::RunTest(const FString& Parameters)
{
	using namespace SkidCaptureTests;
	const FString Json = BuildRequest(TestMapPath, TEXT("7"), TEXT("60"), TEXT("1280x720"), TEXT("[{\"name\":\"shot-x\",\"criterion\":\"c\",\"at_event\":\"boss.dead\"}]"));
	TArray<FString> Errors;
	TestFalse(TEXT("unknown event rejects the request"), FSkidCaptureRequest::Parse(Json, Errors).IsSet());
	bool bNamed = false;
	for (const FString& Error : Errors)
	{
		bNamed |= Error.Contains(TEXT("boss.dead")) && Error.Contains(TEXT("shot-x"));
	}
	TestTrue(TEXT("error names the event and the shot"), bNamed);
	return true;
}

// ---- Schedule ----

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCaptureScheduleInputsByFrame, "SkidPatrol.Core.Capture.Schedule.InputsByFrame", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCaptureScheduleInputsByFrame::RunTest(const FString& Parameters)
{
	using namespace SkidCaptureTests;
	FSkidCaptureRequest Request;
	Request.Inputs.Add(MakeInput(5, ESkidCaptureAction::ThrottlePress, 1.f, 0));
	Request.Inputs.Add(MakeInput(2, ESkidCaptureAction::ReversePress, 1.f, 1));
	Request.Inputs.Add(MakeInput(5, ESkidCaptureAction::ThrottleRelease, 1.f, 2));
	const FSkidCaptureSchedule Schedule(Request);

	const FSkidCaptureFrameWork Frame5 = Schedule.ForFrame(5);
	TestEqual(TEXT("two inputs on frame 5"), Frame5.Inputs.Num(), 2);
	TestTrue(TEXT("same-frame inputs keep request order"), Frame5.Inputs.Num() == 2 && Frame5.Inputs[0].Action == ESkidCaptureAction::ThrottlePress && Frame5.Inputs[1].Action == ESkidCaptureAction::ThrottleRelease);
	TestEqual(TEXT("one input on frame 2"), Schedule.ForFrame(2).Inputs.Num(), 1);
	TestEqual(TEXT("no input on frame 3"), Schedule.ForFrame(3).Inputs.Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCaptureScheduleShotAtFrameEnd, "SkidPatrol.Core.Capture.Schedule.ShotAtFrameEnd", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCaptureScheduleShotAtFrameEnd::RunTest(const FString& Parameters)
{
	FSkidCaptureRequest Request;
	FSkidCaptureShot Shot;
	Shot.Name = TEXT("shot-a");
	Shot.Criterion = TEXT("c");
	Shot.AtFrame = 42;
	Request.Shots.Add(Shot);
	const FSkidCaptureSchedule Schedule(Request);

	TestTrue(TEXT("shot is due at the end of frame 42"), Schedule.ForFrame(42).ShotsAtEnd.Contains(TEXT("shot-a")));
	TestFalse(TEXT("not due on frame 41"), Schedule.ForFrame(41).ShotsAtEnd.Contains(TEXT("shot-a")));
	TestFalse(TEXT("not due on frame 43"), Schedule.ForFrame(43).ShotsAtEnd.Contains(TEXT("shot-a")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCaptureScheduleClipEveryFifthFrame, "SkidPatrol.Core.Capture.Schedule.ClipEveryFifthFrame", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCaptureScheduleClipEveryFifthFrame::RunTest(const FString& Parameters)
{
	FSkidCaptureRequest Request;
	FSkidCaptureClip Clip;
	Clip.Name = TEXT("clip-a");
	Clip.Criterion = TEXT("c");
	Clip.FromFrame = 100;
	Clip.ToFrame = 220;
	Request.Clips.Add(Clip);
	const FSkidCaptureSchedule Schedule(Request);

	int32 Samples = 0;
	for (int32 Frame = 0; Frame <= 300; ++Frame)
	{
		Samples += Schedule.ForFrame(Frame).bClipSample ? 1 : 0;
	}
	TestEqual(TEXT("frames 100..220 every fifth frame give 25 samples"), Samples, 25);
	TestTrue(TEXT("frame 100 samples the clip"), Schedule.ForFrame(100).ClipNames.Contains(TEXT("clip-a")));
	TestFalse(TEXT("frame 101 is not sampled"), Schedule.ForFrame(101).bClipSample);
	TestTrue(TEXT("frame 220 is the last sample"), Schedule.ForFrame(220).bClipSample);
	TestFalse(TEXT("frame 225 is past the clip"), Schedule.ForFrame(225).bClipSample);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCaptureScheduleFrameLimit, "SkidPatrol.Core.Capture.Schedule.FrameLimit", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCaptureScheduleFrameLimit::RunTest(const FString& Parameters)
{
	using namespace SkidCaptureTests;
	FSkidCaptureRequest Far;
	Far.Inputs.Add(MakeInput(10000, ESkidCaptureAction::FirePress));
	TestEqual(TEXT("a late input is capped at the hard frame cap"), FSkidCaptureSchedule(Far).GetLastFrame(), 3600);

	FSkidCaptureRequest Near;
	Near.Inputs.Add(MakeInput(100, ESkidCaptureAction::FirePress));
	TestEqual(TEXT("last input plus 60 frames of padding"), FSkidCaptureSchedule(Near).GetLastFrame(), 160);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCaptureScheduleEventShotResolves, "SkidPatrol.Core.Capture.Schedule.EventShotResolves", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCaptureScheduleEventShotResolves::RunTest(const FString& Parameters)
{
	FSkidCaptureRequest Request;
	FSkidCaptureShot Shot;
	Shot.Name = TEXT("win-shot");
	Shot.Criterion = TEXT("c");
	Shot.AtEvent = ESkidCaptureEvent::MissionWon;
	Request.Shots.Add(Shot);
	FSkidCaptureSchedule Schedule(Request);

	TestTrue(TEXT("waits for mission.won"), Schedule.GetPendingEventShots(ESkidCaptureEvent::MissionWon).Contains(TEXT("win-shot")));
	TestFalse(TEXT("not waiting for mission.failed"), Schedule.GetPendingEventShots(ESkidCaptureEvent::MissionFailed).Contains(TEXT("win-shot")));
	TestTrue(TEXT("reported unresolved until the event"), Schedule.GetUnresolvedEventShots().Contains(TEXT("win-shot")));

	Schedule.ResolveEvent(ESkidCaptureEvent::MissionWon, 500);
	TestTrue(TEXT("due at the end of the resolving frame"), Schedule.ForFrame(500).ShotsAtEnd.Contains(TEXT("win-shot")));
	TestFalse(TEXT("not due before it resolved"), Schedule.ForFrame(499).ShotsAtEnd.Contains(TEXT("win-shot")));
	TestEqual(TEXT("nothing pending once resolved"), Schedule.GetPendingEventShots(ESkidCaptureEvent::MissionWon).Num(), 0);
	TestEqual(TEXT("nothing unresolved once resolved"), Schedule.GetUnresolvedEventShots().Num(), 0);

	// Fires once: a second resolve does nothing.
	Schedule.ResolveEvent(ESkidCaptureEvent::MissionWon, 600);
	TestFalse(TEXT("a second resolve does not fire again"), Schedule.ForFrame(600).ShotsAtEnd.Contains(TEXT("win-shot")));
	TestTrue(TEXT("the first resolve frame stands"), Schedule.ForFrame(500).ShotsAtEnd.Contains(TEXT("win-shot")));
	return true;
}

// ---- Input state ----

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCaptureInputPressHoldsUntilRelease, "SkidPatrol.Core.Capture.Input.PressHoldsUntilRelease", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCaptureInputPressHoldsUntilRelease::RunTest(const FString& Parameters)
{
	using namespace SkidCaptureTests;
	FSkidCaptureInputState State;
	State.Apply(MakeInput(0, ESkidCaptureAction::ThrottlePress));
	for (int32 Frame = 0; Frame < 10; ++Frame)
	{
		TestTrue(FString::Printf(TEXT("throttle held on frame %d"), Frame), FMath::IsNearlyEqual(State.Snapshot().Throttle, 1.f));
	}
	State.Apply(MakeInput(10, ESkidCaptureAction::ThrottleRelease));
	TestTrue(TEXT("throttle released"), FMath::IsNearlyZero(State.Snapshot().Throttle));

	State.Apply(MakeInput(11, ESkidCaptureAction::BoostPress));
	TestTrue(TEXT("boost held"), State.Snapshot().bBoost);
	TestTrue(TEXT("boost still held next frame"), State.Snapshot().bBoost);
	State.Apply(MakeInput(12, ESkidCaptureAction::BoostRelease));
	TestFalse(TEXT("boost released"), State.Snapshot().bBoost);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCaptureInputResetAndReleaseAllClear, "SkidPatrol.Core.Capture.Input.ResetAndReleaseAllClear", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCaptureInputResetAndReleaseAllClear::RunTest(const FString& Parameters)
{
	using namespace SkidCaptureTests;
	FSkidCaptureInputState State;
	State.Apply(MakeInput(0, ESkidCaptureAction::ThrottlePress));
	State.Apply(MakeInput(0, ESkidCaptureAction::FirePress));
	State.Apply(MakeInput(0, ESkidCaptureAction::MoveX, -0.75f));

	State.Apply(MakeInput(1, ESkidCaptureAction::Reset));
	FSkidCaptureInputSnapshot AfterReset = State.Snapshot();
	TestTrue(TEXT("reset clears throttle"), FMath::IsNearlyZero(AfterReset.Throttle));
	TestFalse(TEXT("reset clears fire"), AfterReset.bFire);
	TestTrue(TEXT("reset clears move"), FMath::IsNearlyZero(AfterReset.Move.X));
	TestTrue(TEXT("reset sets the edge on its frame"), AfterReset.bResetEdge);
	TestFalse(TEXT("the edge is consumed the next frame"), State.Snapshot().bResetEdge);

	State.Apply(MakeInput(2, ESkidCaptureAction::FirePress));
	State.Apply(MakeInput(2, ESkidCaptureAction::ReleaseAll));
	const FSkidCaptureInputSnapshot AfterReleaseAll = State.Snapshot();
	TestFalse(TEXT("release_all clears fire"), AfterReleaseAll.bFire);
	TestFalse(TEXT("release_all sets no reset edge"), AfterReleaseAll.bResetEdge);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCaptureInputOpposingPressesCancel, "SkidPatrol.Core.Capture.Input.OpposingPressesCancel", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCaptureInputOpposingPressesCancel::RunTest(const FString& Parameters)
{
	using namespace SkidCaptureTests;
	FSkidCaptureInputState State;
	State.Apply(MakeInput(0, ESkidCaptureAction::ThrottlePress));
	State.Apply(MakeInput(0, ESkidCaptureAction::ReversePress));
	TestTrue(TEXT("throttle and reverse cancel"), FMath::IsNearlyZero(State.Snapshot().Throttle));

	State.Apply(MakeInput(1, ESkidCaptureAction::SteerLeftPress));
	State.Apply(MakeInput(1, ESkidCaptureAction::SteerRightPress));
	TestTrue(TEXT("steer left and right cancel"), FMath::IsNearlyZero(State.Snapshot().Steer));

	State.Apply(MakeInput(2, ESkidCaptureAction::SteerRightRelease));
	State.Apply(MakeInput(2, ESkidCaptureAction::SteerLeftPress, 0.5f));
	TestTrue(TEXT("a single steer press reads as negative"), FMath::IsNearlyEqual(State.Snapshot().Steer, -0.5f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCaptureInputAxisHoldsLastValue, "SkidPatrol.Core.Capture.Input.AxisHoldsLastValue", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCaptureInputAxisHoldsLastValue::RunTest(const FString& Parameters)
{
	using namespace SkidCaptureTests;
	FSkidCaptureInputState State;
	State.Apply(MakeInput(0, ESkidCaptureAction::MoveX, 0.5f));
	for (int32 Frame = 1; Frame < 6; ++Frame)
	{
		TestTrue(FString::Printf(TEXT("move.x holds 0.5 on frame %d"), Frame), FMath::IsNearlyEqual(State.Snapshot().Move.X, 0.5f));
	}
	State.Apply(MakeInput(6, ESkidCaptureAction::MoveX, -2.f));
	TestTrue(TEXT("axis values are clamped to -1"), FMath::IsNearlyEqual(State.Snapshot().Move.X, -1.f));
	return true;
}

// ---- Warm-up gate ----

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCaptureWarmupMinFrames, "SkidPatrol.Core.Capture.Warmup.MinFrames", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCaptureWarmupMinFrames::RunTest(const FString& Parameters)
{
	using namespace SkidCaptureTests;
	FSkidCaptureWarmupGate Gate;
	for (int32 Tick = 1; Tick <= 120; ++Tick)
	{
		TestFalse(FString::Printf(TEXT("tick %d is still warm-up"), Tick), Gate.Tick(CleanSignals()));
	}
	TestEqual(TEXT("120 closed ticks count as warm-up"), Gate.GetWarmupFrames(), 120);
	TestTrue(TEXT("tick 121 opens the gate"), Gate.Tick(CleanSignals()));
	TestTrue(TEXT("the gate stays open"), Gate.IsOpen());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCaptureWarmupWaitsForEachSignal, "SkidPatrol.Core.Capture.Warmup.WaitsForEachSignal", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCaptureWarmupWaitsForEachSignal::RunTest(const FString& Parameters)
{
	using namespace SkidCaptureTests;
	const TArray<TFunction<void(FSkidCaptureWarmupGate::FSignals&)>> Busy = {
		[](FSkidCaptureWarmupGate::FSignals& S)
		{ S.bLevelLoaded = false; },
		[](FSkidCaptureWarmupGate::FSignals& S)
		{ S.bStreamingIdle = false; },
		[](FSkidCaptureWarmupGate::FSignals& S)
		{ S.bNoPendingShaderCompiles = false; },
		[](FSkidCaptureWarmupGate::FSignals& S)
		{ S.bNoPendingPsoCompiles = false; },
	};
	const TCHAR* Names[] = {TEXT("level loaded"), TEXT("streaming idle"), TEXT("shader compiles"), TEXT("PSO compiles")};

	for (int32 Which = 0; Which < Busy.Num(); ++Which)
	{
		FSkidCaptureWarmupGate Gate;
		FSkidCaptureWarmupGate::FSignals Signals = CleanSignals();
		Busy[Which](Signals);
		for (int32 Tick = 1; Tick <= 300; ++Tick)
		{
			if (Gate.Tick(Signals))
			{
				AddError(FString::Printf(TEXT("opened while %s was busy on tick %d"), Names[Which], Tick));
				break;
			}
		}
		TestFalse(FString::Printf(TEXT("stays closed while %s is busy"), Names[Which]), Gate.IsOpen());
		TestTrue(FString::Printf(TEXT("opens on tick 301 once %s is idle"), Names[Which]), Gate.Tick(CleanSignals()));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCaptureWarmupLongFirstFrame, "SkidPatrol.Core.Capture.Warmup.LongFirstFrame", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCaptureWarmupLongFirstFrame::RunTest(const FString& Parameters)
{
	using namespace SkidCaptureTests;
	FSkidCaptureWarmupGate Gate;
	for (int32 Tick = 1; Tick <= 120; ++Tick)
	{
		Gate.Tick(CleanSignals());
	}
	TestFalse(TEXT("a 300 ms tick cannot open the gate"), Gate.Tick(CleanSignals(300.0)));
	TestEqual(TEXT("that tick is counted as warm-up"), Gate.GetWarmupFrames(), 121);
	TestTrue(TEXT("the next short tick opens the gate"), Gate.Tick(CleanSignals(10.0)));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCaptureWarmupHitchFlagsNotAborts, "SkidPatrol.Core.Capture.Warmup.HitchFlagsNotAborts", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCaptureWarmupHitchFlagsNotAborts::RunTest(const FString& Parameters)
{
	using namespace SkidCaptureTests;
	FSkidCaptureWarmupGate Gate;
	Gate.NoteGameplayWall(240.0);
	TestFalse(TEXT("240 ms is under the 250 ms hitch line"), Gate.HadHitch());
	Gate.NoteGameplayWall(260.0);
	TestTrue(TEXT("260 ms sets the hitch flag"), Gate.HadHitch());

	// A hitch after opening flags the capture but does not close the gate.
	FSkidCaptureWarmupGate Opened;
	for (int32 Tick = 1; Tick <= 121; ++Tick)
	{
		Opened.Tick(CleanSignals());
	}
	Opened.NoteGameplayWall(900.0);
	TestTrue(TEXT("a hitch does not close an open gate"), Opened.IsOpen());
	TestTrue(TEXT("the open gate keeps ticking open"), Opened.Tick(CleanSignals()));
	TestTrue(TEXT("the hitch is still flagged"), Opened.HadHitch());

	// A custom hitch line is honoured.
	FSkidCaptureWarmupGate::FConfig Config;
	Config.HitchMs = 100.0;
	FSkidCaptureWarmupGate Custom(Config);
	Custom.NoteGameplayWall(120.0);
	TestTrue(TEXT("120 ms is a hitch against a 100 ms line"), Custom.HadHitch());
	return true;
}

// ---- Frame step audit ----

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCaptureStepAuditTwoStepsPerFrame, "SkidPatrol.Core.Capture.StepAudit.TwoStepsPerFrame", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCaptureStepAuditTwoStepsPerFrame::RunTest(const FString& Parameters)
{
	FSkidFixedStepClock Clock;
	FSkidFrameStepAudit Audit;
	for (int32 Frame = 0; Frame < 600; ++Frame)
	{
		const int32 Steps = Clock.Advance(1.0 / 60.0);
		TestTrue(FString::Printf(TEXT("frame %d passes the audit"), Frame), Audit.Check(Frame, Steps, Clock));
	}
	TestFalse(TEXT("no failure recorded"), Audit.HasFailed());
	TestEqual(TEXT("600 frames at 60 fps are 1200 steps"), Clock.GetTotalSteps(), static_cast<int64>(1200));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCaptureStepAuditFailsOnClampOrWrongCount, "SkidPatrol.Core.Capture.StepAudit.FailsOnClampOrWrongCount", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCaptureStepAuditFailsOnClampOrWrongCount::RunTest(const FString& Parameters)
{
	// A half-second frame clamps to 30 steps.
	FSkidFixedStepClock Clamped;
	const int32 ClampedSteps = Clamped.Advance(0.5);
	FSkidFrameStepAudit WrongCount;
	TestFalse(TEXT("a clamped frame fails the audit"), WrongCount.Check(0, ClampedSteps, Clamped));
	TestTrue(TEXT("the error says how many steps ran"), WrongCount.GetError().Contains(TEXT("ran 30 steps")));

	// A clamp that is hidden by a correct step count is still a failure.
	FSkidFrameStepAudit Discarded;
	TestFalse(TEXT("a clamped clock fails even with a step count of two"), Discarded.Check(0, 2, Clamped));
	TestTrue(TEXT("the error says time was discarded"), Discarded.GetError().Contains(TEXT("discarded")));

	// One step is also a failure.
	FSkidFixedStepClock OneStep;
	const int32 Steps = OneStep.Advance(1.0 / 120.0);
	FSkidFrameStepAudit Short;
	TestFalse(TEXT("one step fails the audit"), Short.Check(3, Steps, OneStep));
	TestTrue(TEXT("the error names the frame and the step count"), Short.GetError().Contains(TEXT("ran 1 steps")) && Short.GetError().Contains(TEXT("frame 3")));

	// The first error latches: a later clean frame does not clear it or replace it.
	FSkidFixedStepClock Clean;
	Clean.Advance(1.0 / 60.0);
	const FString FirstError = Short.GetError();
	TestFalse(TEXT("a later clean frame still reports failure"), Short.Check(4, 2, Clean));
	TestEqual(TEXT("the first error is kept"), Short.GetError(), FirstError);
	return true;
}

// ---- SHA-256 ----

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCaptureSha256KnownVectors, "SkidPatrol.Core.Capture.Sha256.KnownVectors", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCaptureSha256KnownVectors::RunTest(const FString& Parameters)
{
	using namespace SkidCaptureTests;
	// Values from FIPS 180-4 and checked against Node 22 crypto.
	TArray<uint8> Empty;
	TestEqual(TEXT("empty message"), FSkidSha256::HexOf(Empty), FString(TEXT("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855")));
	TestEqual(TEXT("abc"), FSkidSha256::HexOf(AsciiBytes(TEXT("abc"))), FString(TEXT("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad")));
	TestEqual(TEXT("448-bit two-block message"),
		FSkidSha256::HexOf(AsciiBytes(TEXT("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq"))),
		FString(TEXT("248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCaptureSha256BlockBoundaries, "SkidPatrol.Core.Capture.Sha256.BlockBoundaries", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCaptureSha256BlockBoundaries::RunTest(const FString& Parameters)
{
	using namespace SkidCaptureTests;
	for (const int32 Length : {55, 56, 63, 64, 65, 119})
	{
		TArray<uint8> Data;
		for (int32 Index = 0; Index < Length; ++Index)
		{
			Data.Add(static_cast<uint8>(Index * 7 + 3));
		}
		const FString OneShot = FSkidSha256::HexOf(Data);

		FSkidSha256 ByteByByte;
		for (int32 Index = 0; Index < Length; ++Index)
		{
			ByteByByte.Update(TConstArrayView<uint8>(&Data[Index], 1));
		}

		FSkidSha256 SevenByte;
		for (int32 Pos = 0; Pos < Length; Pos += 7)
		{
			SevenByte.Update(TConstArrayView<uint8>(&Data[Pos], FMath::Min(7, Length - Pos)));
		}

		TestEqual(FString::Printf(TEXT("%d bytes: byte-by-byte matches one-shot"), Length), ByteByByte.FinalizeHex(), OneShot);
		TestEqual(FString::Printf(TEXT("%d bytes: 7-byte chunks match one-shot"), Length), SevenByte.FinalizeHex(), OneShot);
	}

	// Padding edge cases: 55 bytes fits one block with the length; 56 needs a second block.
	TArray<uint8> A55;
	A55.Init(0x61, 55);
	TArray<uint8> A56;
	A56.Init(0x61, 56);
	TestEqual(TEXT("55 x 'a' (Node 22)"), FSkidSha256::HexOf(A55), FString(TEXT("9f4390f8d30c2dd92ec9f095b65e2b9ae9b0a925a5258e241c9f1e910f734318")));
	TestEqual(TEXT("56 x 'a' (Node 22)"), FSkidSha256::HexOf(A56), FString(TEXT("b35439a4ac6f0948b6d6f9e3c6af0f5f590ce20f1bde7090ef7970686ec6738a")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCaptureSha256OneMillionA, "SkidPatrol.Core.Capture.Sha256.OneMillionA", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCaptureSha256OneMillionA::RunTest(const FString& Parameters)
{
	TArray<uint8> Million;
	Million.Init(0x61, 1000000);
	TestEqual(TEXT("one million 'a' (FIPS 180-4 vector)"), FSkidSha256::HexOf(Million), FString(TEXT("cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0")));
	return true;
}

// ---- Simulation state hash ----

namespace SkidCaptureTests
{
	FSkidSimStateHasher BaseHasher()
	{
		FSkidSimStateHasher Hasher;
		Hasher.AddSkid(FVector(100.0, 200.0, 50.0), FVector(0.0, 0.0, 0.0), 45.0f, 0.5f, 0.25f);
		Hasher.AddSteps(1200);
		return Hasher;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCaptureSimHashQuantised, "SkidPatrol.Core.Capture.SimHash.Quantised", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCaptureSimHashQuantised::RunTest(const FString& Parameters)
{
	using namespace SkidCaptureTests;
	const FString Base = BaseHasher().HexDigest();

	// Sub-millimetre change (1e-4 cm) and one ULP do not change the digest.
	FSkidSimStateHasher Tiny;
	Tiny.AddSkid(FVector(100.0 + 1e-4, 200.0, 50.0), FVector(0.0, 0.0, 0.0), 45.0f, 0.5f, 0.25f);
	Tiny.AddSteps(1200);
	TestEqual(TEXT("1e-4 cm does not change the digest"), Tiny.HexDigest(), Base);

	FSkidSimStateHasher Ulp;
	Ulp.AddSkid(FVector(std::nextafter(100.0, 1000.0), 200.0, 50.0), FVector(0.0, 0.0, 0.0), 45.0f, 0.5f, 0.25f);
	Ulp.AddSteps(1200);
	TestEqual(TEXT("one ULP does not change the digest"), Ulp.HexDigest(), Base);

	// One millimetre does.
	FSkidSimStateHasher Mm;
	Mm.AddSkid(FVector(100.1, 200.0, 50.0), FVector(0.0, 0.0, 0.0), 45.0f, 0.5f, 0.25f);
	Mm.AddSteps(1200);
	TestNotEqual(TEXT("1 mm changes the digest"), Mm.HexDigest(), Base);

	// 0.01 degree does.
	FSkidSimStateHasher Angle;
	Angle.AddSkid(FVector(100.0, 200.0, 50.0), FVector(0.0, 0.0, 0.0), 45.01f, 0.5f, 0.25f);
	Angle.AddSteps(1200);
	TestNotEqual(TEXT("0.01 degree changes the digest"), Angle.HexDigest(), Base);

	// Headings wrap: 359.999 rounds to 360.00, which is 0.00, the same as 0.001 and 360.
	auto HeadingDigest = [](float Heading)
	{
		FSkidSimStateHasher Hasher;
		Hasher.AddSkid(FVector::ZeroVector, FVector::ZeroVector, Heading, 0.f, 0.f);
		return Hasher.HexDigest();
	};
	TestEqual(TEXT("359.999 equals 0.001"), HeadingDigest(359.999f), HeadingDigest(0.001f));
	TestEqual(TEXT("360 equals 0"), HeadingDigest(360.f), HeadingDigest(0.f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCaptureSimHashActorOrderIndependent, "SkidPatrol.Core.Capture.SimHash.ActorOrderIndependent", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCaptureSimHashActorOrderIndependent::RunTest(const FString& Parameters)
{
	FSkidSimStateHasher Forward;
	Forward.AddActor(TEXT("drone-1"), FVector(300.0, -120.0, 0.0), 80.0f, 1);
	Forward.AddActor(TEXT("gang-a"), FVector(10.0, 20.0, 0.0), 100.0f, 2);

	FSkidSimStateHasher Backward;
	Backward.AddActor(TEXT("gang-a"), FVector(10.0, 20.0, 0.0), 100.0f, 2);
	Backward.AddActor(TEXT("drone-1"), FVector(300.0, -120.0, 0.0), 80.0f, 1);

	TestEqual(TEXT("actor insertion order does not matter"), Forward.HexDigest(), Backward.HexDigest());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCaptureSimHashStepCountMatters, "SkidPatrol.Core.Capture.SimHash.StepCountMatters", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCaptureSimHashStepCountMatters::RunTest(const FString& Parameters)
{
	using namespace SkidCaptureTests;
	FSkidSimStateHasher Plus;
	Plus.AddSkid(FVector(100.0, 200.0, 50.0), FVector(0.0, 0.0, 0.0), 45.0f, 0.5f, 0.25f);
	Plus.AddSteps(1201);
	TestNotEqual(TEXT("one extra step changes the digest"), Plus.HexDigest(), BaseHasher().HexDigest());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCaptureSimHashDuplicateActorFlagged, "SkidPatrol.Core.Capture.SimHash.DuplicateActorFlagged", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCaptureSimHashDuplicateActorFlagged::RunTest(const FString& Parameters)
{
	FSkidSimStateHasher Hasher;
	Hasher.AddActor(TEXT("drone-1"), FVector(1.0, 2.0, 3.0), 10.f, 1);
	TestFalse(TEXT("one actor is not an error"), Hasher.HasError());
	Hasher.AddActor(TEXT("drone-1"), FVector(1.0, 2.0, 3.0), 10.f, 1);
	TestTrue(TEXT("a duplicate id is flagged"), Hasher.HasError());
	TestFalse(TEXT("the error text is set"), Hasher.GetError().IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCaptureSimHashNaNDoesNotCrash, "SkidPatrol.Core.Capture.SimHash.NaNDoesNotCrash", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCaptureSimHashNaNDoesNotCrash::RunTest(const FString& Parameters)
{
	const double Nan = std::numeric_limits<double>::quiet_NaN();
	const double Inf = std::numeric_limits<double>::infinity();

	FSkidSimStateHasher A;
	A.AddSkid(FVector(Nan, Inf, -Inf), FVector(Nan, 0.0, 0.0), std::numeric_limits<float>::quiet_NaN(), 0.f, 0.f);
	A.AddActor(TEXT("bad"), FVector(Nan, 0.0, 0.0), std::numeric_limits<float>::infinity(), 0);
	A.AddSteps(10);

	FSkidSimStateHasher B;
	B.AddSkid(FVector(Nan, Inf, -Inf), FVector(Nan, 0.0, 0.0), std::numeric_limits<float>::quiet_NaN(), 0.f, 0.f);
	B.AddActor(TEXT("bad"), FVector(Nan, 0.0, 0.0), std::numeric_limits<float>::infinity(), 0);
	B.AddSteps(10);

	TestEqual(TEXT("a digest of 64 hex characters"), A.HexDigest().Len(), 64);
	TestEqual(TEXT("non-finite values hash the same way every time"), A.HexDigest(), B.HexDigest());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCaptureSimHashGoldenDigest, "SkidPatrol.Core.Capture.SimHash.GoldenDigest", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCaptureSimHashGoldenDigest::RunTest(const FString& Parameters)
{
	// Pinned from an independent Node 22 build of the canonical dump in SkidSimStateHasher.h.
	FSkidSimStateHasher Hasher;
	Hasher.AddSkid(FVector(100.0, 200.0, 50.0), FVector(10.0, -3.2, 0.0), 45.0f, 0.5f, 0.25f);
	Hasher.AddSteps(1200);
	Hasher.AddActor(TEXT("drone-1"), FVector(300.0, -120.0, 0.0), 80.0f, 1);
	Hasher.AddActor(TEXT("gang-a"), FVector(10.0, 20.0, 0.0), 100.0f, 2);
	TestEqual(TEXT("golden digest"), Hasher.HexDigest(), FString(TEXT("374fef85a22ef1bd75e880b24d3a120e724f592c9fbaee3fa1b2f1de813bcf70")));
	return true;
}

// ---- GIF writer ----

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCaptureGifHeaderAndTrailer, "SkidPatrol.Core.Capture.Gif.HeaderAndTrailer", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCaptureGifHeaderAndTrailer::RunTest(const FString& Parameters)
{
	using namespace SkidCaptureTests;
	FSkidGifWriter Writer;
	FString Error;
	TestTrue(TEXT("640x360 begins"), Writer.Begin(640, 360, 9, Error));
	TArray<FColor> Pixels;
	Pixels.Init(FColor(40, 90, 200), 640 * 360);
	for (int32 Frame = 0; Frame < 3; ++Frame)
	{
		TestTrue(FString::Printf(TEXT("frame %d adds"), Frame), Writer.AddFrame(Pixels, Error));
	}
	const TArray<uint8> Gif = Writer.Finish();
	TestTrue(TEXT("finish returns bytes"), Gif.Num() > 0);
	TestTrue(TEXT("begins with GIF89a"), Gif.Num() >= 6 && FMemory::Memcmp(Gif.GetData(), "GIF89a", 6) == 0);
	TestEqual(TEXT("width 640 little-endian"), Gif[6], static_cast<uint8>(0x80));
	TestEqual(TEXT("width high byte"), Gif[7], static_cast<uint8>(0x02));
	TestEqual(TEXT("height 360 little-endian"), Gif[8], static_cast<uint8>(0x68));
	TestEqual(TEXT("height high byte"), Gif[9], static_cast<uint8>(0x01));
	TestEqual(TEXT("last byte is the trailer"), Gif.Last(), static_cast<uint8>(0x3B));

	const FGifWalk Walk = WalkGif(Gif);
	TestTrue(TEXT("the blocks parse cleanly to the trailer"), Walk.bOk);
	TestTrue(TEXT("NETSCAPE2.0 loop block is present"), Walk.bNetscape);
	TestEqual(TEXT("three graphic control blocks"), Walk.GraphicControls, 3);
	TestEqual(TEXT("three image descriptors"), Walk.Descriptors, 3);
	for (const uint16 Delay : Walk.Delays)
	{
		TestEqual(TEXT("delay is 9 centiseconds"), static_cast<int32>(Delay), 9);
	}
	for (const uint8 MinCode : Walk.MinCodeSizes)
	{
		TestEqual(TEXT("minimum code size is 8"), static_cast<int32>(MinCode), 8);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCaptureGifRoundTripsPixels, "SkidPatrol.Core.Capture.Gif.RoundTripsPixels", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCaptureGifRoundTripsPixels::RunTest(const FString& Parameters)
{
	using namespace SkidCaptureTests;

	// A small gradient.
	{
		TArray<FColor> Pixels;
		for (int32 Y = 0; Y < 16; ++Y)
		{
			for (int32 X = 0; X < 16; ++X)
			{
				Pixels.Add(FColor(static_cast<uint8>(X * 16), static_cast<uint8>(Y * 16), 128));
			}
		}
		FSkidGifWriter Writer;
		FString Error;
		Writer.Begin(16, 16, 9, Error);
		Writer.AddFrame(Pixels, Error);
		const FGifWalk Walk = WalkGif(Writer.Finish());
		TestTrue(TEXT("gradient GIF walks cleanly"), Walk.bOk && Walk.Frames.Num() == 1);
		if (Walk.Frames.Num() == 1)
		{
			const FLzwResult Decoded = DecodeLzw(Walk.Frames[0], 8, Pixels.Num());
			TestTrue(TEXT("gradient decodes to its pixel count"), Decoded.bOk);
			bool bMatch = Decoded.Pixels.Num() == Pixels.Num();
			for (int32 Index = 0; bMatch && Index < Pixels.Num(); ++Index)
			{
				bMatch = Decoded.Pixels[Index] == FSkidGifWriter::PaletteIndex(Pixels[Index]);
			}
			TestTrue(TEXT("gradient pixels round-trip through the palette"), bMatch);
		}
	}

	// Full-size seeded noise: long enough to clear the table and reach 12-bit codes.
	{
		FRandomStream Random(1234);
		TArray<FColor> Pixels;
		Pixels.SetNum(640 * 360);
		for (FColor& Pixel : Pixels)
		{
			Pixel = FColor(static_cast<uint8>(Random.RandRange(0, 255)), static_cast<uint8>(Random.RandRange(0, 255)), static_cast<uint8>(Random.RandRange(0, 255)));
		}
		FSkidGifWriter Writer;
		FString Error;
		Writer.Begin(640, 360, 9, Error);
		Writer.AddFrame(Pixels, Error);
		const FGifWalk Walk = WalkGif(Writer.Finish());
		TestTrue(TEXT("noise GIF walks cleanly"), Walk.bOk && Walk.Frames.Num() == 1);
		if (Walk.Frames.Num() == 1)
		{
			const FLzwResult Decoded = DecodeLzw(Walk.Frames[0], 8, Pixels.Num());
			TestTrue(TEXT("noise decodes to its pixel count"), Decoded.bOk);
			bool bMatch = Decoded.Pixels.Num() == Pixels.Num();
			for (int32 Index = 0; bMatch && Index < Pixels.Num(); ++Index)
			{
				bMatch = Decoded.Pixels[Index] == FSkidGifWriter::PaletteIndex(Pixels[Index]);
			}
			TestTrue(TEXT("noise pixels round-trip through the palette"), bMatch);
			TestTrue(TEXT("the table was cleared mid-stream"), Decoded.Clears >= 2);
			TestEqual(TEXT("12-bit codes were used"), Decoded.MaxWidth, 12);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCaptureGifRefusesOverLimits, "SkidPatrol.Core.Capture.Gif.RefusesOverLimits", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCaptureGifRefusesOverLimits::RunTest(const FString& Parameters)
{
	FString Error;
	{
		FSkidGifWriter Writer;
		TestFalse(TEXT("width 641 is refused"), Writer.Begin(641, 360, 9, Error));
		TestFalse(TEXT("the refusal is named"), Error.IsEmpty());
		TestEqual(TEXT("nothing is written after a refusal"), Writer.Finish().Num(), 0);
	}
	{
		FSkidGifWriter Writer;
		TestFalse(TEXT("height 361 is refused"), Writer.Begin(640, 361, 9, Error));
		TestEqual(TEXT("nothing is written after a refusal"), Writer.Finish().Num(), 0);
	}
	{
		FSkidGifWriter Writer;
		TestFalse(TEXT("delay 8 (faster than 11.1 fps) is refused"), Writer.Begin(640, 360, 8, Error));
		TestFalse(TEXT("the delay refusal is named"), Error.IsEmpty());
		TestEqual(TEXT("nothing is written after a refusal"), Writer.Finish().Num(), 0);
	}
	{
		FSkidGifWriter Writer;
		TestTrue(TEXT("the limit itself is allowed"), Writer.Begin(640, 360, 9, Error));
		TArray<FColor> Pixels;
		Pixels.Init(FColor::Black, 640 * 360);
		for (int32 Frame = 0; Frame < 48; ++Frame)
		{
			TestTrue(FString::Printf(TEXT("frame %d of 48 is allowed"), Frame + 1), Writer.AddFrame(Pixels, Error));
		}
		TestFalse(TEXT("a 49th frame is refused"), Writer.AddFrame(Pixels, Error));
		TestFalse(TEXT("the frame refusal is named"), Error.IsEmpty());
		TestEqual(TEXT("nothing is written after a refusal"), Writer.Finish().Num(), 0);
	}
	{
		FSkidGifWriter Writer;
		Writer.Begin(640, 360, 9, Error);
		TArray<FColor> Short;
		Short.Init(FColor::Black, 640 * 360 - 1);
		TestFalse(TEXT("a frame one pixel short is refused"), Writer.AddFrame(Short, Error));
		TestEqual(TEXT("nothing is written after a refusal"), Writer.Finish().Num(), 0);
	}
	{
		// The same input gives the same bytes.
		TArray<FColor> Pixels;
		for (int32 Index = 0; Index < 64 * 64; ++Index)
		{
			Pixels.Add(FColor(static_cast<uint8>(Index), static_cast<uint8>(Index * 3), static_cast<uint8>(Index * 5)));
		}
		FSkidGifWriter First;
		FSkidGifWriter Second;
		First.Begin(64, 64, 9, Error);
		Second.Begin(64, 64, 9, Error);
		First.AddFrame(Pixels, Error);
		Second.AddFrame(Pixels, Error);
		TestTrue(TEXT("identical input gives identical bytes"), First.Finish() == Second.Finish());
	}
	return true;
}

// ---- Manifest ----

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCaptureManifestFields, "SkidPatrol.Core.Capture.Manifest.Fields", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCaptureManifestFields::RunTest(const FString& Parameters)
{
	using namespace SkidCaptureTests;
	FSkidCaptureManifest Manifest;
	TMap<FString, FString> Settings;
	Settings.Add(TEXT("quality"), TEXT("low"));
	Manifest.SetRun(TestMapPath, 7, ESkidCaptureScheme::Classic, TEXT("5.9.0"), Settings);
	Manifest.SetFrames(120, 300);

	const TArray<uint8> Png = AsciiBytes(TEXT("\x89PNG-shot"));
	const TArray<uint8> Gif = AsciiBytes(TEXT("GIF89a"));
	Manifest.AddShot(TEXT("shot-a"), TEXT("the dock"), 42, 1280, 720, Png, TEXT("abcd"));
	Manifest.AddClip(TEXT("clip-a"), TEXT("the chase"), 100, 640, 360, Gif);
	Manifest.AddMissing(TEXT("shot-b"), TEXT("no event fired"));
	Manifest.AddSuppressed(TEXT("hud-fps"));
	Manifest.SetHitch(false);
	TestEqual(TEXT("no errors for a clean manifest"), Manifest.GetErrors().Num(), 0);

	const FString Json = Manifest.ToJson();
	const TSharedPtr<FJsonObject> Root = ParseJsonObject(Json);
	TestTrue(TEXT("the manifest is valid JSON"), Root.IsValid());
	if (!Root.IsValid())
	{
		return true;
	}

	TestEqual(TEXT("schema"), static_cast<int32>(Root->GetNumberField(TEXT("schema"))), SkidCapture::ManifestSchema);
	TestEqual(TEXT("fixed_fps"), static_cast<int32>(Root->GetNumberField(TEXT("fixed_fps"))), SkidCapture::FixedFps);
	TestEqual(TEXT("resolution"), Root->GetStringField(TEXT("resolution")), FString(TEXT("1280x720")));
	TestEqual(TEXT("scheme"), Root->GetStringField(TEXT("scheme")), FString(TEXT("classic")));
	TestEqual(TEXT("map"), Root->GetStringField(TEXT("map")), FString(TestMapPath));
	TestEqual(TEXT("seed"), static_cast<int32>(Root->GetNumberField(TEXT("seed"))), 7);
	TestEqual(TEXT("warm-up frames"), static_cast<int32>(Root->GetNumberField(TEXT("warmup_frames"))), 120);
	TestEqual(TEXT("gameplay frames"), static_cast<int32>(Root->GetNumberField(TEXT("gameplay_frames"))), 300);
	TestFalse(TEXT("hitch flag"), Root->GetBoolField(TEXT("hitch")));
	TestEqual(TEXT("engine version"), Root->GetStringField(TEXT("engine_version")), FString(TEXT("5.9.0")));
	const TSharedPtr<FJsonObject>* RenderSettings = nullptr;
	if (Root->TryGetObjectField(TEXT("render_settings"), RenderSettings) && RenderSettings != nullptr)
	{
		TestEqual(TEXT("render setting kept"), (*RenderSettings)->GetStringField(TEXT("quality")), FString(TEXT("low")));
	}

	const TArray<TSharedPtr<FJsonValue>>* Files = nullptr;
	if (TestTrue(TEXT("files is a list"), Root->TryGetArrayField(TEXT("files"), Files)) && Files->Num() == 2)
	{
		const TSharedPtr<FJsonObject> Shot = (*Files)[0]->AsObject();
		TestEqual(TEXT("shot file name"), Shot->GetStringField(TEXT("file")), FString(TEXT("shot-a.png")));
		TestEqual(TEXT("shot name"), Shot->GetStringField(TEXT("shot")), FString(TEXT("shot-a")));
		TestEqual(TEXT("shot sha256 is the digest of its bytes"), Shot->GetStringField(TEXT("sha256")), FSkidSha256::HexOf(Png));
		TestEqual(TEXT("shot bytes"), static_cast<int32>(Shot->GetNumberField(TEXT("bytes"))), Png.Num());
		TestEqual(TEXT("shot frame"), static_cast<int32>(Shot->GetNumberField(TEXT("frame"))), 42);
		TestEqual(TEXT("shot width"), static_cast<int32>(Shot->GetNumberField(TEXT("width"))), 1280);

		const TSharedPtr<FJsonObject> Clip = (*Files)[1]->AsObject();
		TestEqual(TEXT("clip file name"), Clip->GetStringField(TEXT("file")), FString(TEXT("clip-a.gif")));
		TestEqual(TEXT("clip name"), Clip->GetStringField(TEXT("clip")), FString(TEXT("clip-a")));
		TestEqual(TEXT("clip sha256 is the digest of its bytes"), Clip->GetStringField(TEXT("sha256")), FSkidSha256::HexOf(Gif));
		TestEqual(TEXT("clip frame is its first frame"), static_cast<int32>(Clip->GetNumberField(TEXT("frame"))), 100);
	}

	// Only shots have a sim-state entry; the clip adds none.
	const TArray<TSharedPtr<FJsonValue>>* SimState = nullptr;
	if (TestTrue(TEXT("sim_state is a list"), Root->TryGetArrayField(TEXT("sim_state"), SimState)) && SimState->Num() == 1)
	{
		TestEqual(TEXT("sim hash"), (*SimState)[0]->AsObject()->GetStringField(TEXT("hash")), FString(TEXT("abcd")));
		TestEqual(TEXT("sim shot"), (*SimState)[0]->AsObject()->GetStringField(TEXT("shot")), FString(TEXT("shot-a")));
	}

	const TArray<TSharedPtr<FJsonValue>>* Missing = nullptr;
	if (TestTrue(TEXT("missing is a list"), Root->TryGetArrayField(TEXT("missing"), Missing)) && Missing->Num() == 1)
	{
		TestEqual(TEXT("missing reason"), (*Missing)[0]->AsObject()->GetStringField(TEXT("reason")), FString(TEXT("no event fired")));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCaptureManifestMissingHasReason, "SkidPatrol.Core.Capture.Manifest.MissingHasReason", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCaptureManifestMissingHasReason::RunTest(const FString& Parameters)
{
	FSkidCaptureManifest Manifest;
	Manifest.AddMissing(TEXT("shot-a"), TEXT(""));
	TestTrue(TEXT("a missing entry with no reason is an error"), Manifest.GetErrors().Num() > 0);
	TestFalse(TEXT("it is not recorded"), Manifest.ToJson().Contains(TEXT("\"shot-a\"")));

	FSkidCaptureManifest Good;
	Good.AddMissing(TEXT("shot-b"), TEXT("the wheel never turned"));
	TestEqual(TEXT("a reasoned missing entry is not an error"), Good.GetErrors().Num(), 0);
	TestTrue(TEXT("the reason is in the manifest"), Good.ToJson().Contains(TEXT("\"reason\": \"the wheel never turned\"")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCaptureManifestRejectsPathNames, "SkidPatrol.Core.Capture.Manifest.RejectsPathNames", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCaptureManifestRejectsPathNames::RunTest(const FString& Parameters)
{
	using namespace SkidCaptureTests;
	TestFalse(TEXT("a/b is not a bare name"), FSkidCaptureManifest::IsBareFileName(TEXT("a/b.png")));
	TestFalse(TEXT("a\\b is not a bare name"), FSkidCaptureManifest::IsBareFileName(TEXT("a\\b.png")));
	TestFalse(TEXT("dot-dot is not a bare name"), FSkidCaptureManifest::IsBareFileName(TEXT("...png")));
	TestFalse(TEXT("C:x is not a bare name"), FSkidCaptureManifest::IsBareFileName(TEXT("C:x.png")));
	TestTrue(TEXT("bend-1 is a bare name"), FSkidCaptureManifest::IsBareFileName(TEXT("bend-1.png")));

	const TArray<uint8> NoBytes;
	FSkidCaptureManifest Manifest;
	const int32 Before = Manifest.GetErrors().Num();
	Manifest.AddShot(TEXT("a/b"), TEXT("c"), 1, 1280, 720, NoBytes, TEXT(""));
	Manifest.AddShot(TEXT("a\\b"), TEXT("c"), 1, 1280, 720, NoBytes, TEXT(""));
	Manifest.AddShot(TEXT(".."), TEXT("c"), 1, 1280, 720, NoBytes, TEXT(""));
	Manifest.AddShot(TEXT("C:x"), TEXT("c"), 1, 1280, 720, NoBytes, TEXT(""));
	TestEqual(TEXT("four path-like names each add an error"), Manifest.GetErrors().Num() - Before, 4);
	TestFalse(TEXT("no path-like name reaches the manifest"), Manifest.ToJson().Contains(TEXT("\"file\": \"a/b")));

	const int32 AfterBadNames = Manifest.GetErrors().Num();
	Manifest.AddShot(TEXT("bend-1"), TEXT("c"), 1, 1280, 720, NoBytes, TEXT(""));
	TestEqual(TEXT("bend-1 is accepted"), Manifest.GetErrors().Num(), AfterBadNames);

	// A name is unique across shots and clips.
	Manifest.AddClip(TEXT("bend-1"), TEXT("c"), 0, 640, 360, NoBytes);
	TestEqual(TEXT("a clip cannot reuse a shot name"), Manifest.GetErrors().Num(), AfterBadNames + 1);
	const TSharedPtr<FJsonObject> Root = ParseJsonObject(Manifest.ToJson());
	const TArray<TSharedPtr<FJsonValue>>* Files = nullptr;
	if (Root.IsValid() && Root->TryGetArrayField(TEXT("files"), Files))
	{
		TestEqual(TEXT("only the accepted shot is listed"), Files->Num(), 1);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCaptureManifestStableOutput, "SkidPatrol.Core.Capture.Manifest.StableOutput", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCaptureManifestStableOutput::RunTest(const FString& Parameters)
{
	using namespace SkidCaptureTests;
	const TArray<uint8> Png = AsciiBytes(TEXT("png"));

	FSkidCaptureManifest First;
	TMap<FString, FString> SettingsA;
	SettingsA.Add(TEXT("zeta"), TEXT("1"));
	SettingsA.Add(TEXT("alpha"), TEXT("2"));
	First.SetRun(TestMapPath, 9, ESkidCaptureScheme::Modern, TEXT("5.9.0"), SettingsA);
	First.SetFrames(120, 60);
	First.AddShot(TEXT("shot-a"), TEXT("c"), 5, 1280, 720, Png, TEXT("h"));

	FSkidCaptureManifest Second;
	TMap<FString, FString> SettingsB;
	SettingsB.Add(TEXT("alpha"), TEXT("2"));
	SettingsB.Add(TEXT("zeta"), TEXT("1"));
	Second.SetRun(TestMapPath, 9, ESkidCaptureScheme::Modern, TEXT("5.9.0"), SettingsB);
	Second.SetFrames(120, 60);
	Second.AddShot(TEXT("shot-a"), TEXT("c"), 5, 1280, 720, Png, TEXT("h"));

	const FString Json = First.ToJson();
	TestEqual(TEXT("same calls give the same bytes"), Json, Second.ToJson());
	TestEqual(TEXT("ToJson is repeatable"), Json, First.ToJson());
	TestTrue(TEXT("output ends with a single line feed"), Json.EndsWith(TEXT("}\n")));
	TestFalse(TEXT("output has no carriage returns"), Json.Contains(TEXT("\r")));

	// Top-level keys are in sorted order.
	const int32 Engine = Json.Find(TEXT("\"engine_version\""));
	const int32 Files = Json.Find(TEXT("\"files\""));
	const int32 Scheme = Json.Find(TEXT("\"scheme\""));
	const int32 Warmup = Json.Find(TEXT("\"warmup_frames\""));
	TestTrue(TEXT("keys are sorted: engine_version < files < scheme < warmup_frames"), Engine >= 0 && Engine < Files && Files < Scheme && Scheme < Warmup);
	return true;
}

#endif
