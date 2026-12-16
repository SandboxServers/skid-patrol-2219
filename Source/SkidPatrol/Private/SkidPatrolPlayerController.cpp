// Skid Patrol 2219

#include "SkidPatrolPlayerController.h"
#include "SkidPatrolCameraManager.h"
#include "SkidPatrolGameMode.h"
#include "SkidPawn.h"
#include "SkidHoverMovementComponent.h"
#include "SkidCombatComponent.h"
#include "SkidCombatFeedbackPresenter.h"
#include "SkidPracticeDrone.h"
#include "SkidInterceptRun.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "EnhancedActionKeyMapping.h"
#include "EnhancedPlayerInput.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "InputModifiers.h"
#include "InputTriggers.h"
#include "InputCoreTypes.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Camera/PlayerCameraManager.h"
#include "Framework/Application/SlateApplication.h"

DEFINE_LOG_CATEGORY_STATIC(LogSkidControls, Log, All);

namespace
{
	UInputAction* NewInputAction(UObject* Outer, EInputActionValueType ValueType)
	{
		UInputAction* Action = NewObject<UInputAction>(Outer);
		Action->ValueType = ValueType;
		// The engine default takes the highest absolute value, so W and S held together would give +1 or -1.
		// Axis actions must sum their keys so opposing keys cancel to zero.
		Action->AccumulationBehavior = EInputActionAccumulationBehavior::Cumulative;
		return Action;
	}

	const TCHAR* SchemeName(ESkidControlScheme Scheme)
	{
		return Scheme == ESkidControlScheme::Classic ? TEXT("Classic") : TEXT("Modern");
	}

	/** The same frame with every control zeroed. Cursor and camera stay, so the aim still follows the mouse. */
	FSkidFrameInput LockedInput(const FSkidFrameInput& Source)
	{
		FSkidFrameInput Locked = Source;
		Locked.Throttle = 0.f;
		Locked.Steer = 0.f;
		Locked.Move = FVector2D::ZeroVector;
		Locked.AimStick = FVector2D::ZeroVector;
		Locked.bBoost = false;
		Locked.bFire = false;
		return Locked;
	}
}

ASkidPatrolPlayerController::ASkidPatrolPlayerController()
{
	PlayerCameraManagerClass = ASkidPatrolCameraManager::StaticClass();
	bShowMouseCursor = true;
}

