// Skid Patrol 2219

#include "SkidMissionScore.h"

int32 FSkidMissionScore::Points(const FSkidMissionResult& R)
{
	if (!R.bPrimaryComplete)
	{
		return 0;
	}
	const float Objectives = R.ObjectivesTotal > 0 ? FMath::Clamp(float(R.ObjectivesComplete) / R.ObjectivesTotal, 0.f, 1.f) : 1.f;
	const float Time = R.ParSeconds > 0.f ? FMath::Clamp(R.ParSeconds / FMath::Max(R.Seconds, 1.f), 0.f, 1.f) : 1.f;
	const float Hull = 1.f - FMath::Clamp(R.HullLost, 0.f, 1.f);
	const float Raw = 500.f * Objectives + 250.f * Time + 250.f * Hull - 100.f * R.CiviliansLost;
	return FMath::Clamp(FMath::RoundToInt(Raw), 0, 1000);
}

ESkidMissionGrade FSkidMissionScore::Grade(const FSkidMissionResult& R)
{
	if (!R.bPrimaryComplete)
	{
		return ESkidMissionGrade::Failed;
	}
	const int32 P = Points(R);
	return P >= 900 ? ESkidMissionGrade::S : P >= 750 ? ESkidMissionGrade::A
										 : P >= 600	  ? ESkidMissionGrade::B
										 : P >= 400	  ? ESkidMissionGrade::C
													  : ESkidMissionGrade::D;
}
