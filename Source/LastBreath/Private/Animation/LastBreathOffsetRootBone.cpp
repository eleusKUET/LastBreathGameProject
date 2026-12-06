#include "Animation/LastBreathOffsetRootBone.h"

#include "Animation/AnimInstanceProxy.h"
#include "Animation/AnimRootMotionProvider.h"
#include "HAL/IConsoleManager.h"

namespace
{
	TAutoConsoleVariable<int32> CVarRunRotationOffset(TEXT("LastBreath.Anim.RunRotationOffset"), 1,
		TEXT("Apply grounded locomotion root yaw. Set to 0 to compare the original pose."));
	constexpr float RotationHalfLife = 0.2f;
}

void FLastBreathOffsetRootBone::Initialize_AnyThread(const FAnimationInitializeContext& Context)
{
	FAnimNode_Base::Initialize_AnyThread(Context);
	LastEvaluatedUpdate.Reset();
	YawOffset = 0.0;
	Source.Initialize(Context);
}

void FLastBreathOffsetRootBone::CacheBones_AnyThread(const FAnimationCacheBonesContext& Context)
{
	Source.CacheBones(Context);
}

void FLastBreathOffsetRootBone::Update_AnyThread(const FAnimationUpdateContext& Context)
{
	DeltaSeconds = Context.GetDeltaTime();
	Source.Update(Context);
}

void FLastBreathOffsetRootBone::ResetDynamics(ETeleportType InTeleportType)
{
	LastEvaluatedUpdate.Reset();
	YawOffset = 0.0;
}

void FLastBreathOffsetRootBone::Evaluate_AnyThread(FPoseContext& Output)
{
	Source.Evaluate(Output);
	const FTransform& Component = Output.AnimInstanceProxy->GetComponentTransform();
	const double ComponentYaw = Component.Rotator().Yaw;
	const FVector LocalUp = Component.GetRotation().UnrotateVector(FVector::UpVector);
	const FGraphTraversalCounter& Update = Output.AnimInstanceProxy->GetUpdateCounter();
	if (CVarRunRotationOffset.GetValueOnAnyThread() == 0 || !LastEvaluatedUpdate.HasEverBeenUpdated()
		|| !LastEvaluatedUpdate.WasSynchronizedCounter(Update))
	{
		YawOffset = 0.0;
	}
	else if (!LastEvaluatedUpdate.IsSynchronized_Counter(Update) && DeltaSeconds > 0.0f)
	{
		if (bTrackingGroundMovement)
		{
			FTransform RootDelta;
			const UE::Anim::IAnimRootMotionProvider* Provider = UE::Anim::IAnimRootMotionProvider::Get();
			if (Provider && Provider->ExtractRootMotion(Output.CustomAttributes, RootDelta))
			{
				// Replace this frame's capsule turn with the yaw of the blended animation.
				const double CapsuleTurn = FMath::FindDeltaAngleDegrees(PreviousComponentYaw, ComponentYaw);
				const double AnimationTurn = FMath::RadiansToDegrees(RootDelta.GetRotation().GetTwistAngle(LocalUp));
				YawOffset = FRotator::NormalizeAxis(YawOffset + AnimationTurn - CapsuleTurn);
			}
		}
		// Interpolate toward gameplay facing. On release only the residual offset decays.
		YawOffset *= FMath::Exp2(-DeltaSeconds / RotationHalfLife);
	}
	LastEvaluatedUpdate.SynchronizeWith(Update);
	PreviousComponentYaw = ComponentYaw;

	const FQuat Offset(LocalUp, FMath::DegreesToRadians(YawOffset));
	FTransform& Root = Output.Pose[FCompactPoseBoneIndex(0)];
	Root.SetRotation((Offset * Root.GetRotation()).GetNormalized());
}
