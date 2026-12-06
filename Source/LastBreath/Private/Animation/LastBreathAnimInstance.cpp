#include "Animation/LastBreathAnimInstance.h"

#include "Animation/AnimInstanceProxy.h"
#include "Animation/AnimSequence.h"
#include "Animation/LastBreathOffsetRootBone.h"
#include "Animation/LastBreathGroundLocomotion.h"
#include "Animation/LastBreathGroundPrediction.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Player/LastBreathPlayerCharacter.h"
#include "PoseSearch/AnimNode_PoseSearchHistoryCollector.h"
#include "PoseSearch/PoseSearchDatabase.h"
#include "PoseSearch/PoseSearchTrajectoryLibrary.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
	// CalcVelocity brakes an over-speed capsule before applying held input. Pose Search's
	// ordinary acceleration step would immediately clamp it to the slower gait.
	FVector StepBraking(float Step, const FVector& Velocity, const FPoseSearchTrajectoryData& Settings,
		const FPoseSearchTrajectoryData::FDerived& Movement, const FPoseSearchTrajectoryData::FDerived& Braking)
	{
		if (Movement.Acceleration.IsZero())
		{
			return Settings.StepCharacterMovementGroundPrediction(Step, Velocity, FVector::ZeroVector, Braking);
		}
		const double MaxSpeedSq = FMath::Square(Movement.MaxSpeed);
		const double OverSpeedSq = MaxSpeedSq * 1.01; // UMovementComponent::IsExceedingMaxSpeed tolerance
		if (Velocity.SizeSquared() <= OverSpeedSq)
		{
			return Settings.StepCharacterMovementGroundPrediction(Step, Velocity, Movement.Acceleration, Movement);
		}
		FVector Slowed = Settings.StepCharacterMovementGroundPrediction(Step, Velocity, FVector::ZeroVector, Braking);
		if (Slowed.SizeSquared() < MaxSpeedSq && FVector::DotProduct(Movement.Acceleration, Velocity) > 0.0)
		{
			Slowed = Velocity.GetSafeNormal() * Movement.MaxSpeed;
		}
		const double Limit = Slowed.SizeSquared() > OverSpeedSq ? Slowed.Size() : Movement.MaxSpeed;
		return (Slowed + Movement.Acceleration * Step).GetClampedToMaxSize(Limit);
	}

	void PredictBraking(FTransformTrajectory& Trajectory, int32 Present, float DeltaSeconds,
		const FPoseSearchTrajectoryData& Settings, const FPoseSearchTrajectoryData::FDerived& Movement,
		const UCharacterMovementComponent& CMC)
	{
		auto Braking = Movement;
		Braking.Friction = FMath::Max(0.f, CMC.bUseSeparateBrakingFriction ? CMC.BrakingFriction : CMC.GroundFriction)
			* FMath::Max(0.f, CMC.BrakingFrictionFactor);
		const auto* Player = Cast<ALastBreathPlayerCharacter>(CMC.GetCharacterOwner());
		const bool bUpdateGait = Player && !Movement.Acceleration.IsZero();
		const bool bCrouched = CMC.IsCrouching();
		const float Step = FMath::Clamp(DeltaSeconds, 1.f / 240.f, 1.f / 20.f);
		const float Start = Trajectory.Samples[Present].TimeInSeconds;
		float Time = 0.f;
		FVector Velocity = Movement.Velocity;
		FVector Position = Trajectory.Samples[Present].Position;
		for (int32 Index = Present + 1; Index < Trajectory.Samples.Num(); ++Index)
		{
			auto& Sample = Trajectory.Samples[Index];
			const float SampleTime = Sample.TimeInSeconds - Start;
			while (Time < SampleTime && (!Velocity.IsNearlyZero() || !Movement.Acceleration.IsZero()))
			{
				Velocity = StepBraking(Step, Velocity, Settings, Movement, Braking);
				if (bUpdateGait)
				{
					Braking.BrakingDeceleration = Player->GetGroundBrakingDeceleration(bCrouched, Velocity.Size2D());
				}
				Position += Velocity * Step;
				Time += Step;
			}
			Sample.Position = Position - Velocity * FMath::Max(0.f, Time - SampleTime);
		}
	}

	class FLastBreathAnimInstanceProxy final : public FAnimInstanceProxy
	{
	public:
		FLastBreathAnimInstanceProxy(UAnimInstance* Instance, const ULastBreathLocomotionSet* Set)
			: FAnimInstanceProxy(Instance), Locomotion(Set)
		{
			RootOffset.Source.SetLinkNode(&Locomotion);
			PoseHistory.Source.SetLinkNode(&RootOffset);
			PoseHistory.SamplingInterval = 0.0f;
			PoseHistory.RootBoneRecoveryTime = 0.3f;
			for (const TCHAR* BoneName : { TEXT("LeftFoot"), TEXT("RightFoot"), TEXT("Spine3"),
				TEXT("RightLeg"), TEXT("LeftLeg"), TEXT("LeftUpLeg"), TEXT("RightUpLeg"), TEXT("Head"), TEXT("Hips"), TEXT("root") })
			{
				PoseHistory.CollectedBones.Emplace(FName(BoneName));
			}

			// Match the reference's movement-facing prediction and free exploration camera.
			TrajectoryData.RotateTowardsMovementSpeed = 0.0f;
			TrajectoryData.MaxControllerYawRate = 0.0f;
		}

		virtual void Initialize(UAnimInstance* Instance) override
		{
			FAnimInstanceProxy::Initialize(Instance);
			PoseHistory.TransformTrajectory.Samples.Reset();
			TrajectoryState = {};
		}

		virtual void PreUpdate(UAnimInstance* Instance, float DeltaSeconds) override
		{
			FAnimInstanceProxy::PreUpdate(Instance, DeltaSeconds);
			if (DeltaSeconds <= 0.0f)
			{
				return;
			}

			FPoseSearchTrajectoryData::FDerived Movement;
			FTransformTrajectory& Trajectory = PoseHistory.TransformTrajectory;
			if (!TrajectoryData.UpdateData(DeltaSeconds, Instance, Movement, TrajectoryState))
			{
				Trajectory.Samples.Reset();
				Locomotion.ReadMovement(nullptr);
				RootOffset.bTrackingGroundMovement = false;
				return;
			}

			const ACharacter* Character = Cast<ACharacter>(Instance->TryGetPawnOwner());
			const UCharacterMovementComponent* CMC = Character ? Character->GetCharacterMovement() : nullptr;

			// The reference samples history each update. Cap the rate so even at high FPS
			// the 30 slots still cover the schema's query at -0.1 seconds.
			constexpr float MinHistoryInterval = 1.0f / 240.0f;
			const FPoseSearchTrajectoryData::FSampling Sampling{
				30, DeltaSeconds < MinHistoryInterval ? MinHistoryInterval : 0.0f, 14, 0.075f };

			UPoseSearchTrajectoryLibrary::InitTrajectorySamples(Trajectory, Movement.Position, Movement.Facing, Sampling, DeltaSeconds);
			UPoseSearchTrajectoryLibrary::UpdateHistory_TransformHistory(Trajectory, Movement.Position, Movement.Velocity, Sampling, DeltaSeconds);
			UPoseSearchTrajectoryLibrary::UpdatePrediction_SimulateCharacterMovement(Trajectory, TrajectoryData, Movement, Sampling, DeltaSeconds);
			if (CMC)
			{
				if (CMC->IsMovingOnGround() && !Movement.Velocity.IsNearlyZero()
					&& (Movement.Acceleration.IsZero() || CMC->IsExceedingMaxSpeed(Movement.MaxSpeed)))
				{
					PredictBraking(Trajectory, Sampling.NumHistorySamples, DeltaSeconds, TrajectoryData, Movement, *CMC);
				}
				UpdateLastBreathGroundPrediction(*CMC, Trajectory, Sampling.NumHistorySamples);
			}
			Locomotion.ReadMovement(CMC);
			RootOffset.bTrackingGroundMovement = Locomotion.IsTrackingGroundMovement();
		}

		const FTransformTrajectory& GetTrajectory() const
		{
			const UE::PoseSearch::FPoseHistory* History = PoseHistory.GetPoseHistoryPtr();
			return History ? History->GetTrajectory() : PoseHistory.TransformTrajectory;
		}

		virtual FAnimNode_Base* GetCustomRootNode() override
		{
			return &PoseHistory;
		}

		virtual void GetCustomNodes(TArray<FAnimNode_Base*>& OutNodes) override
		{
			OutNodes.Add(&PoseHistory);
			OutNodes.Add(&RootOffset);
			OutNodes.Add(&Locomotion);
		}
		const FLastBreathGroundLocomotion& GetLocomotion() const { return Locomotion; }

	private:
		FAnimNode_PoseSearchHistoryCollector PoseHistory;
		FLastBreathOffsetRootBone RootOffset;
		FLastBreathGroundLocomotion Locomotion;
		FPoseSearchTrajectoryData TrajectoryData;
		FPoseSearchTrajectoryData::FState TrajectoryState;
	};
}

