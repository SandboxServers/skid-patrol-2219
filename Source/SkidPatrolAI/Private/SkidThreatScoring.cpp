// Skid Patrol 2219

#include "SkidThreatScoring.h"

float FSkidThreatScoring::Score(const FSkidTargetCandidate& Candidate, const FSkidThreatWeights& Weights)
{
	if (!Candidate.bVisible || Candidate.Distance > Weights.MaxRange || Weights.MaxRange <= 0.f)
	{
		return -1.f;
	}
	const float Proximity = 1.f - FMath::Clamp(Candidate.Distance / Weights.MaxRange, 0.f, 1.f);
	return Proximity * Weights.ProximityWeight + FMath::Clamp(Candidate.Threat, 0.f, 1.f) * Weights.ThreatWeight + (Candidate.bIsPlayer ? Weights.PlayerBonus : 0.f);
}

int32 FSkidThreatScoring::PickTarget(TConstArrayView<FSkidTargetCandidate> Candidates, const FSkidThreatWeights& Weights)
{
	int32 Best = INDEX_NONE;
	float BestScore = 0.f;
	for (int32 i = 0; i < Candidates.Num(); ++i)
	{
		const float S = Score(Candidates[i], Weights);
		if (S >= 0.f && (Best == INDEX_NONE || S > BestScore))
		{
			Best = i;
			BestScore = S;
		}
	}
	return Best;
}