void ASkidPatrolPlayerController::BuildInput()
{
	if (bInputBuilt)
	{
		return;
	}
	bInputBuilt = true;

	ThrottleAction = NewInputAction(this, EInputActionValueType::Axis1D);
	SteerAction = NewInputAction(this, EInputActionValueType::Axis1D);
	MoveAction = NewInputAction(this, EInputActionValueType::Axis2D);
	AimStickAction = NewInputAction(this, EInputActionValueType::Axis2D);
	BoostAction = NewInputAction(this, EInputActionValueType::Boolean);
	ResetAction = NewInputAction(this, EInputActionValueType::Boolean);
	QuitAction = NewInputAction(this, EInputActionValueType::Boolean);
	ToggleSchemeAction = NewInputAction(this, EInputActionValueType::Boolean);
	FireAction = NewInputAction(this, EInputActionValueType::Boolean);
	AdvanceAction = NewInputAction(this, EInputActionValueType::Boolean);
	SkipAction = NewInputAction(this, EInputActionValueType::Boolean);

	// Classic: rotate-and-thrust.
	ClassicContext = NewObject<UInputMappingContext>(this);

	// Throttle: W forward, S reverse. Holding both sums to zero.
	ClassicContext->MapKey(ThrottleAction, EKeys::W);
	ClassicContext->MapKey(ThrottleAction, EKeys::S).Modifiers.Add(NewObject<UInputModifierNegate>(ClassicContext));

	// Steer: D right (+1 in the model), A left.
	ClassicContext->MapKey(SteerAction, EKeys::D);
	ClassicContext->MapKey(SteerAction, EKeys::A).Modifiers.Add(NewObject<UInputModifierNegate>(ClassicContext));

	ClassicContext->MapKey(BoostAction, EKeys::LeftShift);

	// Reset, quit and scheme fire once per press, never while held.
	// One retry input per device: R, and the gamepad's left special button. Scheme toggle keeps Tab only.
	ClassicContext->MapKey(ResetAction, EKeys::R).Triggers.Add(NewObject<UInputTriggerPressed>(ClassicContext));
	ClassicContext->MapKey(ResetAction, EKeys::Gamepad_Special_Left).Triggers.Add(NewObject<UInputTriggerPressed>(ClassicContext));
	ClassicContext->MapKey(QuitAction, EKeys::Escape).Triggers.Add(NewObject<UInputTriggerPressed>(ClassicContext));
	ClassicContext->MapKey(ToggleSchemeAction, EKeys::Tab).Triggers.Add(NewObject<UInputTriggerPressed>(ClassicContext));

	// Fire is held: the value is polled each frame, and a press also latches a tap for the fixed step.
	ClassicContext->MapKey(FireAction, EKeys::SpaceBar);
	ClassicContext->MapKey(FireAction, EKeys::LeftMouseButton);
	ClassicContext->MapKey(FireAction, EKeys::Gamepad_RightTriggerAxis);

	// Scenes: Advance is Enter or the south face button, Skip is Backspace or the east face button. Both fire once per
	// press, in both schemes, so a mashed key is one event each time and never holds.
	ClassicContext->MapKey(AdvanceAction, EKeys::Enter).Triggers.Add(NewObject<UInputTriggerPressed>(ClassicContext));
	ClassicContext->MapKey(AdvanceAction, EKeys::Gamepad_FaceButton_Bottom).Triggers.Add(NewObject<UInputTriggerPressed>(ClassicContext));
	ClassicContext->MapKey(SkipAction, EKeys::BackSpace).Triggers.Add(NewObject<UInputTriggerPressed>(ClassicContext));
	ClassicContext->MapKey(SkipAction, EKeys::Gamepad_FaceButton_Right).Triggers.Add(NewObject<UInputTriggerPressed>(ClassicContext));

	// Modern: WASD or left stick gives camera-relative intent. The right stick aims. The mouse aims by cursor ray.
	// The dead zone is applied in code (FSkidModernControls::ShapeMoveIntent), so the stick has no modifier.
	ModernContext = NewObject<UInputMappingContext>(this);

	// W is +Y in camera space: the 1D key value is swizzled onto Y. S negates it. D is +X; A negates it.
	ModernContext->MapKey(MoveAction, EKeys::W).Modifiers.Add(NewObject<UInputModifierSwizzleAxis>(ModernContext));
	// MapKey appends a new mapping on every call, so S keeps one reference and gets both modifiers, swizzle first, then negate: (0,-1).
	FEnhancedActionKeyMapping& BackMapping = ModernContext->MapKey(MoveAction, EKeys::S);
	BackMapping.Modifiers.Add(NewObject<UInputModifierSwizzleAxis>(ModernContext));
	BackMapping.Modifiers.Add(NewObject<UInputModifierNegate>(ModernContext));
	ModernContext->MapKey(MoveAction, EKeys::D);
	ModernContext->MapKey(MoveAction, EKeys::A).Modifiers.Add(NewObject<UInputModifierNegate>(ModernContext));
	ModernContext->MapKey(MoveAction, EKeys::Gamepad_Left2D);
	ModernContext->MapKey(AimStickAction, EKeys::Gamepad_Right2D);

	ModernContext->MapKey(BoostAction, EKeys::LeftShift);
	ModernContext->MapKey(ResetAction, EKeys::R).Triggers.Add(NewObject<UInputTriggerPressed>(ModernContext));
	ModernContext->MapKey(ResetAction, EKeys::Gamepad_Special_Left).Triggers.Add(NewObject<UInputTriggerPressed>(ModernContext));
	ModernContext->MapKey(QuitAction, EKeys::Escape).Triggers.Add(NewObject<UInputTriggerPressed>(ModernContext));
	ModernContext->MapKey(ToggleSchemeAction, EKeys::Tab).Triggers.Add(NewObject<UInputTriggerPressed>(ModernContext));

	ModernContext->MapKey(FireAction, EKeys::SpaceBar);
	ModernContext->MapKey(FireAction, EKeys::LeftMouseButton);
	ModernContext->MapKey(FireAction, EKeys::Gamepad_RightTriggerAxis);

	ModernContext->MapKey(AdvanceAction, EKeys::Enter).Triggers.Add(NewObject<UInputTriggerPressed>(ModernContext));
	ModernContext->MapKey(AdvanceAction, EKeys::Gamepad_FaceButton_Bottom).Triggers.Add(NewObject<UInputTriggerPressed>(ModernContext));
	ModernContext->MapKey(SkipAction, EKeys::BackSpace).Triggers.Add(NewObject<UInputTriggerPressed>(ModernContext));
	ModernContext->MapKey(SkipAction, EKeys::Gamepad_FaceButton_Right).Triggers.Add(NewObject<UInputTriggerPressed>(ModernContext));
}

