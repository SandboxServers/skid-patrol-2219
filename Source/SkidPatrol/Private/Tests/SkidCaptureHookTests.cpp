// Skid Patrol 2219

#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "Capture/SkidCaptureLaunchArgs.h"
#include "Capture/SkidCaptureInput.h"
#include "Capture/SkidCaptureProbe.h"
#include "Capture/SkidCaptureImage.h"
#include "Capture/SkidCaptureRenderSettings.h"
#include "SkidGameTestWorld.h"
#include "SkidHoverMovementComponent.h"
#include "SkidPatrolGameMode.h"
#include "SkidPatrolPlayerController.h"
#include "SkidPawn.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	bool HasRenderCvar(const TArray<SkidCapture::FRenderCvar>& Table, const TCHAR* Name, const TCHAR* Value)
	{
		for (const SkidCapture::FRenderCvar& Cvar : Table)
		{
			if (FCString::Strcmp(Cvar.Name, Name) == 0 && FCString::Strcmp(Cvar.Value, Value) == 0)
			{
				return true;
			}
		}
		return false;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCaptureLaunchArgsNoFlag, "SkidPatrol.Capture.LaunchArgs.NoFlag", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCaptureLaunchArgsNoFlag::RunTest(const FString& Parameters)
{
	// Without a capture or probe switch the hook is off: nothing to run, nothing to write.
	const FSkidCaptureLaunchArgs Args = FSkidCaptureLaunchArgs::Parse(TEXT("SkidPatrol -log -game"));
	TestFalse(TEXT("no capture switch means no capture"), Args.IsCapture());
	TestFalse(TEXT("no probe switch means no probe"), Args.IsProbe());
	TestEqual(TEXT("default output folder"), Args.OutDir, FString(TEXT("out/verify")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCaptureLaunchArgsParsesPaths, "SkidPatrol.Capture.LaunchArgs.ParsesPaths", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCaptureLaunchArgsParsesPaths::RunTest(const FString& Parameters)
{
	// The out switch shares a prefix with the capture switch; it must not be read as the request path.
	const FSkidCaptureLaunchArgs Args = FSkidCaptureLaunchArgs::Parse(
		TEXT("SkidPatrol -SkidCapture=out/a/capture.json -SkidCaptureOut=out/b -SkidCaptureProbe=out/p.json"));
	TestTrue(TEXT("capture on"), Args.IsCapture());
	TestTrue(TEXT("probe on"), Args.IsProbe());
	TestEqual(TEXT("request path"), Args.RequestPath, FString(TEXT("out/a/capture.json")));
	TestEqual(TEXT("out dir"), Args.OutDir, FString(TEXT("out/b")));
	TestEqual(TEXT("probe path"), Args.ProbePath, FString(TEXT("out/p.json")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCaptureInputMapping, "SkidPatrol.Capture.Input.ToFrameInputMapping", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCaptureInputMapping::RunTest(const FString& Parameters)
{
	FSkidCaptureInputSnapshot Snap;
	Snap.Throttle = 0.5f;
	Snap.Steer = -1.f;
	Snap.Move = FVector2D(0.25f, 0.75f);
	Snap.AimStick = FVector2D(0.f, 1.f);
	Snap.bBoost = true;
	Snap.bFire = true;
	Snap.bResetEdge = true;

	const FSkidFrameInput Frame = SkidCapture::ToFrameInput(Snap, 30.f);
	TestEqual(TEXT("throttle"), Frame.Throttle, 0.5f);
	TestEqual(TEXT("steer"), Frame.Steer, -1.f);
	TestEqual(TEXT("move x"), Frame.Move.X, 0.25);
	TestEqual(TEXT("aim y"), Frame.AimStick.Y, 1.0);
	TestTrue(TEXT("boost"), Frame.bBoost);
	TestTrue(TEXT("fire"), Frame.bFire);
	TestTrue(TEXT("reset rides the reset edge"), Frame.bReset);
	TestFalse(TEXT("a scripted frame never has a cursor"), Frame.bCursorValid);
	TestEqual(TEXT("camera yaw passes through"), Frame.CameraYawDeg, 30.f);

	const FSkidFrameInput Idle = SkidCapture::ToFrameInput(FSkidCaptureInputSnapshot());
	TestFalse(TEXT("an idle snapshot does not reset"), Idle.bReset);
	TestFalse(TEXT("an idle snapshot does not fire"), Idle.bFire);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCaptureProbeWritesJson, "SkidPatrol.Capture.Probe.WritesJson", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCaptureProbeWritesJson::RunTest(const FString& Parameters)
{
	const FString Json = SkidCapture::ProbeJson(TEXT("5.9.0-test"));
	TestTrue(TEXT("names the hook"), Json.Contains(TEXT("\"hook\":\"skid-capture\"")));
	TestTrue(TEXT("carries the schema"), Json.Contains(TEXT("\"schema\":1")));
	TestTrue(TEXT("carries the engine version"), Json.Contains(TEXT("\"engine_version\":\"5.9.0-test\"")));

	const FString Path = FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("SkidCaptureTests"), TEXT("probe.json"));
	FString Error;
	TestTrue(TEXT("probe file written"), SkidCapture::WriteProbe(Path, Error));
	FString Read;
	TestTrue(TEXT("probe file readable"), FFileHelper::LoadFileToString(Read, *Path));
	TestTrue(TEXT("file names the hook"), Read.Contains(TEXT("skid-capture")));
	IFileManager::Get().Delete(*Path);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCaptureImageSafeName, "SkidPatrol.Capture.Image.IsSafeName", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCaptureImageSafeName::RunTest(const FString& Parameters)
{
	TestTrue(TEXT("lower case, digits and dashes"), SkidCapture::IsSafeName(TEXT("drift-clip-2")));
	TestFalse(TEXT("upper case"), SkidCapture::IsSafeName(TEXT("Shot")));
	TestFalse(TEXT("path separator"), SkidCapture::IsSafeName(TEXT("../escape")));
	TestFalse(TEXT("underscore"), SkidCapture::IsSafeName(TEXT("a_b")));
	TestFalse(TEXT("empty"), SkidCapture::IsSafeName(TEXT("")));
	TestFalse(TEXT("41 characters"), SkidCapture::IsSafeName(TEXT("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa")));
	TestTrue(TEXT("40 characters"), SkidCapture::IsSafeName(TEXT("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCaptureImageBoxDownscale, "SkidPatrol.Capture.Image.BoxDownscale", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCaptureImageBoxDownscale::RunTest(const FString& Parameters)
{
	// 4x2 source: the left half is black, the right half is 100 in red. Downscaling to width 2 keeps one pixel per half.
	TArray<FColor> Src;
	for (int32 Row = 0; Row < 2; ++Row)
	{
		Src.Add(FColor(0, 0, 0, 255));
		Src.Add(FColor(0, 0, 0, 255));
		Src.Add(FColor(100, 0, 0, 255));
		Src.Add(FColor(100, 0, 0, 255));
	}

	TArray<FColor> Dst;
	FIntPoint Size;
	TestTrue(TEXT("downscale accepted"), SkidCapture::BoxDownscale(Src, FIntPoint(4, 2), 2, Dst, Size));
	TestEqual(TEXT("width"), Size.X, 2);
	TestEqual(TEXT("height keeps the aspect ratio"), Size.Y, 1);
	TestEqual(TEXT("left box averages to black"), Dst[0].R, uint8(0));
	TestEqual(TEXT("right box averages to 100"), Dst[1].R, uint8(100));

	TArray<FColor> Bad;
	TestFalse(TEXT("cannot upscale"), SkidCapture::BoxDownscale(Src, FIntPoint(4, 2), 8, Bad, Size));
	TestFalse(TEXT("buffer must match the size"), SkidCapture::BoxDownscale(Src, FIntPoint(3, 2), 2, Bad, Size));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCaptureImageEncodePng, "SkidPatrol.Capture.Image.EncodePngSignature", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCaptureImageEncodePng::RunTest(const FString& Parameters)
{
	TArray<FColor> Pixels;
	Pixels.Init(FColor(10, 20, 30, 255), 4);
	TArray<uint8> Png;
	FString Error;
	TestTrue(TEXT("encoded"), SkidCapture::EncodePng(Pixels, FIntPoint(2, 2), Png, Error));
	TestTrue(TEXT("has a PNG signature"), Png.Num() > 8 && Png[0] == 0x89 && Png[1] == 'P' && Png[2] == 'N' && Png[3] == 'G');

	TArray<uint8> Bad;
	TestFalse(TEXT("a size mismatch is refused"), SkidCapture::EncodePng(Pixels, FIntPoint(3, 3), Bad, Error));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCaptureRenderSettingsTable, "SkidPatrol.Capture.RenderSettings.Table", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCaptureRenderSettingsTable::RunTest(const FString& Parameters)
{
	const TArray<SkidCapture::FRenderCvar> Table = SkidCapture::RenderCvarTable();
	TestTrue(TEXT("window is 1280x720 windowed"), HasRenderCvar(Table, TEXT("r.SetRes"), TEXT("1280x720w")));
	TestTrue(TEXT("vsync off"), HasRenderCvar(Table, TEXT("r.VSync"), TEXT("0")));
	TestTrue(TEXT("auto exposure off"), HasRenderCvar(Table, TEXT("r.DefaultFeature.AutoExposure"), TEXT("0")));
	TestTrue(TEXT("motion blur off"), HasRenderCvar(Table, TEXT("r.MotionBlurQuality"), TEXT("0")));
	TestTrue(TEXT("screenshot delegate on"), HasRenderCvar(Table, TEXT("r.ScreenshotDelegate"), TEXT("1")));

	const TArray<FString> Suppressed = SkidCapture::SuppressedEffects();
	TestTrue(TEXT("suppressed list names motion blur"), Suppressed.ContainsByPredicate([](const FString& S)
															{ return S.StartsWith(TEXT("motion-blur")); }));
	TestTrue(TEXT("suppressed list names auto exposure"), Suppressed.ContainsByPredicate([](const FString& S)
															  { return S.StartsWith(TEXT("auto-exposure")); }));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCaptureSchemeForced, "SkidPatrol.Capture.Scheme.ForcedOverrides", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCaptureSchemeForced::RunTest(const FString& Parameters)
{
	FSkidGameWorld W;
	if (!TestTrue(TEXT("game mode spawned a controller with a pawn"), W.Start()))
	{
		return false;
	}
	ASkidPatrolGameMode* Mode = Cast<ASkidPatrolGameMode>(W.World->GetAuthGameMode());
	if (!TestNotNull(TEXT("skid game mode"), Mode))
	{
		return false;
	}

	// The request's scheme wins over the course override, whichever way it points.
	Mode->ForceControlScheme(ESkidControlScheme::Modern);
	TestEqual(TEXT("forced modern"), Mode->GetEffectiveControlScheme(), ESkidControlScheme::Modern);
	Mode->ForceControlScheme(ESkidControlScheme::Classic);
	TestEqual(TEXT("forced classic"), Mode->GetEffectiveControlScheme(), ESkidControlScheme::Classic);
	TestTrue(TEXT("forcing sets the override on"), Mode->bOverrideControlScheme);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCaptureScriptedLocksDevices, "SkidPatrol.Capture.Input.ScriptedLocksScheme", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCaptureScriptedLocksDevices::RunTest(const FString& Parameters)
{
	FSkidGameWorld W;
	if (!TestTrue(TEXT("game mode spawned a controller with a pawn"), W.Start()))
	{
		return false;
	}
	ASkidPatrolPlayerController* PC = W.Controller;

	PC->SetScriptedInputSource([](FSkidFrameInput& Out)
		{ Out = FSkidFrameInput(); return true; });
	TestTrue(TEXT("scripted source set"), PC->IsScriptedInput());

	// While scripted, Tab and the settings cannot change the scheme, and the count does not move.
	const int32 Count = PC->GetSchemeSwitchCount();
	const ESkidControlScheme Before = PC->GetActiveScheme();
	PC->ToggleControlScheme();
	PC->SetControlScheme(Before == ESkidControlScheme::Classic ? ESkidControlScheme::Modern : ESkidControlScheme::Classic);
	TestEqual(TEXT("switch count unchanged"), PC->GetSchemeSwitchCount(), Count);
	TestEqual(TEXT("scheme unchanged"), PC->GetActiveScheme(), Before);

	PC->ClearScriptedInputSource();
	TestFalse(TEXT("scripted source cleared"), PC->IsScriptedInput());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCaptureScriptedThrottleMoves, "SkidPatrol.Capture.Input.ScriptedThrottleMoves", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCaptureScriptedThrottleMoves::RunTest(const FString& Parameters)
{
	FSkidGameWorld W;
	if (!TestTrue(TEXT("game mode spawned a controller with a pawn"), W.Start()))
	{
		return false;
	}
	ASkidPatrolPlayerController* PC = W.Controller;
	ASkidPawn* Skid = Cast<ASkidPawn>(PC->GetPawn());
	if (!TestNotNull(TEXT("skid pawn"), Skid))
	{
		return false;
	}
	USkidHoverMovementComponent* Move = Skid->GetSkidMovement();

	// A scripted throttle frame reaches the skid through the controller, with the devices silent.
	PC->SetScriptedInputSource([](FSkidFrameInput& Out)
		{ Out = FSkidFrameInput(); Out.Throttle = 1.f; return true; });
	W.Tick(1);
	const float Start = Move->GetSpeed();
	W.Tick(60);
	const float End = Move->GetSpeed();
	TestTrue(FString::Printf(TEXT("throttle speeds the skid up (%.2f -> %.2f)"), Start, End), End > Start + 1.f);
	PC->ClearScriptedInputSource();
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
