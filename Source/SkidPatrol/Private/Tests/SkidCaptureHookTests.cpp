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
#include "SkidPracticeDrone.h"
#include "Capture/SkidCaptureSubsystem.h"
#include "Capture/SkidCaptureSimState.h"
#include "Capture/SkidCaptureRequest.h"
#include "Capture/SkidCaptureSchedule.h"
#include "Capture/SkidCaptureVocabulary.h"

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

namespace
{
	/** A minimal request: one input and one shot. The fragments are JSON, so a test changes only the part under test. */
	FString MinimalRequestJson(const TCHAR* InputAction, const TCHAR* ShotFields)
	{
		return FString::Printf(TEXT("{\"map\":\"/Game/Maps/L_Harborline_Course\",\"seed\":1,\"fixed_fps\":60,")
								   TEXT("\"resolution\":\"1280x720\",\"scheme\":\"classic\",")
									   TEXT("\"inputs\":[{\"frame\":0,\"action\":\"%s\"}],\"shots\":[{%s}],\"clips\":[]}"),
			InputAction, ShotFields);
	}

	const TCHAR* ShotAtFrameZero = TEXT("\"name\":\"start\",\"at_frame\":0,\"criterion\":\"the skid is on the grid\"");
	const TCHAR* ShotOnWin = TEXT("\"name\":\"won\",\"at_event\":\"mission.won\",\"criterion\":\"the win screen\"");