void ASkidPatrolPlayerController::BindSkidActions(UEnhancedInputComponent* EnhancedInput)
{
	if (!EnhancedInput || BoundInputComponent.Get() == EnhancedInput)
	{
		return;
	}
	BuildInput();
	BoundInputComponent = EnhancedInput;

	// Polled values: each action is bound once, whatever the scheme, so the contexts never stack bindings.
	EnhancedInput->BindActionValue(ThrottleAction);
	EnhancedInput->BindActionValue(SteerAction);
	EnhancedInput->BindActionValue(MoveAction);
	EnhancedInput->BindActionValue(AimStickAction);
	EnhancedInput->BindActionValue(BoostAction);
	EnhancedInput->BindAction(ResetAction, ETriggerEvent::Triggered, this, &ASkidPatrolPlayerController::OnResetPressed);
	EnhancedInput->BindAction(QuitAction, ETriggerEvent::Triggered, this, &ASkidPatrolPlayerController::OnQuitPressed);
	EnhancedInput->BindAction(ToggleSchemeAction, ETriggerEvent::Triggered, this, &ASkidPatrolPlayerController::OnToggleSchemePressed);
	EnhancedInput->BindActionValue(FireAction);
	EnhancedInput->BindAction(FireAction, ETriggerEvent::Started, this, &ASkidPatrolPlayerController::OnFirePressed);
	EnhancedInput->BindAction(AdvanceAction, ETriggerEvent::Triggered, this, &ASkidPatrolPlayerController::OnAdvancePressed);
	EnhancedInput->BindAction(SkipAction, ETriggerEvent::Triggered, this, &ASkidPatrolPlayerController::OnSkipPressed);
}

void ASkidPatrolPlayerController::BeginPlay()
{
	Super::BeginPlay();
	// Focus changes arrive from Slate. A headless run has no Slate application, so the delegate is only bound when it exists.
	if (FSlateApplication::IsInitialized() && !ActivationHandle.IsValid())
	{
		ActivationHandle = FSlateApplication::Get().OnApplicationActivationStateChanged().AddUObject(this, &ASkidPatrolPlayerController::HandleActivationChanged);
	}
}

void ASkidPatrolPlayerController::HandleActivationChanged(bool bActive)
{
	SetWindowFocused(bActive);
}

void ASkidPatrolPlayerController::SetWindowFocused(bool bFocused)
{
	if (bWindowFocused == bFocused)
	{
		return;
	}
	bWindowFocused = bFocused;
	if (!bFocused)
	{
		// Held keys do not survive a focus change: the skid coasts and nothing fires until focus returns.
		if (ASkidPawn* Skid = Cast<ASkidPawn>(GetPawn()))
		{
			Skid->GetSkidMovement()->ClearHeldInput();
		}
		if (USkidCombatComponent* Combat = GetCombat())
		{
			Combat->SetFireHeld(false);
		}
	}
}

void ASkidPatrolPlayerController::OnAdvancePressed()
{
	if (!bWindowFocused || IsScriptedInput())
	{
		return;
	}
	if (ASkidPatrolGameMode* Mode = GetWorld() ? GetWorld()->GetAuthGameMode<ASkidPatrolGameMode>() : nullptr)
	{
		Mode->AdvanceScene();
	}
}

void ASkidPatrolPlayerController::OnSkipPressed()
{
	if (!bWindowFocused || IsScriptedInput())
	{
		return;
	}
	if (ASkidPatrolGameMode* Mode = GetWorld() ? GetWorld()->GetAuthGameMode<ASkidPatrolGameMode>() : nullptr)
	{
		Mode->SkipScene();
	}
}

bool ASkidPatrolPlayerController::IsRunHeld() const
{
	const USkidInterceptRun* Run = GetActiveRun();
	return Run && Run->IsHeld();
}

