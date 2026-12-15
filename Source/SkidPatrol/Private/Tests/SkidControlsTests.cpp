// Skid Patrol 2219

#include "Misc/AutomationTest.h"
#include "EnhancedInputComponent.h"
#include "InputAction.h"
#include "InputCoreTypes.h"
#include "SkidGameTestWorld.h"
#include "SkidHoverMovementComponent.h"
#include "SkidPatrolGameMode.h"
#include "SkidPatrolHUD.h"
#include "SkidPatrolPlayerController.h"
#include "SkidPatrolSettings.h"
#include "SkidPawn.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	constexpr float ControlsStartZ = 200.f;

	bool StartControlsWorld(FSkidGameWorld& W)
	{
		W.SpawnFloor();
		W.SpawnPlayerStart(FVector(0.f, 0.f, ControlsStartZ));
		return W.Start();
	}

	/** Nine actions, one binding each (fire has two: value plus Started), and exactly one mapping context active. */
	bool BindingsIntact(FAutomationTestBase& Test, const ASkidPatrolPlayerController& PC, const TCHAR* Stage)
	{
		const TArray<UInputAction*> Actions = PC.GetSkidActions();
		bool bOk = Test.TestEqual(FString::Printf(TEXT("%s: nine skid actions"), Stage), Actions.Num(), 9);
		for (const UInputAction* Action : Actions)
		{
			const int32 Expected = Action == PC.GetFireAction() ? 2 : 1;
			bOk &= Test.TestEqual(FString::Printf(TEXT("%s: expected bindings per action"), Stage), PC.CountBindingsFor(Action), Expected);
		}
		bOk &= Test.TestEqual(FString::Printf(TEXT("%s: one mapping context active"), Stage), PC.CountActiveMappingContexts(), 1);
		return bOk;
	}

	/** The active context is the one for the active scheme. */
	bool ContextMatchesScheme(FAutomationTestBase& Test, const ASkidPatrolPlayerController& PC, const TCHAR* Stage)
	{
		const UInputMappingContext* Expected = PC.GetActiveScheme() == ESkidControlScheme::Classic ? PC.GetClassicContext() : PC.GetModernContext();
		return Test.TestTrue(FString::Printf(TEXT("%s: active context matches the scheme"), Stage), Expected != nullptr && PC.GetActiveContext() == Expected);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidControlsSwitchStress, "SkidPatrol.Game.Controls.SwitchStress", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidControlsSwitchStress::RunTest(const FString& Parameters)
{
	FSkidGameWorld W;
	if (!TestTrue(TEXT("game mode spawned a controller with a pawn"), StartControlsWorld(W)))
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

	const int32 StartCount = PC->GetSchemeSwitchCount();
	bool bOk = true;
	for (int32 I = 0; I < 10; ++I)
	{
		// Hold W on some switches and Shift on others, so switches happen with keys down.
		W.SetKey(EKeys::W, I % 3 == 0);
		W.SetKey(EKeys::LeftShift, I % 4 == 1);
		PC->ToggleControlScheme();
		W.Tick(2);
		bOk &= BindingsIntact(*this, *PC, *FString::Printf(TEXT("switch %d"), I + 1));
		bOk &= ContextMatchesScheme(*this, *PC, *FString::Printf(TEXT("switch %d"), I + 1));
	}
	TestEqual(TEXT("ten switches counted"), PC->GetSchemeSwitchCount(), StartCount + 10);

	// Release everything, then coast: speed may only fall.
	W.SetKey(EKeys::W, false);
	W.SetKey(EKeys::LeftShift, false);
	W.Tick(1);
	const float Start = Move->GetSpeed();
	W.Tick(10);
	const float End = Move->GetSpeed();
	TestTrue(FString::Printf(TEXT("speed does not rise after release (%.2f -> %.2f)"), Start, End), End <= Start + 1e-3f);
	return bOk;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidControlsHeldKeyNewMeaning, "SkidPatrol.Game.Controls.HeldKeyNewMeaning", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidControlsHeldKeyNewMeaning::RunTest(const FString& Parameters)
{
	FSkidGameWorld W;
	if (!TestTrue(TEXT("game mode spawned a controller with a pawn"), StartControlsWorld(W)))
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

	// Classic: holding W drives the hull along its heading, which points at 90 degrees.
	Move->SetSkidHeadingDeg(90.f);
	TestTrue(TEXT("starts on Classic from the course override"), PC->GetActiveScheme() == ESkidControlScheme::Classic);
	W.SetKey(EKeys::W, true);
	W.Tick(30);

	// Switch to Modern with W still held. W now means camera-forward, which is world +X at yaw 0.
	PC->ToggleControlScheme();
	W.Tick(60);
	TestTrue(FString::Printf(TEXT("hull turns to camera-forward after the switch (heading %.2f)"), Move->GetHeadingDeg()), FMath::Abs(Move->GetHeadingDeg()) < 5.f);
	TestTrue(FString::Printf(TEXT("held W now drives along +X (velocity X %.1f)"), Move->GetSkidVelocity().X), Move->GetSkidVelocity().X > 0.f);

	W.SetKey(EKeys::W, false);
	W.Tick(1);
	const float Start = Move->GetSpeed();
	W.Tick(1);
	TestTrue(FString::Printf(TEXT("releasing W does not add speed (%.2f -> %.2f)"), Start, Move->GetSpeed()), Move->GetSpeed() <= Start + 1e-3f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidControlsModernBackKey, "SkidPatrol.Game.Controls.ModernBackKey", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidControlsModernBackKey::RunTest(const FString& Parameters)
{
	FSkidGameWorld W;
	if (!TestTrue(TEXT("game mode spawned a controller with a pawn"), StartControlsWorld(W)))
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
	PC->SetControlScheme(ESkidControlScheme::Modern);
	W.Tick(2);

	// Camera yaw is 0 here, so camera-up is world +X. S must be camera-down only: (-1, 0) in the world, with no sideways part.
	W.SetKey(EKeys::W, true);
	W.Tick(2);
	TestTrue(FString::Printf(TEXT("W alone gives +X (%s)"), *Move->GetHeldMoveIntent().ToString()),
		Move->GetHeldMoveIntent().Equals(FVector2D(1.f, 0.f), 1e-3f));
	W.SetKey(EKeys::W, false);

	W.SetKey(EKeys::S, true);
	W.Tick(2);
	TestTrue(FString::Printf(TEXT("S alone gives -X and nothing sideways (%s)"), *Move->GetHeldMoveIntent().ToString()),
		Move->GetHeldMoveIntent().Equals(FVector2D(-1.f, 0.f), 1e-3f));

	W.SetKey(EKeys::W, true);
	W.Tick(2);
	TestTrue(FString::Printf(TEXT("W+S cancel to zero (%s)"), *Move->GetHeldMoveIntent().ToString()),
		Move->GetHeldMoveIntent().IsNearlyZero(1e-3f));

	W.SetKey(EKeys::W, false);
	W.SetKey(EKeys::S, false);
	W.Tick(2);
	TestTrue(TEXT("intent is zero after release"), Move->GetHeldMoveIntent().IsNearlyZero(1e-3f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidControlsStatePreserved, "SkidPatrol.Game.Controls.StatePreserved", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidControlsStatePreserved::RunTest(const FString& Parameters)
{
	FSkidGameWorld W;
	if (!TestTrue(TEXT("game mode spawned a controller with a pawn"), StartControlsWorld(W)))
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
	Move->SetSkidVelocity(FVector2D(500.0, 300.0));
	Move->SetSkidHeadingDeg(30.f);

	const FVector2D Velocity = Move->GetSkidVelocity();
	const float Heading = Move->GetHeadingDeg();
	const FVector Location = Skid->GetActorLocation();

	// No tick between the two reads: the switch itself must not move the state.
	PC->SetControlScheme(ESkidControlScheme::Modern);

	TestTrue(TEXT("velocity is unchanged by a switch"), Move->GetSkidVelocity() == Velocity);
	TestEqual(TEXT("heading is unchanged by a switch"), Move->GetHeadingDeg(), Heading);
	TestTrue(TEXT("location is unchanged by a switch"), Skid->GetActorLocation() == Location);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidControlsTabKeySwitches, "SkidPatrol.Game.Controls.TabKeySwitches", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidControlsTabKeySwitches::RunTest(const FString& Parameters)
{
	FSkidGameWorld W;
	if (!TestTrue(TEXT("game mode spawned a controller with a pawn"), StartControlsWorld(W)))
	{
		return false;
	}
	ASkidPatrolPlayerController* PC = W.Controller;
	ASkidPatrolHUD* HUD = W.World->SpawnActor<ASkidPatrolHUD>(ASkidPatrolHUD::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator);
	if (!TestNotNull(TEXT("HUD spawned"), HUD))
	{
		return false;
	}
	HUD->PlayerOwner = PC;

	TestEqual(TEXT("HUD shows the course override first"), HUD->GetSchemeLabelText(), FString(TEXT("Controls: Classic (course override)")));

	const int32 Before = PC->GetSchemeSwitchCount();
	W.SetKey(EKeys::Tab, true);
	W.Tick(1);
	W.SetKey(EKeys::Tab, false);
	W.Tick(1);

	TestEqual(TEXT("one Tab press switches once"), PC->GetSchemeSwitchCount(), Before + 1);
	TestTrue(TEXT("Tab selects Modern"), PC->GetActiveScheme() == ESkidControlScheme::Modern);
	TestEqual(TEXT("HUD label drops the override once chosen"), HUD->GetSchemeLabelText(), FString(TEXT("Controls: Modern")));
	BindingsIntact(*this, *PC, TEXT("after Tab"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidControlsSettingSwitches, "SkidPatrol.Game.Controls.SettingSwitches", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidControlsSettingSwitches::RunTest(const FString& Parameters)
{
	FSkidGameWorld W;
	if (!TestTrue(TEXT("game mode spawned a controller with a pawn"), StartControlsWorld(W)))
	{
		return false;
	}
	ASkidPatrolPlayerController* PC = W.Controller;

	USkidPatrolSettings::SetControlSchemeGlobal(ESkidControlScheme::Classic);
	TestTrue(TEXT("setting Classic switches the live controller"), PC->GetActiveScheme() == ESkidControlScheme::Classic);
	TestFalse(TEXT("a setting change is a runtime choice"), PC->IsCourseOverrideActive());
	BindingsIntact(*this, *PC, TEXT("setting Classic"));
	ContextMatchesScheme(*this, *PC, TEXT("setting Classic"));

	USkidPatrolSettings::SetControlSchemeGlobal(ESkidControlScheme::Modern);
	TestTrue(TEXT("setting Modern switches the live controller"), PC->GetActiveScheme() == ESkidControlScheme::Modern);
	BindingsIntact(*this, *PC, TEXT("setting Modern"));
	ContextMatchesScheme(*this, *PC, TEXT("setting Modern"));

	// Leave the project default in place for later tests.
	USkidPatrolSettings::SetControlSchemeGlobal(ESkidControlScheme::Modern);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidControlsCourseOverrideInitial, "SkidPatrol.Game.Controls.CourseOverrideInitial", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidControlsCourseOverrideInitial::RunTest(const FString& Parameters)
{
	FSkidGameWorld W;
	if (!TestTrue(TEXT("game mode spawned a controller with a pawn"), StartControlsWorld(W)))
	{
		return false;
	}
	ASkidPatrolPlayerController* PC = W.Controller;
	ASkidPawn* Skid = Cast<ASkidPawn>(PC->GetPawn());
	if (!TestNotNull(TEXT("skid pawn"), Skid))
	{
		return false;
	}

	TestTrue(TEXT("fresh possession: the course override is active"), PC->IsCourseOverrideActive());
	TestTrue(TEXT("fresh possession: the course scheme is Classic"), PC->GetActiveScheme() == ESkidControlScheme::Classic);

	PC->ToggleControlScheme();
	TestFalse(TEXT("a runtime choice ends the override"), PC->IsCourseOverrideActive());

	PC->UnPossess();
	PC->Possess(Skid);
	TestFalse(TEXT("the override stays ended after re-possession"), PC->IsCourseOverrideActive());
	TestTrue(TEXT("the runtime choice survives re-possession"), PC->GetActiveScheme() == ESkidControlScheme::Modern);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidControlsAimHeldAcrossSwitch, "SkidPatrol.Game.Controls.AimHeldAcrossSwitch", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidControlsAimHeldAcrossSwitch::RunTest(const FString& Parameters)
{
	FSkidGameWorld W;
	if (!TestTrue(TEXT("game mode spawned a controller with a pawn"), StartControlsWorld(W)))
	{
		return false;
	}
	ASkidPatrolPlayerController* PC = W.Controller;

	// Cursor ray that meets the hover plane (Z 200) at (800, 0) from a skid at the origin.
	FSkidFrameInput In;
	In.bCursorValid = true;
	In.CursorOrigin = FVector(0.f, 0.f, 1000.f);
	In.CursorDir = FVector(1.f, 0.f, -1.f).GetSafeNormal();
	PC->ApplyFrameInput(In);
	TestTrue(TEXT("cursor sets aim"), PC->HasAim());
	TestNearlyEqual(TEXT("aim lands at (800, 0) (X)"), PC->GetAimPoint().X, 800.0, 1.0);
	TestNearlyEqual(TEXT("aim lands at (800, 0) (Y)"), PC->GetAimPoint().Y, 0.0, 1.0);

	const FVector2D Aim = PC->GetAimPoint();
	PC->ToggleControlScheme();
	TestTrue(TEXT("aim is unchanged by the switch"), PC->GetAimPoint() == Aim);
	TestTrue(TEXT("aim is still held after the switch"), PC->HasAim());

	// One engine tick with no cursor in the window: aim still holds.
	W.Tick(1);
	TestTrue(TEXT("aim is unchanged after a tick with no cursor"), PC->GetAimPoint() == Aim);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidControlsStickAimSurvivesRestingCursor, "SkidPatrol.Game.Controls.StickAimSurvivesRestingCursor", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidControlsStickAimSurvivesRestingCursor::RunTest(const FString& Parameters)
{
	FSkidGameWorld W;
	if (!TestTrue(TEXT("game mode spawned a controller with a pawn"), StartControlsWorld(W)))
	{
		return false;
	}
	ASkidPatrolPlayerController* PC = W.Controller;

	// A cursor resting in the window: its ray meets the hover plane at (800, 0).
	FSkidFrameInput Rest;
	Rest.bCursorValid = true;
	Rest.CursorScreen = FVector2D(640.0, 360.0);
	Rest.CursorOrigin = FVector(0.f, 0.f, 1000.f);
	Rest.CursorDir = FVector(1.f, 0.f, -1.f).GetSafeNormal();

	PC->ApplyFrameInput(Rest);
	TestNearlyEqual(TEXT("the first cursor sample sets aim (X)"), PC->GetAimPoint().X, 800.0, 1.0);

	// The right stick takes aim (straight up the screen: +Y here).
	FSkidFrameInput Stick = Rest;
	Stick.AimStick = FVector2D(0.0, 1.0);
	PC->ApplyFrameInput(Stick);
	const FVector2D StickAim = PC->GetAimPoint();
	TestTrue(TEXT("stick aim differs from the cursor aim"), !StickAim.Equals(FVector2D(800.0, 0.0), 1.0));
	TestTrue(TEXT("stick aims along +Y"), StickAim.Y > 100.0 && FMath::Abs(StickAim.X) < 1.0);

	// The stick returns to centre while the stationary cursor is still in the window: the held aim must survive.
	FSkidFrameInput Centre = Rest;
	Centre.AimStick = FVector2D::ZeroVector;
	for (int32 I = 0; I < 5; ++I)
	{
		PC->ApplyFrameInput(Centre);
	}
	TestTrue(TEXT("a resting cursor does not overwrite the held stick aim"), PC->GetAimPoint().Equals(StickAim, 1e-3));

	// Even if the camera shifts the ray under the resting cursor, the stick aim stays held.
	FSkidFrameInput Shifted = Centre;
	Shifted.CursorOrigin = FVector(300.f, 0.f, 1000.f);
	PC->ApplyFrameInput(Shifted);
	TestTrue(TEXT("a resting cursor under a moving camera still does not take aim"), PC->GetAimPoint().Equals(StickAim, 1e-3));

	// Moving the mouse takes aim back, and from then on the ray is re-evaluated each frame.
	FSkidFrameInput Moved = Shifted;
	Moved.CursorScreen = FVector2D(700.0, 360.0);
	PC->ApplyFrameInput(Moved);
	TestNearlyEqual(TEXT("a moved cursor takes aim (X)"), PC->GetAimPoint().X, 1100.0, 1.0);

	FSkidFrameInput CameraMoved = Moved;
	CameraMoved.CursorOrigin = FVector(500.f, 0.f, 1000.f);
	PC->ApplyFrameInput(CameraMoved);
	TestNearlyEqual(TEXT("the mouse aim follows the camera under a fixed cursor (X)"), PC->GetAimPoint().X, 1300.0, 1.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkidControlsHintPerScheme, "SkidPatrol.Game.Controls.HintPerScheme", EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)
bool FSkidControlsHintPerScheme::RunTest(const FString& Parameters)
{
	const FString Classic = ASkidPatrolHUD::ControlsHintFor(ESkidControlScheme::Classic);
	const FString Modern = ASkidPatrolHUD::ControlsHintFor(ESkidControlScheme::Modern);
	TestTrue(TEXT("the two hints differ"), Classic != Modern);
	TestTrue(TEXT("Classic hint names Tab"), Classic.Contains(TEXT("Tab")));
	TestTrue(TEXT("Modern hint names Tab"), Modern.Contains(TEXT("Tab")));

	TArray<FVector2D> Ring;
	ASkidPatrolHUD::ReticleRingPoints(FVector2D(640.0, 360.0), ASkidPatrolHUD::ReticleRadiusPx, ASkidPatrolHUD::ReticleSegments, Ring);
	TestEqual(TEXT("reticle ring has 24 points"), Ring.Num(), ASkidPatrolHUD::ReticleSegments);
	bool bOnRadius = true;
	for (const FVector2D& P : Ring)
	{
		bOnRadius &= FMath::Abs(FVector2D::Distance(P, FVector2D(640.0, 360.0)) - ASkidPatrolHUD::ReticleRadiusPx) <= 1e-3;
	}
	TestTrue(TEXT("every reticle point is 18 px from the centre"), bOnRadius);
	return true;
}

#endif