	/**
	 * Builds a world with two drones named A and B, spawned in the given order, and hashes its sim state.
	 * NudgeBCm moves drone B along X before the hash. Each call makes its own world, so the spawn order is the only difference.
	 */
	bool HashDroneWorld(bool bReverseSpawn, float NudgeBCm, FString& OutHash, FString& OutError)
	{
		FSkidGameWorld W;
		if (!W.Start())
		{
			OutError = TEXT("game world did not start");
			return false;
		}
		ASkidPawn* Skid = Cast<ASkidPawn>(W.Controller->GetPawn());
		if (!Skid)
		{
			OutError = TEXT("no skid pawn");
			return false;
		}

		auto SpawnDrone = [&W](const TCHAR* Name, const FVector& Location) -> ASkidPracticeDrone*
		{
			FActorSpawnParameters Params;
			Params.Name = FName(Name);
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			return W.World->SpawnActor<ASkidPracticeDrone>(ASkidPracticeDrone::StaticClass(), Location, FRotator::ZeroRotator, Params);
		};

		ASkidPracticeDrone* DroneA = nullptr;
		ASkidPracticeDrone* DroneB = nullptr;
		if (bReverseSpawn)
		{
			DroneB = SpawnDrone(TEXT("SimStateDroneB"), FVector(600.f, 0.f, 200.f));
			DroneA = SpawnDrone(TEXT("SimStateDroneA"), FVector(300.f, 0.f, 200.f));
		}
		else
		{
			DroneA = SpawnDrone(TEXT("SimStateDroneA"), FVector(300.f, 0.f, 200.f));
			DroneB = SpawnDrone(TEXT("SimStateDroneB"), FVector(600.f, 0.f, 200.f));
		}
		if (!DroneA || !DroneB)
		{
			OutError = TEXT("drones did not spawn");
			return false;
		}
		if (NudgeBCm != 0.f)
		{
			DroneB->SetActorLocation(DroneB->GetActorLocation() + FVector(NudgeBCm, 0.f, 0.f), false, nullptr, ETeleportType::TeleportPhysics);
		}
		return SkidCapture::HashSimState(W.World, Skid, 0, OutHash, OutError);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCaptureSubsystemNotCreatedWithoutFlag, "SkidPatrol.Capture.Subsystem.NotCreatedWithoutFlag", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCaptureSubsystemNotCreatedWithoutFlag::RunTest(const FString& Parameters)
{
	// The test process has no -SkidCapture switch, so the subsystem declines to exist: no object, nothing hooked.
	TestFalse(TEXT("ShouldCreateSubsystem is false without a capture or probe switch"),
		GetDefault<USkidCaptureSubsystem>()->ShouldCreateSubsystem(nullptr));

	FSkidGameWorld W;
	if (!TestTrue(TEXT("game mode spawned a controller with a pawn"), W.Start()))
	{
		return false;
	}
	TestNull(TEXT("no capture object in a normal world"), USkidCaptureSubsystem::Get(W.World));
	TestFalse(TEXT("the normal controller is not scripted"), W.Controller->IsScriptedInput());

	// The device path is unchanged: a reset press still resets the skid.
	ASkidPawn* Skid = Cast<ASkidPawn>(W.Controller->GetPawn());
	if (TestNotNull(TEXT("skid pawn"), Skid))
	{
		const int32 Before = Skid->ResetCount;
		W.Controller->OnResetPressed();
		TestEqual(TEXT("device reset still resets"), Skid->ResetCount, Before + 1);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCaptureRequestUnknownActionFails, "SkidPatrol.Capture.Request.UnknownActionFails", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCaptureRequestUnknownActionFails::RunTest(const FString& Parameters)
{
	// Control: a known action parses with no errors, so the failure below belongs to the action alone.
	TArray<FString> Clean;
	TestTrue(TEXT("control: a known action parses"), FSkidCaptureRequest::Parse(MinimalRequestJson(TEXT("throttle.press"), ShotAtFrameZero), Clean).IsSet());
	TestEqual(TEXT("control: no errors"), Clean.Num(), 0);

	// The subsystem refuses a run whose request reports any error, before frame 0 (exit 1, REASON: last line).
	TArray<FString> Errors;
	FSkidCaptureRequest::Parse(MinimalRequestJson(TEXT("wobble.press"), ShotAtFrameZero), Errors);
	TestTrue(TEXT("an unknown action is an error"), Errors.Num() > 0);
	TestTrue(TEXT("the error names the action"), Errors.ContainsByPredicate([](const FString& E)
													 { return E.Contains(TEXT("wobble.press")); }));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCaptureRequestUnknownEventFails, "SkidPatrol.Capture.Request.UnknownEventFails", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCaptureRequestUnknownEventFails::RunTest(const FString& Parameters)
{
	const FString Shot = TEXT("\"name\":\"boom\",\"at_event\":\"wobble.happened\",\"criterion\":\"c\"");
	TArray<FString> Clean;
	TestTrue(TEXT("control: a closed-list event parses"), FSkidCaptureRequest::Parse(MinimalRequestJson(TEXT("throttle.press"), ShotOnWin), Clean).IsSet());
	TestEqual(TEXT("control: no errors"), Clean.Num(), 0);

	TArray<FString> Errors;
	FSkidCaptureRequest::Parse(MinimalRequestJson(TEXT("throttle.press"), *Shot), Errors);
	TestTrue(TEXT("an unknown at_event is an error"), Errors.Num() > 0);
	TestTrue(TEXT("the error names the event"), Errors.ContainsByPredicate([](const FString& E)
													{ return E.Contains(TEXT("wobble.happened")); }));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCaptureEventsNeverFiredIsMissing, "SkidPatrol.Capture.Events.NeverFiredIsMissing", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCaptureEventsNeverFiredIsMissing::RunTest(const FString& Parameters)
{
	// An at_event shot with no emitter stays unresolved. The subsystem lists it in missing[] ("event never fired") and the run still exits 0.
	TArray<FString> Errors;
	const TOptional<FSkidCaptureRequest> Parsed = FSkidCaptureRequest::Parse(MinimalRequestJson(TEXT("throttle.press"), ShotOnWin), Errors);
	if (!TestTrue(TEXT("request parses"), Parsed.IsSet() && Errors.Num() == 0))
	{
		return false;
	}
	FSkidCaptureSchedule Schedule(Parsed.GetValue());

	TestTrue(TEXT("the unfired event shot is reported unresolved"), Schedule.GetUnresolvedEventShots().Contains(TEXT("won")));
	TestTrue(TEXT("it is still waiting for mission.won"), Schedule.GetPendingEventShots(ESkidCaptureEvent::MissionWon).Contains(TEXT("won")));
	for (int32 Frame = 0; Frame <= Schedule.GetLastFrame(); ++Frame)
	{
		TestEqual(FString::Printf(TEXT("frame %d has no shot due"), Frame), Schedule.ForFrame(Frame).ShotsAtEnd.Num(), 0);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCaptureEventsNotifyQueuesShot, "SkidPatrol.Capture.Events.NotifyQueuesShot", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCaptureEventsNotifyQueuesShot::RunTest(const FString& Parameters)
{
	// A notified closed-list event queues its shot for the end of the frame it fires on.
	const TOptional<ESkidCaptureEvent> Checkpoint = SkidCaptureEvents::FromName(TEXT("checkpoint.reached"));
	if (!TestTrue(TEXT("checkpoint.reached is on the closed list"), Checkpoint.IsSet()))
	{
		return false;
	}
	TestFalse(TEXT("an unknown event name is not on the list"), SkidCaptureEvents::FromName(TEXT("mission.explode")).IsSet());

	TArray<FString> Errors;
	const TOptional<FSkidCaptureRequest> Parsed = FSkidCaptureRequest::Parse(
		MinimalRequestJson(TEXT("throttle.press"), TEXT("\"name\":\"won\",\"at_event\":\"checkpoint.reached\",\"criterion\":\"c\"")), Errors);
	if (!TestTrue(TEXT("request parses"), Parsed.IsSet() && Errors.Num() == 0))
	{
		return false;
	}
	FSkidCaptureSchedule Schedule(Parsed.GetValue());

	Schedule.ResolveEvent(Checkpoint.GetValue(), 5);
	TestTrue(TEXT("the shot is due at the end of frame 5"), Schedule.ForFrame(5).ShotsAtEnd.Contains(TEXT("won")));
	TestEqual(TEXT("nothing is left unresolved"), Schedule.GetUnresolvedEventShots().Num(), 0);

	// Each shot fires once: a second notify does not queue it again.
	Schedule.ResolveEvent(Checkpoint.GetValue(), 9);
	TestEqual(TEXT("a second notify queues nothing on frame 9"), Schedule.ForFrame(9).ShotsAtEnd.Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCaptureInputDeviceIgnoredWhileScripted, "SkidPatrol.Capture.Input.DeviceIgnoredWhileScripted", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCaptureInputDeviceIgnoredWhileScripted::RunTest(const FString& Parameters)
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

	PC->SetScriptedInputSource([](FSkidFrameInput& Out)
		{ Out = FSkidFrameInput(); return true; });

	const FVector Location = Skid->GetActorLocation();
	const int32 Resets = Skid->ResetCount;
	const ESkidControlScheme Scheme = PC->GetActiveScheme();
	const int32 Switches = PC->GetSchemeSwitchCount();
	const bool bExitBefore = GIsRequestingExit != 0;

	// Reset, scheme toggle and quit presses from the device do nothing while the run is scripted.
	PC->OnResetPressed();
	PC->OnToggleSchemePressed();
	PC->OnQuitPressed();

	TestEqual(TEXT("reset press ignored: no reset"), Skid->ResetCount, Resets);
	TestTrue(TEXT("reset press ignored: no move"), Skid->GetActorLocation().Equals(Location, 0.01));
	TestEqual(TEXT("scheme toggle ignored: scheme unchanged"), PC->GetActiveScheme(), Scheme);
	TestEqual(TEXT("scheme toggle ignored: no switch counted"), PC->GetSchemeSwitchCount(), Switches);
	TestEqual(TEXT("quit ignored: no exit requested"), GIsRequestingExit != 0, bExitBefore);

	PC->ClearScriptedInputSource();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCaptureInputScriptedResetUsesResetPath, "SkidPatrol.Capture.Input.ScriptedResetUsesResetPath", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCaptureInputScriptedResetUsesResetPath::RunTest(const FString& Parameters)
{
	FSkidGameWorld W;
	if (!TestTrue(TEXT("game mode spawned a controller with a pawn"), W.Start()))
	{
		return false;
	}
	ASkidPawn* Skid = Cast<ASkidPawn>(W.Controller->GetPawn());
	if (!TestNotNull(TEXT("skid pawn"), Skid))
	{
		return false;
	}

	// One scripted frame asks for a reset. It runs the same DoReset path the device reset press runs.
	int32 Calls = 0;
	W.Controller->SetScriptedInputSource([&Calls](FSkidFrameInput& Out)
		{
			Out = FSkidFrameInput();
			Out.bReset = (Calls++ == 0);
			return true; });
	const int32 Before = Skid->ResetCount;
	W.Tick(1);
	TestEqual(TEXT("the scripted reset runs the reset path once"), Skid->ResetCount, Before + 1);
	W.Controller->ClearScriptedInputSource();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidControlsResetDevicePathUnchanged, "SkidPatrol.Controls.Reset.DevicePathUnchanged", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidControlsResetDevicePathUnchanged::RunTest(const FString& Parameters)
{
	// Regression for the DoReset split: with no scripted source, every device reset press still resets the skid.
	FSkidGameWorld W;
	if (!TestTrue(TEXT("game mode spawned a controller with a pawn"), W.Start()))
	{
		return false;
	}
	ASkidPawn* Skid = Cast<ASkidPawn>(W.Controller->GetPawn());
	if (!TestNotNull(TEXT("skid pawn"), Skid))
	{
		return false;
	}
	TestFalse(TEXT("no scripted source"), W.Controller->IsScriptedInput());

	const int32 Before = Skid->ResetCount;
	W.Controller->OnResetPressed();
	W.Controller->OnResetPressed();
	TestEqual(TEXT("two device presses, two resets"), Skid->ResetCount, Before + 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidCaptureSimStateStableOrder, "SkidPatrol.Capture.SimState.StableOrder", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidCaptureSimStateStableOrder::RunTest(const FString& Parameters)
{
	FString Forward;
	FString Reverse;
	FString Nudged;
	FString Error;
	if (!TestTrue(TEXT("forward spawn hashes"), HashDroneWorld(false, 0.f, Forward, Error)) ||
		!TestTrue(TEXT("reverse spawn hashes"), HashDroneWorld(true, 0.f, Reverse, Error)) ||
		!TestTrue(TEXT("nudged drone hashes"), HashDroneWorld(false, 1.f, Nudged, Error)))
	{
		return false;
	}
	TestFalse(TEXT("the hash is not empty"), Forward.IsEmpty());
	TestEqual(TEXT("spawn order does not change the hash"), Reverse, Forward);
	TestNotEqual(TEXT("a 1 cm move of a drone changes the hash"), Nudged, Forward);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
