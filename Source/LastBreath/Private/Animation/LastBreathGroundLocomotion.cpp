#include "Animation/LastBreathGroundLocomotion.h"
#include "Animation/AnimInstanceProxy.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Player/LastBreathPlayerCharacter.h"
#include "PoseSearch/PoseHistoryProvider.h"
#include "PoseSearch/PoseSearchDatabase.h"
#include "PoseSearch/PoseSearchLibrary.h"
#include "PoseSearch/PoseSearchSchema.h"

namespace
{
	constexpr float BlendTime = 0.2f;
	constexpr float MovingJumpSpeed = 20.f;

	ELastBreathGait ChooseGait(bool Crouched, float Speed, ELastBreathGait Previous)
	{
		using G = ELastBreathGait;
		const G First = Crouched ? G::CrouchSlowWalk : G::StandWalk;
		const float StandingBoundaries[] = { 125.f, 260.f, 495.f };
		const float CrouchBoundaries[] = { 105.f, 210.f, 320.f };
		const float* Boundaries = Crouched ? CrouchBoundaries : StandingBoundaries;
		const int32 Base = static_cast<int32>(First);
		for (int32 Band = 0; Band < 3; ++Band)
		{
			// Overlap adjacent bands so stick noise cannot repeatedly switch databases.
			const int32 OldBand = static_cast<int32>(Previous) - Base;
			const float Margin = OldBand == Band ? 10.f : (OldBand == Band + 1 ? -10.f : 0.f);
			if (Speed < Boundaries[Band] + Margin) { return static_cast<G>(Base + Band); }
		}
		return static_cast<G>(Base + 3);
	}
}

void FLastBreathGroundLocomotion::ReadMovement(const UCharacterMovementComponent* Movement)
{
	const bool HadInput = bHasInput;
	const bool PreviouslyCrouched = bCrouched;
	const bool WasFalling = bFalling;
	bGrounded = Movement && Movement->IsMovingOnGround();
	bFalling = Movement && Movement->IsFalling();
	if (bFalling && !WasFalling)
	{
		// A walk-off has no successful character jump and goes straight to the fall search.
		bJumpTakeoff = Movement->GetCharacterOwner()->JumpCurrentCount > 0;
		bMovingTakeoff = Movement->Velocity.SizeSquared2D() > FMath::Square(MovingJumpSpeed);
		bLandingPending = false;
	}
	if (WasFalling && bGrounded && bHasTouchedGround) { bLandingPending = true; }
	bHasTouchedGround = bHasTouchedGround || bGrounded || bJumpTakeoff;
	bCrouched = Movement && Movement->IsCrouching();
	const FVector Acceleration = Movement ? Movement->GetCurrentAcceleration() : FVector::ZeroVector;
	const auto* Player = Movement ? Cast<ALastBreathPlayerCharacter>(Movement->GetCharacterOwner()) : nullptr;
	bHasInput = bGrounded && !Acceleration.IsNearlyZero() && !(Player && Player->IsGroundMovementBlocked());
	const FVector Velocity = Movement ? Movement->Velocity : FVector::ZeroVector;
	// Use incoming momentum before the movement step can turn or brake it away.
	bPivotRequested = HadInput && bHasInput && PreviousVelocity.Size2D() > 90.f &&
		FVector::DotProduct(PreviousVelocity.GetSafeNormal2D(), Acceleration.GetSafeNormal2D()) < -0.65;
	PreviousVelocity = Velocity;
	if (!bHasInput)
	{
		if (HadInput) { Gait = StrideGait; }
		if (PreviouslyCrouched != bCrouched)
		{
			Gait = bCrouched ? ELastBreathGait::CrouchWalk : ELastBreathGait::StandWalk;
			if (bGrounded && Phase != EPhase::StanceChange)
			{
				// Read the outgoing blended pose before choosing a stationary transition.
				// HumanoidComplete faces -Y in mesh space.
				const auto* Mesh = Movement->GetCharacterOwner()->GetMesh();
				const FVector Left = Mesh->GetSocketTransform(TEXT("LeftFoot"), RTS_Component).GetLocation();
				const FVector Right = Mesh->GetSocketTransform(TEXT("RightFoot"), RTS_Component).GetLocation();
				const FQuat Root = Mesh->GetSocketTransform(TEXT("root"), RTS_Component).GetRotation();
				bRightFootForward = Root.UnrotateVector(Right - Left).Y < 0.0;
			}
		}
		return;
	}

	if (Player)
	{
		Gait = Player->GetGroundGait(bCrouched, Velocity.Size2D());
	}
	else
	{
		Gait = ChooseGait(bCrouched, Movement->GetAnalogInputModifier() * Movement->GetMaxSpeed(), Gait);
	}
}

void FLastBreathGroundLocomotion::Reset()
{
	FAnimNode_BlendStack_Standalone::Reset();
	ActiveDatabase = nullptr;
	Phase = EPhase::Idle;
	PhaseTime = 0.f;
	bWasCrouched = bCrouched;
	StrideGait = Gait;
	bRightFootForward = false;
	bReversingStance = false;
	PreviousVelocity = FVector::ZeroVector;
	bHasTouchedGround = bGrounded;
	bLandingPending = false;
	bStanceSearchPending = false;
}

