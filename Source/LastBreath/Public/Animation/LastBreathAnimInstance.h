#pragma once

#include "Animation/AnimInstance.h"
#include "Animation/TrajectoryTypes.h"
#include "Animation/LastBreathLocomotionSet.h"
#include "LastBreathAnimInstance.generated.h"

UCLASS(Transient)
class LASTBREATH_API ULastBreathAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

public:
	ULastBreathAnimInstance();
	const ULastBreathLocomotionSet* GetGroundedLocomotionSet() const { return LocomotionSet; }

	/** World-space mesh trajectory supplied to Pose History. Read from the game thread. */
	UFUNCTION(BlueprintPure, Category = "Locomotion")
	const FTransformTrajectory& GetLocomotionTrajectory() const;
	UFUNCTION(BlueprintPure, Category = "Locomotion")
	ELastBreathGait GetLocomotionGait() const;
	UFUNCTION(BlueprintPure, Category = "Locomotion")
	UAnimationAsset* GetLocomotionClip() const;
	UFUNCTION(BlueprintPure, Category = "Locomotion")
	float GetLocomotionClipTime() const;
	UFUNCTION(BlueprintPure, Category = "Locomotion")
	bool IsLocomotionClipMirrored() const;

protected:
	virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override;

private:
	UPROPERTY(VisibleDefaultsOnly, Category = "Locomotion")
	TObjectPtr<ULastBreathLocomotionSet> LocomotionSet;
};
