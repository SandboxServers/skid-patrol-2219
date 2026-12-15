// Skid Patrol 2219

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "SkidPatrolSettings.h"
#include "SkidPatrolPlayerController.generated.h"

class UEnhancedInputComponent;
class UInputAction;
class UInputMappingContext;

/**
 * Owns the Classic input set for the skid: one mapping context and five actions, built in C++ at runtime.
 * Modern bindings and scheme switching arrive in a later issue.
 */
UCLASS()
class SKIDPATROL_API ASkidPatrolPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	ASkidPatrolPlayerController();

	virtual void OnPossess(APawn* InPawn) override;
	virtual void PlayerTick(float DeltaTime) override;

	/** Binds the five skid actions to an input component. Idempotent for the same component. */
	void BindSkidActions(UEnhancedInputComponent* EnhancedInput);

	void OnResetPressed();
	void OnQuitPressed();

	const UInputMappingContext* GetClassicContext() const { return ClassicContext; }
	TArray<UInputAction*> GetSkidActions() const;
	int32 CountBindingsFor(const UInputAction* Action) const;
	int32 CountActiveMappingContexts() const;
	ESkidControlScheme GetActiveScheme() const;

protected:
	virtual void SetupInputComponent() override;

private:
	void BuildClassicInput();
	float ReadAxis(const UInputAction* Action) const;
	bool ReadButton(const UInputAction* Action) const;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> ThrottleAction;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> SteerAction;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> BoostAction;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> ResetAction;

	UPROPERTY(Transient)
	TObjectPtr<UInputAction> QuitAction;

	UPROPERTY(Transient)
	TObjectPtr<UInputMappingContext> ClassicContext;

	TWeakObjectPtr<UEnhancedInputComponent> BoundInputComponent;
	bool bInputBuilt = false;
};