void ASkidPatrolPlayerController::RetryRun()
{
	if (ASkidPatrolGameMode* Mode = GetWorld() ? GetWorld()->GetAuthGameMode<ASkidPatrolGameMode>() : nullptr)
	{
		if (Mode->GetInterceptRun())
		{
			Mode->NotifyRetry();
			return;
		}
	}
	DoReset();
}

void ASkidPatrolPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();
	BindSkidActions(Cast<UEnhancedInputComponent>(InputComponent));
}

void ASkidPatrolPlayerController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);
	BuildInput();
	BindSkidActions(Cast<UEnhancedInputComponent>(InputComponent));

	if (!bSettingsBound)
	{
		GetMutableDefault<USkidPatrolSettings>()->OnControlSchemeChanged.AddUObject(this, &ASkidPatrolPlayerController::OnSettingsSchemeChanged);
		bSettingsBound = true;
	}

	// Input is sampled in PlayerTick; the movement component must run after that, so the frame's input is current.
	if (ASkidPawn* Skid = Cast<ASkidPawn>(InPawn))
	{
		Skid->GetSkidMovement()->AddTickPrerequisiteActor(this);
	}

	EnsureCombatRig(Cast<ASkidPawn>(InPawn));
	AttachInterceptRun();

	// The practice drone sits at the skid's hover height, so the shot line meets its collision. The hover plane is
	// captured when the pawn begins play, so it is known here.
	if (ASkidPawn* Skid = Cast<ASkidPawn>(InPawn))
	{
		USkidHoverMovementComponent* Movement = Skid->GetSkidMovement();
		ASkidPatrolGameMode* Mode = GetWorld() ? Cast<ASkidPatrolGameMode>(GetWorld()->GetAuthGameMode()) : nullptr;
		if (Mode && Movement && Movement->IsHoverPlaneCaptured())
		{
			if (ASkidPracticeDrone* Drone = Mode->GetPracticeDrone())
			{
				Drone->PlaceAtHover(Movement->GetHoverZ());
			}
		}
	}

	// Remove first, inside ApplyContextFor, so re-possession never stacks a context.
	ApplyContextFor(GetActiveScheme());
}

void ASkidPatrolPlayerController::OnUnPossess()
{
	if (ASkidPawn* Skid = Cast<ASkidPawn>(GetPawn()))
	{
		Skid->GetSkidMovement()->RemoveTickPrerequisiteActor(this);
		// An unpossessed pawn must not keep firing on a button nobody is sampling.
		if (USkidCombatComponent* Combat = Skid->FindComponentByClass<USkidCombatComponent>())
		{
			Combat->SetFireHeld(false);
		}
	}
	if (USkidInterceptRun* Run = GetActiveRun())
	{
		Run->UnbindFromSkid();
	}
	Super::OnUnPossess();
}

void ASkidPatrolPlayerController::EnsureCombatRig(ASkidPawn* Skid)
{
	if (!Skid)
	{
		return;
	}

	USkidCombatComponent* Combat = Skid->FindComponentByClass<USkidCombatComponent>();
	if (!Combat)
	{
		Combat = NewObject<USkidCombatComponent>(Skid);
		Skid->AddInstanceComponent(Combat);
		Combat->RegisterComponent();
	}
	Combat->BindToStepSource(Skid->GetSkidMovement());
	// A retry resets the gun's heat and trigger through the pawn's reset event, whatever path reset the skid.
	Combat->BindToPawnReset(Skid);

	USkidCombatFeedbackPresenter* Presenter = Skid->FindComponentByClass<USkidCombatFeedbackPresenter>();
	if (!Presenter)
	{
		Presenter = NewObject<USkidCombatFeedbackPresenter>(Skid);
		Skid->AddInstanceComponent(Presenter);
		Presenter->RegisterComponent();
	}
	if (const ASkidPatrolGameMode* Mode = GetSkidGameMode())
	{
		Presenter->SetCueSet(Mode->LoadCombatCues());
	}
	Presenter->Bind(Combat);

	EnsureDroneRegistered();
}

void ASkidPatrolPlayerController::EnsureDroneRegistered()
{
	USkidCombatComponent* Combat = GetCombat();
	const ASkidPatrolGameMode* Mode = GetSkidGameMode();
	if (Combat && Mode)
	{
		Combat->RegisterTarget(Mode->GetPracticeDrone());
	}
}

