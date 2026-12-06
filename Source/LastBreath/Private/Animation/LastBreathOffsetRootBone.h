#pragma once

#include "Animation/AnimNodeBase.h"

/** Rotation-only Offset Root Bone for the native standing locomotion graph. */
struct FLastBreathOffsetRootBone final : FAnimNode_Base
{
	FPoseLink Source;
	bool bTrackingGroundMovement = false;

	virtual void Initialize_AnyThread(const FAnimationInitializeContext& Context) override;
	virtual void CacheBones_AnyThread(const FAnimationCacheBonesContext& Context) override;
	virtual void Update_AnyThread(const FAnimationUpdateContext& Context) override;
	virtual void Evaluate_AnyThread(FPoseContext& Output) override;
	virtual bool NeedsDynamicReset() const override { return true; }
	virtual void ResetDynamics(ETeleportType InTeleportType) override;

private:
	FGraphTraversalCounter LastEvaluatedUpdate;
	double PreviousComponentYaw = 0.0;
	double YawOffset = 0.0;
	float DeltaSeconds = 0.0f;
};
