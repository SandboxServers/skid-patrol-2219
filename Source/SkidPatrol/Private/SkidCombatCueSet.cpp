// Skid Patrol 2219

#include "SkidCombatCueSet.h"
#include "Sound/SoundBase.h"

USoundBase* USkidCombatCueSet::GetSound(ESkidCombatFeedback Event) const
{
	const TSoftObjectPtr<USoundBase>* Cue = nullptr;
	switch (Event)
	{
	case ESkidCombatFeedback::ShotFired:    Cue = &ShotCue; break;
	case ESkidCombatFeedback::ShieldHit:    Cue = &ShieldHitCue; break;
	case ESkidCombatFeedback::ArmourHit:    Cue = &ArmourHitCue; break;
	case ESkidCombatFeedback::Overheat:     Cue = &OverheatCue; break;
	case ESkidCombatFeedback::WeaponReady:  Cue = &ReadyCue; break;
	case ESkidCombatFeedback::Destroyed:    Cue = &DestroyedCue; break;
	case ESkidCombatFeedback::ShotBlocked:  Cue = &ShotBlockedCue; break;
	}
	return Cue && !Cue->IsNull() ? Cue->LoadSynchronous() : nullptr;
}