void FLastBreathGroundLocomotion::PlayIdle(const FAnimationUpdateContext& Context)
{
	if (Phase == EPhase::Idle && ActiveDatabase && bWasCrouched == bCrouched) { return; }
	const auto& Stance = bRightFootForward ? Set->RightLeadStance : Set->DefaultStance;
	Search(Context, bCrouched ? Stance.CrouchedIdle : Stance.StandingIdle, EPhase::Idle);
}

void FLastBreathGroundLocomotion::UpdateAssetPlayer(const FAnimationUpdateContext& Context)
{
	PhaseTime += Context.GetDeltaTime();
	bStanceSearchPending = false;
	if (Set) { SelectPose(Context); }
	// During a rapid stick release the latest transition can still have almost no pose weight.
	// Pick the stop from the outgoing stride until the incoming pose dominates the blend.
	if (bHasInput && ActiveDatabase &&
		(Phase == EPhase::Start || bCrouched != bWasCrouched || PhaseTime >= BlendTime * 0.5f))
	{
		StrideGait = ActiveGait;
	}
	if (!bStanceSearchPending) { bWasCrouched = bCrouched; }
	FAnimNode_BlendStack_Standalone::UpdateAssetPlayer(Context);
}

void FLastBreathGroundLocomotion::SelectAirPose(const FAnimationUpdateContext& Context)
{
	const auto& Air = Set->Airborne;
	if (bJumpTakeoff)
	{
		if (Search(Context, bMovingTakeoff ? Air.MovingTakeoff : Air.IdleTakeoff, EPhase::Takeoff))
		{
			bJumpTakeoff = false;
		}
		return;
	}
	// Enter forward flight after push-off. A standing jump keeps its own rising pose.
	// While descending, leave the authored flight before its baked foot contact.
	if (Phase == EPhase::Takeoff)
	{
		if (bMovingTakeoff)
		{
			if (PhaseTime >= 0.14f) { Search(Context, Air.MovingFlight, EPhase::Flight); }
			return;
		}
		if (PreviousVelocity.Z > 0.f) { return; }
	}
	if (Phase == EPhase::Flight && (PreviousVelocity.Z > 0.f || GetAccumulatedTime() + 0.10f < GetCurrentAssetLength())) { return; }
	if (Phase != EPhase::Fall) { Search(Context, Air.Falling, EPhase::Fall); }
}

void FLastBreathGroundLocomotion::SelectLanding(const FAnimationUpdateContext& Context)
{
	const auto& Air = Set->Airborne;
	UPoseSearchDatabase* Landing = Air.LandStill;
	if (bHasInput && PreviousVelocity.SizeSquared2D() > FMath::Square(MovingJumpSpeed))
	{
		using G = ELastBreathGait;
		Landing = Gait == G::StandSprint ? Air.LandSprint :
			(Gait == G::StandRun ? Air.LandRun : Air.LandWalk);
	}
	if (Search(Context, Landing, EPhase::Land)) { bLandingPending = false; }
}

