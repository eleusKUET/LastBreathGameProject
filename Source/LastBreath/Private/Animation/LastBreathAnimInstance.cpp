#include "Animation/LastBreathAnimInstance.h"

#include "Animation/AnimInstanceProxy.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimMontage.h"
#include "AnimNodes/AnimNode_Slot.h"
#include "Animation/LastBreathOffsetRootBone.h"
#include "Animation/LastBreathGroundLocomotion.h"
#include "Animation/LastBreathGroundPrediction.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Player/LastBreathPlayerCharacter.h"
#include "PoseSearch/AnimNode_PoseSearchHistoryCollector.h"
#include "PoseSearch/PoseSearchDatabase.h"
#include "PoseSearch/PoseSearchLibrary.h"
#include "PoseSearch/PoseSearchSchema.h"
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
			JumpSlot.SlotName = FName(TEXT("DefaultSlot"));
			JumpSlot.bAlwaysUpdateSourcePose = true;
			JumpSlot.Source.SetLinkNode(&RootOffset);
			PoseHistory.Source.SetLinkNode(&JumpSlot);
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
			Locomotion.ReadMovement(CMC, CastChecked<ULastBreathAnimInstance>(Instance)->GetMovingJumpFlightForLaunch());
			RootOffset.bTrackingGroundMovement = Locomotion.IsTrackingGroundMovement();
		}

		UAnimSequence* SelectTakeoff(const UPoseSearchDatabase* Database, float& EntryTime) const
		{
			using namespace UE::PoseSearch;
			if (!Database || !Database->GetNumAnimationAssets()) { return nullptr; }
			const IPoseHistory* History = PoseHistory.GetPoseHistoryPtr();
			if (History && Database->Schema && Database->GetNumAnimationAssets() > 1)
			{
				const UObject* AnimContext = GetAnimInstanceObject();
				const FRole Role = Database->Schema->GetDefaultRole();
				const UObject* Asset = Database;
				const FSearchResult Match = UPoseSearchLibrary::MotionMatch(
					MakeArrayView(&AnimContext, 1), MakeArrayView(&Role, 1), MakeArrayView(&History, 1),
					MakeArrayView(&Asset, 1), {}, {}, {});
				FPoseSearchBlueprintResult Result;
				if (Result.InitFrom(Match, 1.f))
				{
					EntryTime = Result.SelectedTime;
					return Cast<UAnimSequence>(Result.GetAnimationAssetForRole());
				}
			}
			// A jump requested during editor indexing still gets its authored anticipation.
			return Cast<UAnimSequence>(Database->GetAnimationAsset(0));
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
			OutNodes.Add(&JumpSlot);
			OutNodes.Add(&RootOffset);
			OutNodes.Add(&Locomotion);
		}
		const FLastBreathGroundLocomotion& GetLocomotion() const { return Locomotion; }

	private:
		FAnimNode_PoseSearchHistoryCollector PoseHistory;
		FAnimNode_Slot JumpSlot;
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

UAnimSequenceBase* ULastBreathAnimInstance::GetJumpMontageClip() const
{
	return JumpMontage && Montage_IsActive(JumpMontage) ? JumpMontage->GetFirstAnimReference() : nullptr;
}

bool ULastBreathAnimInstance::BeginJumpMontage(float GroundSpeed)
{
	if (bWaitingForToeOff && Montage_IsPlaying(JumpMontage)) { return true; }
	if (!LocomotionSet) { return false; }
	const bool bMoving = GroundSpeed >= 20.f;
	const auto& Air = LocomotionSet->Airborne;
	float EntryTime = 0.f;
	const auto* Database = bMoving ? Air.JogTakeoffEntries.Choose(
		FLastBreathGroundLocomotion::ReadFootSeparation(GetSkelMeshComponent()), Air.MovingTakeoff) : Air.IdleTakeoff.Get();
	auto* Clip = GetProxyOnGameThread<FLastBreathAnimInstanceProxy>().SelectTakeoff(Database, EntryTime);
	if (!Clip) { return false; }
	const auto* Pair = bMoving ? Air.JogHandoffs.Find(Clip) : nullptr;
	if (bMoving && (!Pair || !Pair->Flight)) { return false; }
	const float ToeOffTime = bMoving ? Pair->ToeOffTime : 0.25f;
	const float StartTime = bMoving ? EntryTime : 0.13f;
	if (ToeOffTime <= StartTime || ToeOffTime > Clip->GetPlayLength()) { return false; }

	auto* Montage = UAnimMontage::CreateSlotAnimationAsDynamicMontage(Clip, TEXT("DefaultSlot"), 0.045f, 0.12f);
	if (!Montage) { return false; }
	FAnimNotifyEvent& ToeOff = Montage->Notifies.AddDefaulted_GetRef();
	ToeOff.NotifyName = TEXT("JumpToeOff");
	ToeOff.Link(Montage, ToeOffTime);
	// Keep the final push-off pose until the movement step confirms launch.
	Montage->bEnableAutoBlendOut = !bMoving;
	// The shared push-off was calibrated at 2.25x for a 560 cm/s jog.
	// Scale with approach speed while keeping slow walks responsive.
	const float TakeoffRate = bMoving ? FMath::Clamp(2.25f * GroundSpeed / 560.f, 1.f, 2.75f) : 1.f;
	if (Montage_Play(Montage, TakeoffRate, EMontagePlayReturnType::MontageLength, StartTime, false) <= 0.f) { return false; }
	JumpMontage = Montage;
	bWaitingForToeOff = true;
	bIdleJumpMontage = !bMoving;
	MovingJumpFlight = Pair ? Pair->Flight.Get() : nullptr;
	bMontageWasAirborne = false;
	return true;
}