USkidCombatComponent* ASkidPatrolPlayerController::GetCombat() const
{
	const ASkidPawn* Skid = Cast<ASkidPawn>(GetPawn());
	return Skid ? Skid->FindComponentByClass<USkidCombatComponent>() : nullptr;
}

void ASkidPatrolPlayerController::OnFirePressed()
{
	if (IsScriptedInput())
	{
		return;
	}
	if (USkidCombatComponent* Combat = GetCombat())
	{
		Combat->LatchFireTap();
	}
}

void ASkidPatrolPlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (bSettingsBound)
	{
		GetMutableDefault<USkidPatrolSettings>()->OnControlSchemeChanged.RemoveAll(this);
		bSettingsBound = false;
	}
	if (ActivationHandle.IsValid() && FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().OnApplicationActivationStateChanged().Remove(ActivationHandle);
	}
	ActivationHandle.Reset();
	Super::EndPlay(EndPlayReason);
}

void ASkidPatrolPlayerController::ApplyContextFor(ESkidControlScheme Scheme)
{
	AppliedScheme = Scheme;
	bContextApplied = false;
	if (!ClassicContext || !ModernContext)
	{
		return;
	}
	const ULocalPlayer* LocalPlayer = GetLocalPlayer();
	UEnhancedInputLocalPlayerSubsystem* Subsystem = LocalPlayer ? LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr;
	if (!Subsystem)
	{
		return;
	}

	// Both contexts out, one in. Forced immediately, and held keys are rebuilt from device state, so a key held
	// across the switch acts on its new meaning straight away.
	FModifyContextOptions Options;
	Options.bForceImmediately = true;
	Options.bIgnoreAllPressedKeysUntilRelease = false;
	Subsystem->RemoveMappingContext(ClassicContext, Options);
	Subsystem->RemoveMappingContext(ModernContext, Options);
	Subsystem->AddMappingContext(Scheme == ESkidControlScheme::Classic ? ClassicContext : ModernContext, 0, Options);
	bContextApplied = true;
}

void ASkidPatrolPlayerController::SetControlScheme(ESkidControlScheme NewScheme)
{
	// A scripted run keeps the scheme it started with; no runtime choice can change it.
	if (IsScriptedInput())
	{
		return;
	}

	// The choice is always stored, so it applies at possession even when stored before the input exists.
	RuntimeScheme = NewScheme;
	if (!bInputBuilt || (bContextApplied && NewScheme == AppliedScheme))
	{
		return;
	}

	ApplyContextFor(NewScheme);

	// Velocity, heading, position and the boost cap stay. Only the held input is cleared; the next frame samples the new scheme.
	if (ASkidPawn* Skid = Cast<ASkidPawn>(GetPawn()))
	{
		Skid->GetSkidMovement()->ClearHeldInput();
	}
	Aim.Hold();
	++SchemeSwitchCount;
	UE_LOG(LogSkidControls, Log, TEXT("Control scheme: %s (switch %d)"), SchemeName(NewScheme), SchemeSwitchCount);
}

void ASkidPatrolPlayerController::ToggleControlScheme()
{
	SetControlScheme(GetActiveScheme() == ESkidControlScheme::Classic ? ESkidControlScheme::Modern : ESkidControlScheme::Classic);
}

void ASkidPatrolPlayerController::OnToggleSchemePressed()
{
	if (IsScriptedInput())
	{
		return;
	}
	ToggleControlScheme();
}

void ASkidPatrolPlayerController::OnSettingsSchemeChanged(ESkidControlScheme NewScheme)
{
	SetControlScheme(NewScheme);
}

ESkidControlScheme ASkidPatrolPlayerController::GetActiveScheme() const
{
	if (RuntimeScheme.IsSet())
	{
		return RuntimeScheme.GetValue();
	}
	const ASkidPatrolGameMode* Mode = GetSkidGameMode();
	return Mode ? Mode->GetEffectiveControlScheme() : USkidPatrolSettings::Get().ControlScheme;
}

bool ASkidPatrolPlayerController::IsCourseOverrideActive() const
{
	const ASkidPatrolGameMode* Mode = GetSkidGameMode();
	return !RuntimeScheme.IsSet() && Mode && Mode->bOverrideControlScheme;
}