void FLastBreathGroundLocomotion::SelectPose(const FAnimationUpdateContext& Context)
{
	if (bFalling && (bHasTouchedGround || bJumpTakeoff)) { SelectAirPose(Context); return; }
	if (!bGrounded) { PlayIdle(Context); return; }
	if (bLandingPending) { SelectLanding(Context); return; }
	const bool StanceChanged = bCrouched != bWasCrouched;
	if (Phase == EPhase::Land && !StanceChanged)
	{
		if (PhaseTime < 0.16f) { return; }
		if (!bHasInput) { PlayIdle(Context); return; }
		if (const auto* Row = Set->Gaits.Find(Gait)) { Search(Context, Row->Loop, EPhase::Loop); }
		return;
	}
	const bool Finished = GetAccumulatedTime() + BlendTime >= GetCurrentAssetLength();
	if (!bHasInput)
	{
		if (StanceChanged)
		{
			if (Phase == EPhase::StanceChange)
			{
				// Retrace the same footstep from its current pose on an interrupted toggle.
				bReversingStance = !bReversingStance;
				UpdatePlayRate(bReversingStance ? -Set->StancePlayRate : Set->StancePlayRate);
				return;
			}
			const auto& Stance = bRightFootForward ? Set->RightLeadStance : Set->DefaultStance;
			bReversingStance = false;
			bStanceSearchPending = !Search(Context, bCrouched ? Stance.CrouchEnter : Stance.CrouchExit, EPhase::StanceChange);
			return;
		}
		if (Phase == EPhase::StanceChange)
		{
			const bool bPlayingEnterClip = bCrouched != bReversingStance;
			const FVector2D& Window = bPlayingEnterClip ? Set->CrouchEnterWindow : Set->CrouchExitWindow;
			const float Time = GetAccumulatedTime();
			if ((bReversingStance && Time <= Window.X) || (!bReversingStance && (Time >= Window.Y || Finished)))
			{
				PlayIdle(Context);
			}
			return;
		}
		if (Phase == EPhase::Idle || Phase == EPhase::Stop)
		{
			if (Phase == EPhase::Stop && Finished)
			{
				Search(Context, bCrouched ? Set->CrouchedStopIdle : Set->StandingStopIdle, EPhase::Idle);
				return;
			}
			if (Phase == EPhase::Idle) { PlayIdle(Context); }
			return;
		}
		if (PreviousVelocity.SizeSquared2D() <= FMath::Square(0.5f))
		{
			Search(Context, bCrouched ? Set->CrouchedStopIdle : Set->StandingStopIdle, EPhase::Idle);
			return;
		}
		if (const auto* Row = Set->Gaits.Find(Gait))
		{
			Search(Context, Row->Stop, EPhase::Stop);
		}
		return;
	}

	const auto* Row = Set->Gaits.Find(Gait);
	if (!Row) { PlayIdle(Context); return; }
	UPoseSearchDatabase* Loop = Row->Loop;
	if (Phase == EPhase::Idle || Phase == EPhase::Stop || Phase == EPhase::StanceChange)
	{
		Search(Context, Row->Starts, EPhase::Start);
	}
	else if (Gait != ActiveGait)
	{
		if (const auto* Entry = Row->Transitions.Find(ActiveGait))
		{
			Search(Context, Entry->Get(), EPhase::Transition);
		}
		else { Search(Context, Loop, EPhase::Loop); }
	}
	else if (bPivotRequested && Phase == EPhase::Loop && Row->Pivots)
	{
		Search(Context, Row->Pivots, EPhase::Pivot);
	}
	else if (Phase == EPhase::Loop || PhaseTime >= BlendTime)
	{
		// A stable gait already playing its loop should run through its stride.
		if (Phase == EPhase::Loop && ActiveDatabase == Loop) { return; }
		// Some authored one-shots contain a long running tail. Once established at
		// speed, select a real loop even when the continuing tail still has low cost.
		const bool CanContinue = PhaseTime < 0.85f && !Finished;
		Search(Context, Loop, EPhase::Loop, CanContinue);
	}
}

bool FLastBreathGroundLocomotion::Search(const FAnimationUpdateContext& Context, UPoseSearchDatabase* Database,
	EPhase NextPhase, bool AllowContinuing)
{
	using namespace UE::PoseSearch;
	const FPoseHistoryProvider* Provider = Context.GetMessage<FPoseHistoryProvider>();
	const IPoseHistory* History = Provider ? Provider->GetPoseHistoryPtr() : nullptr;
	if (!Database || !Database->Schema || !History) { return false; }

	FPoseSearchContinuingProperties Continuing;
	if (AllowContinuing)
	{
		Continuing.PlayingAsset = GetAnimAsset();
		Continuing.PlayingAssetDatabase = ActiveDatabase;
		Continuing.PlayingAssetAccumulatedTime = GetAccumulatedTime();
		Continuing.bIsPlayingAssetMirrored = GetMirror();
	}
	const UObject* AnimContext = Context.AnimInstanceProxy->GetAnimInstanceObject();
	const FRole Role = Database->Schema->GetDefaultRole();
	const UObject* SearchAsset = Database;
	const FSearchResult Match = UPoseSearchLibrary::MotionMatch(
		MakeArrayView(&AnimContext, 1), MakeArrayView(&Role, 1), MakeArrayView(&History, 1),
		MakeArrayView(&SearchAsset, 1), Continuing, {}, {});
	FPoseSearchBlueprintResult Result;
	if (!Result.InitFrom(Match, 1.0f))
	{
		// Indexing can finish asynchronously in the editor. Keep the current clip
		// while retrying, so a pending loop cannot restart its entry clip every frame.
		return false;
	}
	if (Result.bIsContinuingPoseSearch) { return true; }
	if (UAnimationAsset* Clip = Result.GetAnimationAssetForRole())
	{
		ActiveDatabase = Result.SelectedDatabase;
		ActiveGait = Gait;
		Phase = NextPhase;
		PhaseTime = 0.f;
		const bool AirPhase = NextPhase == EPhase::Takeoff || NextPhase == EPhase::Flight ||
			NextPhase == EPhase::Fall || NextPhase == EPhase::Land;
		const bool Loop = NextPhase == EPhase::Idle || NextPhase == EPhase::Fall || Result.bLoop;
		BlendTo(Context, Clip, Result.SelectedTime, Loop, Result.bIsMirrored,
			ActiveDatabase->Schema->GetMirrorDataTable(Role), AirPhase ? 0.08f : BlendTime, nullptr,
			EAlphaBlendOption::Linear, false, NAME_None, Result.BlendParameters,
			NextPhase == EPhase::StanceChange ? Set->StancePlayRate : 1.f);
		return true;
	}
	return false;
}