void ULastBreathAnimInstance::AnimNotify_JumpToeOff()
{
	if (!bWaitingForToeOff) { return; }
	bWaitingForToeOff = false;
	auto* Player = Cast<ALastBreathPlayerCharacter>(TryGetPawnOwner());
	if (!Player || !Player->ActivateGroundJump()) { CancelJumpMontage(); return; }
	if (MovingJumpFlight) { return; }
	const auto* Movement = Player->GetCharacterMovement();
	const float FlightSeconds = 2.f * Movement->JumpZVelocity / FMath::Max(1.f, -Movement->GetGravityZ());
	const float RemainingClip = 0.80f - Montage_GetPosition(JumpMontage);
	Montage_SetPlayRate(JumpMontage, FMath::Clamp(RemainingClip / FlightSeconds, 0.25f, 2.f));
}

void ULastBreathAnimInstance::CancelJumpMontage()
{
	if (JumpMontage) { Montage_Stop(0.10f, JumpMontage); }
	JumpMontage = nullptr;
	MovingJumpFlight = nullptr;
	bWaitingForToeOff = false;
	bIdleJumpMontage = false;
	bMontageWasAirborne = false;
}

void ULastBreathAnimInstance::NativePostEvaluateAnimation()
{
	Super::NativePostEvaluateAnimation();
	const auto* Player = Cast<ALastBreathPlayerCharacter>(TryGetPawnOwner());
	if (!Player || !LocomotionSet) { return; }
	const auto& Node = GetProxyOnGameThread<FLastBreathAnimInstanceProxy>().GetLocomotion();
	const auto* Database = Node.GetActiveDatabase();
	const auto& Air = LocomotionSet->Airborne;
	const bool Falling = Player->GetCharacterMovement()->IsFalling();

	if (MovingJumpFlight && !bMontageWasAirborne)
	{
		// A short take can reach its held final pose in the same update as toe-off.
		// IsPlaying becomes false there before queued notifies are dispatched.
		if ((bWaitingForToeOff && Falling) || (!Falling && !Montage_IsActive(JumpMontage)))
		{
			CancelJumpMontage();
		}
		else if (!Falling) { return; }
		else { bMontageWasAirborne = true; }
	}

	if (bIdleJumpMontage)
	{
		if (!Montage_IsPlaying(JumpMontage)) { CancelJumpMontage(); }
		else if (!bMontageWasAirborne && !Falling) { return; }
		else
		{
			bMontageWasAirborne |= Falling;
			if (Database == Air.IdleTakeoff)
			{
				if (!Falling) { Montage_SetPlayRate(JumpMontage, 1.f); }
				return;
			}
			CancelJumpMontage();
		}
	}

	// Pose Search selects the source and entry time. Mirrored selections stay
	// in the blend stack, which also supplies the source pose during blend-out.
	const bool PlayFlight = (Database && Database == Node.GetPairedFlight()) ||
		(Database && Database == Air.MovingFlight);
	const bool PlayLanding = Air.IsLandingVariant(Database, Air.LandRun) || Air.IsLandingVariant(Database, Air.LandWalk) ||
		Air.IsLandingVariant(Database, Air.LandSprint) || (Node.GetPairedFlight() && Air.IsStopLanding(Database));
	auto* Clip = Cast<UAnimSequence>(Node.GetAnimAsset());
	if ((!PlayFlight && !PlayLanding) || !Clip || Node.GetMirror())
	{
		if (JumpMontage) { CancelJumpMontage(); }
		return;
	}
	if (JumpMontage && JumpMontage->GetFirstAnimReference() == Clip) { return; }
	JumpMontage = PlaySlotAnimationAsDynamicMontage(Clip, TEXT("DefaultSlot"), 0.06f, 0.12f,
		PlayFlight ? Node.GetFlightPlayRate() : 1.f, 1, -1.f, Node.GetAccumulatedTime());
}