const ASkidPatrolGameMode* ASkidPatrolPlayerController::GetSkidGameMode() const
{
	const ASkidPatrolGameMode* Mode = GetWorld() ? GetWorld()->GetAuthGameMode<ASkidPatrolGameMode>() : nullptr;
	return Mode ? Mode : GetDefault<ASkidPatrolGameMode>();
}

const UInputMappingContext* ASkidPatrolPlayerController::GetActiveContext() const
{
	if (!bContextApplied)
	{
		return nullptr;
	}
	return AppliedScheme == ESkidControlScheme::Classic ? ClassicContext.Get() : ModernContext.Get();
}

FSkidFrameInput ASkidPatrolPlayerController::SampleFrameInput() const
{
	FSkidFrameInput In;
	In.Throttle = ReadAxis(ThrottleAction);
	In.Steer = ReadAxis(SteerAction);
	In.Move = ReadAxis2D(MoveAction);
	In.AimStick = ReadAxis2D(AimStickAction);
	In.bBoost = ReadButton(BoostAction);
	In.bFire = ReadButton(FireAction);
	In.CameraYawDeg = PlayerCameraManager ? PlayerCameraManager->GetCameraRotation().Yaw : 0.f;

	FVector Origin = FVector::ZeroVector;
	FVector Dir = FVector(1.f, 0.f, 0.f);
	In.bCursorValid = DeprojectMousePositionToWorld(Origin, Dir);
	In.CursorOrigin = Origin;
	In.CursorDir = Dir;
	float MouseX = 0.f;
	float MouseY = 0.f;
	if (GetMousePosition(MouseX, MouseY))
	{
		In.CursorScreen = FVector2D(MouseX, MouseY);
	}
	return In;
}

void ASkidPatrolPlayerController::PlayerTick(float DeltaTime)
{
	Super::PlayerTick(DeltaTime);
	// The run's real-time timers (results delay, retry lockout) move before this frame's input, so a restart requested
	// last frame has already happened when the skid takes its input.
	if (USkidInterceptRun* Run = GetActiveRun())
	{
		Run->AdvanceRealSeconds(DeltaTime);
	}
	// A run that reached its end this frame starts its post-scene (a win) or nothing (a loss). Handled once per run.
	if (ASkidPatrolGameMode* Mode = GetWorld() ? GetWorld()->GetAuthGameMode<ASkidPatrolGameMode>() : nullptr)
	{
		Mode->NotifyRunEnded();
		// The playtest recorder samples the skid's lane once per tick, after the fork.
		if (const APawn* SkidPawn = GetPawn())
		{
			const FVector Location = SkidPawn->GetActorLocation();
			Mode->NotifyPlaytestLane(FVector2D(Location.X, Location.Y));
		}
	}

	if (ScriptedSource)
	{
		// The scripted frame replaces the devices. A tick with no frame is neutral: nothing held, no reset.
		FSkidFrameInput Frame;
		if (!ScriptedSource(Frame))
		{
			Frame = FSkidFrameInput();
		}

		// The device fire action latches a tap on press; a scripted press latches on its rising edge.
		if (Frame.bFire && !bScriptedFirePrev)
		{
			if (USkidCombatComponent* Combat = GetCombat())
			{
				Combat->LatchFireTap();
			}
		}
		bScriptedFirePrev = Frame.bFire;

		ApplyFrameInput(Frame);
		return;
	}

	bScriptedFirePrev = false;
	ApplyFrameInput(SampleFrameInput());
}

void ASkidPatrolPlayerController::SetScriptedInputSource(FScriptedInputSource Source)
{
	ScriptedSource = MoveTemp(Source);
	bScriptedFirePrev = false;
	// Scripted input ignores the advance and skip keys, so a briefing already on screen would hold the run for good.
	if (ScriptedSource)
	{
		if (ASkidPatrolGameMode* Mode = GetWorld() ? GetWorld()->GetAuthGameMode<ASkidPatrolGameMode>() : nullptr)
		{
			Mode->SkipScene();
		}
	}
}

void ASkidPatrolPlayerController::ClearScriptedInputSource()
{
	ScriptedSource = nullptr;
	bScriptedFirePrev = false;
}

bool ASkidPatrolPlayerController::IsScriptedInput() const
{
	return static_cast<bool>(ScriptedSource);
}