ULastBreathAnimInstance::ULastBreathAnimInstance()
{
	static ConstructorHelpers::FObjectFinder<ULastBreathLocomotionSet> Library(TEXT("/Game/LastBreath/Locomotion/DA_GroundedLocomotion"));
	LocomotionSet = Library.Object;
	RootMotionMode = ERootMotionMode::IgnoreRootMotion;
}

FAnimInstanceProxy* ULastBreathAnimInstance::CreateAnimInstanceProxy()
{
	return new FLastBreathAnimInstanceProxy(this, LocomotionSet);
}

const FTransformTrajectory& ULastBreathAnimInstance::GetLocomotionTrajectory() const
{
	return GetProxyOnGameThread<FLastBreathAnimInstanceProxy>().GetTrajectory();
}

ELastBreathGait ULastBreathAnimInstance::GetLocomotionGait() const
{
	return GetProxyOnGameThread<FLastBreathAnimInstanceProxy>().GetLocomotion().GetGait();
}

UAnimationAsset* ULastBreathAnimInstance::GetLocomotionClip() const
{
	return GetProxyOnGameThread<FLastBreathAnimInstanceProxy>().GetLocomotion().GetAnimAsset();
}

float ULastBreathAnimInstance::GetLocomotionClipTime() const
{
	return GetProxyOnGameThread<FLastBreathAnimInstanceProxy>().GetLocomotion().GetAccumulatedTime();
}

bool ULastBreathAnimInstance::IsLocomotionClipMirrored() const
{
	return GetProxyOnGameThread<FLastBreathAnimInstanceProxy>().GetLocomotion().GetMirror();
}
