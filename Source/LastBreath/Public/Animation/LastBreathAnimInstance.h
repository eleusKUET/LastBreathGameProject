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
	bool BeginJumpMontage(float GroundSpeed);
	const UPoseSearchDatabase* GetMovingJumpFlightForLaunch() const
	{
		return !bWaitingForToeOff && !bMontageWasAirborne ? MovingJumpFlight.Get() : nullptr;
	}

	UFUNCTION(BlueprintPure, Category = "Locomotion")
	UAnimSequenceBase* GetJumpMontageClip() const;
	void CancelJumpMontage();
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
	virtual void NativePostEvaluateAnimation() override;
	virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override;

private:
	UFUNCTION()
	void AnimNotify_JumpToeOff();

	UPROPERTY(Transient)
	TObjectPtr<UAnimMontage> JumpMontage;
	UPROPERTY(Transient)
	TObjectPtr<UPoseSearchDatabase> MovingJumpFlight;
	bool bWaitingForToeOff = false;
	bool bIdleJumpMontage = false;
	bool bMontageWasAirborne = false;
	UPROPERTY(VisibleDefaultsOnly, Category = "Locomotion")
	TObjectPtr<ULastBreathLocomotionSet> LocomotionSet;
};