void ASkidPatrolPlayerController::ApplyFrameInput(const FSkidFrameInput& Sampled)
{
	ASkidPawn* Skid = Cast<ASkidPawn>(GetPawn());
	if (!Skid)
	{
		return;
	}
	// Input is zeroed while the run has ended, while a scene holds the run, and while the window is unfocused.
	const bool bLocked = bGameplayInputLocked || !bWindowFocused || IsRunHeld();
	const FSkidFrameInput In = bLocked ? LockedInput(Sampled) : Sampled;

	// A scripted reset takes the same path as the reset action, before the rest of the frame applies.
	if (In.bReset)
	{
		RetryRun();
	}

	if (GetActiveScheme() == ESkidControlScheme::Modern)
	{
		// Camera-relative intent. Aim never enters this call.
		const FVector2D Intent = FSkidModernControls::CameraToWorld(FSkidModernControls::ShapeMoveIntent(In.Move), In.CameraYawDeg);
		Skid->SetModernInput(Intent, In.bBoost);
	}
	else
	{
		Skid->SetSkidInput(In.Throttle, In.Steer, In.bBoost);
	}

	// The last device to move wins. A stick outside its dead zone takes aim and the mouse stops being the source. A
	// cursor that moved takes aim back. While the mouse is the source its ray is re-evaluated every frame, because the
	// camera moves under a fixed cursor. A resting cursor never overwrites a held stick aim, so a stick returning to
	// centre holds its last value even with the mouse inside the window.
	USkidHoverMovementComponent* Move = Skid->GetSkidMovement();
	const FVector SkidLocation = Skid->GetActorLocation();
	const FVector2D SkidXY(SkidLocation.X, SkidLocation.Y);

	bool bCursorMoved = false;
	if (In.bCursorValid)
	{
		bCursorMoved = !LastCursorScreen.IsSet() || !LastCursorScreen.GetValue().Equals(In.CursorScreen, 0.5);
		LastCursorScreen = In.CursorScreen;
	}

	if (In.AimStick.Size() > FSkidModernControls::StickDeadZone)
	{
		bMouseAimActive = false;
		Aim.UpdateFromStick(In.AimStick, SkidXY);
	}
	else
	{
		if (bCursorMoved)
		{
			bMouseAimActive = true;
		}
		if (bMouseAimActive)
		{
			Aim.UpdateFromCursor(In.bCursorValid, In.CursorOrigin, In.CursorDir, Move->GetHoverZ(), SkidXY);
		}
	}

	// Fire is sampled once per frame; the fixed steps that follow read it. Modern aims at the controller's aim point
	// when it has one; Classic and a Modern with no aim fire along the heading.
	if (USkidCombatComponent* Combat = Skid->FindComponentByClass<USkidCombatComponent>())
	{
		EnsureDroneRegistered();
		Combat->SetFireHeld(In.bFire);
		Combat->SetAimSource(GetActiveScheme() == ESkidControlScheme::Modern && HasAim(), GetAimPoint());
	}
}

void ASkidPatrolPlayerController::AttachInterceptRun()
{
	USkidInterceptRun* Run = GetActiveRun();
	ASkidPawn* Skid = Cast<ASkidPawn>(GetPawn());
	USkidCombatComponent* Combat = GetCombat();
	if (Run && Skid && Combat)
	{
		Run->BindToSkid(Skid, Combat, this);
	}
}

void ASkidPatrolPlayerController::SetGameplayInputLocked(bool bLocked)
{
	bGameplayInputLocked = bLocked;
	if (!bLocked)
	{
		return;
	}
	// Held input is dropped now, not on the next frame, so the skid cannot keep thrusting after the run has ended.
	if (ASkidPawn* Skid = Cast<ASkidPawn>(GetPawn()))
	{
		Skid->GetSkidMovement()->ClearHeldInput();
	}
	if (USkidCombatComponent* Combat = GetCombat())
	{
		Combat->SetFireHeld(false);
	}
}

USkidInterceptRun* ASkidPatrolPlayerController::GetActiveRun() const
{
	const ASkidPatrolGameMode* Mode = GetSkidGameMode();
	return Mode ? Mode->GetInterceptRun() : nullptr;
}

