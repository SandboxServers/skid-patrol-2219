// Skid Patrol 2219

#include "SkidCombatFeedbackPresenter.h"
#include "SkidCombatCueSet.h"
#include "SkidCombatComponent.h"
#include "Components/AudioComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Actor.h"
#include "Kismet/GameplayStatics.h"
#include "Sound/SoundBase.h"

DEFINE_LOG_CATEGORY_STATIC(LogSkidCombatFeedback, Log, All);

USkidCombatFeedbackPresenter::USkidCombatFeedbackPresenter()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
}

void USkidCombatFeedbackPresenter::SetCueSet(USkidCombatCueSet* InCueSet)
{
	CueSet = InCueSet;
}

void USkidCombatFeedbackPresenter::Bind(USkidCombatComponent* InSource)
{
	Unbind();
	EnsureMuzzle();

	if (!CueSet && !bLoggedNoCueSet)
	{
		bLoggedNoCueSet = true;
		UE_LOG(LogSkidCombatFeedback, Log, TEXT("No combat cue set assigned; practice feedback is silent."));
	}

	if (!InSource)
	{
		return;
	}
	Source = InSource;
	FeedbackHandle = InSource->OnFeedbackNative.AddUObject(this, &USkidCombatFeedbackPresenter::OnFeedback);
	ResetHandle = InSource->OnCombatReset.AddUObject(this, &USkidCombatFeedbackPresenter::StopAll);
}

void USkidCombatFeedbackPresenter::Unbind()
{
	if (USkidCombatComponent* Combat = Source.Get())
	{
		if (FeedbackHandle.IsValid())
		{
			Combat->OnFeedbackNative.Remove(FeedbackHandle);
		}
		if (ResetHandle.IsValid())
		{
			Combat->OnCombatReset.Remove(ResetHandle);
		}
	}
	FeedbackHandle.Reset();
	ResetHandle.Reset();
	Source.Reset();
}

void USkidCombatFeedbackPresenter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	Unbind();
	StopAll();
	Super::EndPlay(EndPlayReason);
}

void USkidCombatFeedbackPresenter::OnFeedback(ESkidCombatFeedback Event)
{
	if (Event == ESkidCombatFeedback::ShotFired)
	{
		ShowMuzzle();
	}
	else if (Event == ESkidCombatFeedback::Overheat)
	{
		OverheatFlashRemaining = OverheatFlashSeconds;
		UpdateTickEnabled();
	}
	else if (Event == ESkidCombatFeedback::WeaponReady)
	{
		ReadyTickRemaining = ReadyTickSeconds;
		UpdateTickEnabled();
	}
	Play(Event);
}

FSkidCueGlyph USkidCombatFeedbackPresenter::GlyphFor(ESkidCombatFeedback Event)
{
	// No default: a new event must pick its glyph here, or the compiler warns.
	switch (Event)
	{
	case ESkidCombatFeedback::ShotFired:    return {ESkidCueShape::Dot, 1, 0.05f};
	case ESkidCombatFeedback::ShieldHit:    return {ESkidCueShape::Ring, 1, 0.10f};
	case ESkidCombatFeedback::ArmourHit:    return {ESkidCueShape::Square, 1, 0.10f};
	case ESkidCombatFeedback::Overheat:     return {ESkidCueShape::Cross, 3, 0.15f};
	case ESkidCombatFeedback::WeaponReady:  return {ESkidCueShape::Tick, 1, 0.20f};
	case ESkidCombatFeedback::Destroyed:    return {ESkidCueShape::Diamond, 4, 0.20f};
	case ESkidCombatFeedback::ShotBlocked:  return {ESkidCueShape::Bar, 2, 0.12f};
	}
	return {};
}

bool USkidCombatFeedbackPresenter::Play(ESkidCombatFeedback Event)
{
	USoundBase* Sound = CueSet ? CueSet->GetSound(Event) : nullptr;
	if (!Sound)
	{
		return false;
	}

	const uint8 Key = static_cast<uint8>(Event);
	if (TWeakObjectPtr<UAudioComponent>* Old = Playing.Find(Key))
	{
		if (UAudioComponent* OldAudio = Old->Get())
		{
			OldAudio->Stop();
		}
	}

	UAudioComponent* Audio = UGameplayStatics::SpawnSound2D(this, Sound);
	if (!Audio)
	{
		return false;
	}
	Playing.Add(Key, Audio);
	return true;
}

void USkidCombatFeedbackPresenter::StopAll()
{
	for (const TPair<uint8, TWeakObjectPtr<UAudioComponent>>& Slot : Playing)
	{
		if (UAudioComponent* Audio = Slot.Value.Get())
		{
			Audio->Stop();
		}
	}
	Playing.Empty();
	HideMuzzle();
	OverheatFlashRemaining = 0.f;
	ReadyTickRemaining = 0.f;
	UpdateTickEnabled();
}

bool USkidCombatFeedbackPresenter::IsMuzzleVisible() const
{
	return Muzzle && Muzzle->IsVisible();
}

void USkidCombatFeedbackPresenter::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	MuzzleSecondsRemaining -= DeltaTime;
	if (MuzzleSecondsRemaining <= 0.f)
	{
		HideMuzzle();
	}
	OverheatFlashRemaining = FMath::Max(0.f, OverheatFlashRemaining - DeltaTime);
	ReadyTickRemaining = FMath::Max(0.f, ReadyTickRemaining - DeltaTime);
	UpdateTickEnabled();
}

void USkidCombatFeedbackPresenter::UpdateTickEnabled()
{
	SetComponentTickEnabled(MuzzleSecondsRemaining > 0.f || OverheatFlashRemaining > 0.f || ReadyTickRemaining > 0.f);
}

void USkidCombatFeedbackPresenter::ShowMuzzle()
{
	EnsureMuzzle();
	if (Muzzle)
	{
		Muzzle->SetVisibility(true);
	}
	MuzzleSecondsRemaining = MuzzleSeconds;
	UpdateTickEnabled();
}

void USkidCombatFeedbackPresenter::HideMuzzle()
{
	MuzzleSecondsRemaining = 0.f;
	if (Muzzle)
	{
		Muzzle->SetVisibility(false);
	}
}

void USkidCombatFeedbackPresenter::EnsureMuzzle()
{
	if (Muzzle)
	{
		return;
	}
	AActor* Owner = GetOwner();
	if (!Owner)
	{
		return;
	}

	UStaticMeshComponent* Flash = NewObject<UStaticMeshComponent>(Owner);
	Flash->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere")));
	Flash->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Flash->SetRelativeLocation(FVector(120.f, 0.f, 0.f));
	Flash->SetRelativeScale3D(FVector(0.3f));
	Flash->SetVisibility(false);
	if (USceneComponent* Root = Owner->GetRootComponent())
	{
		Flash->AttachToComponent(Root, FAttachmentTransformRules::KeepRelativeTransform);
	}
	Owner->AddInstanceComponent(Flash);
	Flash->RegisterComponent();
	Muzzle = Flash;
}
