// Skid Patrol 2219

#include "SkidPatrolSettings.h"
#include "HAL/IConsoleManager.h"

DEFINE_LOG_CATEGORY_STATIC(LogSkidSettings, Log, All);

USkidPatrolSettings::USkidPatrolSettings()
{
	CategoryName = TEXT("Game");
	SectionName = TEXT("Skid Patrol");
}

void USkidPatrolSettings::SetControlScheme(ESkidControlScheme NewScheme)
{
	ControlScheme = NewScheme;
	OnControlSchemeChanged.Broadcast(NewScheme);
}

void USkidPatrolSettings::SetControlSchemeGlobal(ESkidControlScheme NewScheme)
{
	GetMutableDefault<USkidPatrolSettings>()->SetControlScheme(NewScheme);
}

#if WITH_EDITOR
void USkidPatrolSettings::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);
	if (PropertyChangedEvent.GetPropertyName() == GET_MEMBER_NAME_CHECKED(USkidPatrolSettings, ControlScheme))
	{
		OnControlSchemeChanged.Broadcast(ControlScheme);
	}
}
#endif

namespace
{
	void HandleControlSchemeCommand(const TArray<FString>& Args)
	{
		if (Args.Num() < 1)
		{
			UE_LOG(LogSkidSettings, Warning, TEXT("Usage: skid.Controls.Scheme <Classic|Modern>"));
			return;
		}
		if (Args[0].Equals(TEXT("Classic"), ESearchCase::IgnoreCase))
		{
			USkidPatrolSettings::SetControlSchemeGlobal(ESkidControlScheme::Classic);
		}
		else if (Args[0].Equals(TEXT("Modern"), ESearchCase::IgnoreCase))
		{
			USkidPatrolSettings::SetControlSchemeGlobal(ESkidControlScheme::Modern);
		}
		else
		{
			UE_LOG(LogSkidSettings, Warning, TEXT("Unknown scheme '%s'. Use Classic or Modern."), *Args[0]);
		}
	}

	FAutoConsoleCommand GControlSchemeCommand(
		TEXT("skid.Controls.Scheme"),
		TEXT("Switch the skid control scheme live: skid.Controls.Scheme <Classic|Modern>. Not saved to config."),
		FConsoleCommandWithArgsDelegate::CreateStatic(&HandleControlSchemeCommand));
}