void ASkidPatrolPlayerController::OnResetPressed()
{
	if (IsScriptedInput())
	{
		return;
	}
	// With a run, the run owns retry: it resets the skid, courier and objective together, and it is refused during the
	// lockout. An in-place reset here would move the skid during the lockout and skip the courier reset, so it is not used.
	RetryRun();
}

void ASkidPatrolPlayerController::DoReset()
{
	if (ASkidPawn* Skid = Cast<ASkidPawn>(GetPawn()))
	{
		Skid->RequestReset();
	}
	if (USkidCombatComponent* Combat = GetCombat())
	{
		Combat->ResetCombat();
	}
}

void ASkidPatrolPlayerController::OnQuitPressed()
{
	if (IsScriptedInput())
	{
		return;
	}
	// The attempt in progress is written as abandoned on quit, before the engine starts to close.
	if (ASkidPatrolGameMode* Mode = GetWorld() ? GetWorld()->GetAuthGameMode<ASkidPatrolGameMode>() : nullptr)
	{
		Mode->NotifyQuit();
	}
	ConsoleCommand(TEXT("quit"));
}

TArray<UInputAction*> ASkidPatrolPlayerController::GetSkidActions() const
{
	return {ThrottleAction, SteerAction, MoveAction, AimStickAction, BoostAction, ResetAction, QuitAction, ToggleSchemeAction, FireAction};
}

TArray<UInputAction*> ASkidPatrolPlayerController::GetSceneActions() const
{
	return {AdvanceAction, SkipAction};
}

int32 ASkidPatrolPlayerController::CountBindingsFor(const UInputAction* Action) const
{
	const UEnhancedInputComponent* EnhancedInput = BoundInputComponent.Get();
	if (!EnhancedInput || !Action)
	{
		return 0;
	}

	int32 Count = 0;
	for (const TUniquePtr<FEnhancedInputActionEventBinding>& Binding : EnhancedInput->GetActionEventBindings())
	{
		Count += Binding->GetAction() == Action ? 1 : 0;
	}
	for (const FEnhancedInputActionValueBinding& Binding : EnhancedInput->GetActionValueBindings())
	{
		Count += Binding.GetAction() == Action ? 1 : 0;
	}
	return Count;
}

int32 ASkidPatrolPlayerController::CountActiveMappingContexts() const
{
	const ULocalPlayer* LocalPlayer = GetLocalPlayer();
	const UEnhancedInputLocalPlayerSubsystem* Subsystem = LocalPlayer ? LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr;
	if (!Subsystem)
	{
		return 0;
	}
	int32 Count = 0;
	Count += (ClassicContext && Subsystem->HasMappingContext(ClassicContext)) ? 1 : 0;
	Count += (ModernContext && Subsystem->HasMappingContext(ModernContext)) ? 1 : 0;
	return Count;
}

float ASkidPatrolPlayerController::ReadAxis(const UInputAction* Action) const
{
	const UEnhancedInputComponent* EnhancedInput = BoundInputComponent.Get();
	if (!EnhancedInput || !Action)
	{
		return 0.f;
	}
	for (const FEnhancedInputActionValueBinding& Binding : EnhancedInput->GetActionValueBindings())
	{
		if (Binding.GetAction() == Action)
		{
			return Binding.GetValue().Get<float>();
		}
	}
	return 0.f;
}

FVector2D ASkidPatrolPlayerController::ReadAxis2D(const UInputAction* Action) const
{
	const UEnhancedInputComponent* EnhancedInput = BoundInputComponent.Get();
	if (!EnhancedInput || !Action)
	{
		return FVector2D::ZeroVector;
	}
	for (const FEnhancedInputActionValueBinding& Binding : EnhancedInput->GetActionValueBindings())
	{
		if (Binding.GetAction() == Action)
		{
			return Binding.GetValue().Get<FVector2D>();
		}
	}
	return FVector2D::ZeroVector;
}

bool ASkidPatrolPlayerController::ReadButton(const UInputAction* Action) const
{
	const UEnhancedInputComponent* EnhancedInput = BoundInputComponent.Get();
	if (!EnhancedInput || !Action)
	{
		return false;
	}
	for (const FEnhancedInputActionValueBinding& Binding : EnhancedInput->GetActionValueBindings())
	{
		if (Binding.GetAction() == Action)
		{
			return Binding.GetValue().Get<bool>();
		}
	}
	return false;
}
