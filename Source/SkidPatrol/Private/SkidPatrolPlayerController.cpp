// Skid Patrol 2219

#include "SkidPatrolPlayerController.h"
#include "SkidPatrolCameraManager.h"
#include "SkidPatrolGameMode.h"
#include "SkidPawn.h"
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
}

ASkidPatrolPlayerController::ASkidPatrolPlayerController()
{
	PlayerCameraManagerClass = ASkidPatrolCameraManager::StaticClass();
	bShowMouseCursor = true;
}

void ASkidPatrolPlayerController::BuildClassicInput()
{
	if (bInputBuilt)
	{
		return;
	}
	bInputBuilt = true;

	ThrottleAction = NewInputAction(this, EInputActionValueType::Axis1D);
	SteerAction = NewInputAction(this, EInputActionValueType::Axis1D);
	BoostAction = NewInputAction(this, EInputActionValueType::Boolean);
	ResetAction = NewInputAction(this, EInputActionValueType::Boolean);
	QuitAction = NewInputAction(this, EInputActionValueType::Boolean);

	ClassicContext = NewObject<UInputMappingContext>(this);

	// Throttle: W forward, S reverse. Holding both sums to zero.
	ClassicContext->MapKey(ThrottleAction, EKeys::W);
	ClassicContext->MapKey(ThrottleAction, EKeys::S).Modifiers.Add(NewObject<UInputModifierNegate>(ClassicContext));

	// Steer: D right (+1 in the model), A left.
	ClassicContext->MapKey(SteerAction, EKeys::D);
	ClassicContext->MapKey(SteerAction, EKeys::A).Modifiers.Add(NewObject<UInputModifierNegate>(ClassicContext));

	ClassicContext->MapKey(BoostAction, EKeys::LeftShift);

	// Reset and quit fire once per press, never while held.
	ClassicContext->MapKey(ResetAction, EKeys::R).Triggers.Add(NewObject<UInputTriggerPressed>(ClassicContext));
	ClassicContext->MapKey(QuitAction, EKeys::Escape).Triggers.Add(NewObject<UInputTriggerPressed>(ClassicContext));
}

void ASkidPatrolPlayerController::BindSkidActions(UEnhancedInputComponent* EnhancedInput)
{
	if (!EnhancedInput || BoundInputComponent.Get() == EnhancedInput)
	{
		return;
	}
	BuildClassicInput();
	BoundInputComponent = EnhancedInput;

	// Polled values: BindActionValue is idempotent per action, so each action keeps one binding.
	EnhancedInput->BindActionValue(ThrottleAction);
	EnhancedInput->BindActionValue(SteerAction);
	EnhancedInput->BindActionValue(BoostAction);
	EnhancedInput->BindAction(ResetAction, ETriggerEvent::Triggered, this, &ASkidPatrolPlayerController::OnResetPressed);
	EnhancedInput->BindAction(QuitAction, ETriggerEvent::Triggered, this, &ASkidPatrolPlayerController::OnQuitPressed);
}

void ASkidPatrolPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();
	BindSkidActions(Cast<UEnhancedInputComponent>(InputComponent));
}

void ASkidPatrolPlayerController::OnPossess(APawn* InPawn)
{
	Super::OnPossess(InPawn);
	BuildClassicInput();
	BindSkidActions(Cast<UEnhancedInputComponent>(InputComponent));

	if (GetActiveScheme() != ESkidControlScheme::Classic)
	{
		UE_LOG(LogSkidControls, Log, TEXT("Modern bindings arrive in issue 3; no mapping context added."));
		return;
	}

	if (!ClassicContext)
	{
		return;
	}

	if (const ULocalPlayer* LocalPlayer = GetLocalPlayer())
	{
		if (UEnhancedInputLocalPlayerSubsystem* Subsystem = LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>())
		{
			// Remove first so re-possession never stacks the context.
			Subsystem->RemoveMappingContext(ClassicContext);
			Subsystem->AddMappingContext(ClassicContext, 0);
		}
	}
}

void ASkidPatrolPlayerController::PlayerTick(float DeltaTime)
{
	Super::PlayerTick(DeltaTime);

	ASkidPawn* Skid = Cast<ASkidPawn>(GetPawn());
	if (!Skid)
	{
		return;
	}
	Skid->SetSkidInput(ReadAxis(ThrottleAction), ReadAxis(SteerAction), ReadButton(BoostAction));
}

void ASkidPatrolPlayerController::OnResetPressed()
{
	if (ASkidPawn* Skid = Cast<ASkidPawn>(GetPawn()))
	{
		Skid->RequestReset();
	}
}

void ASkidPatrolPlayerController::OnQuitPressed()
{
	ConsoleCommand(TEXT("quit"));
}

TArray<UInputAction*> ASkidPatrolPlayerController::GetSkidActions() const
{
	return { ThrottleAction, SteerAction, BoostAction, ResetAction, QuitAction };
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
	if (!ClassicContext)
	{
		return 0;
	}
	if (const ULocalPlayer* LocalPlayer = GetLocalPlayer())
	{
		if (const UEnhancedInputLocalPlayerSubsystem* Subsystem = LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>())
		{
			return Subsystem->HasMappingContext(ClassicContext) ? 1 : 0;
		}
	}
	return 0;
}

ESkidControlScheme ASkidPatrolPlayerController::GetActiveScheme() const
{
	const ASkidPatrolGameMode* Mode = GetWorld() ? GetWorld()->GetAuthGameMode<ASkidPatrolGameMode>() : nullptr;
	if (!Mode)
	{
		Mode = GetDefault<ASkidPatrolGameMode>();
	}
	return Mode->GetEffectiveControlScheme();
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
