#pragma once

#include "CoreTypes.h"

class UCharacterMovementComponent;
struct FTransformTrajectory;

/** Project future grounded samples against pawn collision. */
void UpdateLastBreathGroundPrediction(const UCharacterMovementComponent& Movement,
	FTransformTrajectory& Trajectory, int32 PresentIndex);
