#pragma once

#include "CoreMinimal.h"

class ASailingYachtPawn;

namespace Sailing::Missions
{
// ServiceAction requests from the handset are deliberately distinct from the
// context-sensitive counter rows. A delayed second tap must not start a new job.
inline constexpr int32 PhoneAccept=100;
inline constexpr int32 PhoneClaim=101;
inline constexpr int32 PhoneNext=102;
inline constexpr double HarbourRadiusM=58.;
inline constexpr double SurveyReachM=1950.;
inline constexpr double SurveyRadiusM(bool bSubsea) { return bSubsea ? 26. : 34.; }

bool AtHarbour(const ASailingYachtPawn& Yacht);
FVector2D NearestHarbourM(const ASailingYachtPawn& Yacht);
FString SurveyTitle(int32 Chapter);
FString SurveyDirections(int32 Chapter);
}
