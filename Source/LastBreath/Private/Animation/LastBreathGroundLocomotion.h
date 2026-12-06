#pragma once

#include "Animation/LastBreathLocomotionSet.h"
#include "BlendStack/AnimNode_BlendStack.h"

class UCharacterMovementComponent;

struct FLastBreathGroundLocomotion final : FAnimNode_BlendStack_Standalone
{
	explicit FLastBreathGroundLocomotion(const ULastBreathLocomotionSet* InSet) : Set(InSet) {}

	void ReadMovement(const UCharacterMovementComponent* Movement);
	bool IsTrackingGroundMovement() const { return bGrounded && bHasInput; }
	ELastBreathGait GetGait() const { return Gait; }

	virtual void Reset() override;
	virtual void UpdateAssetPlayer(const FAnimationUpdateContext& Context) override;

private:
	enum class EPhase : uint8 { Idle, StanceChange, Start, Loop, Pivot, Transition, Stop, Takeoff, Flight, Fall, Land };

	void PlayIdle(const FAnimationUpdateContext& Context);
	void SelectPose(const FAnimationUpdateContext& Context);
	void SelectAirPose(const FAnimationUpdateContext& Context);
	void SelectLanding(const FAnimationUpdateContext& Context);
	bool Search(const FAnimationUpdateContext& Context, UPoseSearchDatabase* Database, EPhase NextPhase, bool AllowContinuing = false);

	const ULastBreathLocomotionSet* Set;
	const UPoseSearchDatabase* ActiveDatabase = nullptr;
	ELastBreathGait Gait = ELastBreathGait::StandRun;
	ELastBreathGait ActiveGait = ELastBreathGait::StandRun;
	ELastBreathGait StrideGait = ELastBreathGait::StandRun;
	EPhase Phase = EPhase::Idle;
	float PhaseTime = 0.0f;
	bool bCrouched = false;
	bool bWasCrouched = false;
	bool bRightFootForward = false;
	bool bReversingStance = false;
	bool bGrounded = false;
	bool bHasTouchedGround = false;
	bool bFalling = false;
	bool bJumpTakeoff = false;
	bool bMovingTakeoff = false;
	bool bLandingPending = false;
	bool bStanceSearchPending = false;
	bool bHasInput = false;
	bool bPivotRequested = false;
	FVector PreviousVelocity = FVector::ZeroVector;
};
