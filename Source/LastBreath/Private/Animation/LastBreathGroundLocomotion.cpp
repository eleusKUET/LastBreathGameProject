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
	// Toe contact and settled recovery in AN_Leap_FeetToFeet_Fd0cm.
	constexpr float IdleJumpContact = 0.80f;
	constexpr float IdleJumpRecovered = 1.60f;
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

float FLastBreathGroundLocomotion::ReadFootSeparation(const USkeletalMeshComponent* Mesh)
{
	// HumanoidComplete faces -Y. Measure the last evaluated pose in root space.
	if (!Mesh) { return 0.f; }
	const FVector Left = Mesh->GetSocketTransform(TEXT("LeftFoot"), RTS_Component).GetLocation();
	const FVector Right = Mesh->GetSocketTransform(TEXT("RightFoot"), RTS_Component).GetLocation();
	const FQuat Root = Mesh->GetSocketTransform(TEXT("root"), RTS_Component).GetRotation();
	return Root.UnrotateVector(Right - Left).Y;
}

void FLastBreathGroundLocomotion::ReadMovement(const UCharacterMovementComponent* Movement, const UPoseSearchDatabase* MovingJumpFlight)
{
	const bool HadInput = bHasInput;
	const bool PreviouslyCrouched = bCrouched;
	const bool WasFalling = bFalling;
	bGrounded = Movement && Movement->IsMovingOnGround();
	bFalling = Movement && Movement->IsFalling();
	if (bGrounded) { LaunchHeight = Movement->GetCharacterOwner()->GetActorLocation().Z; }
	if (bFalling && !WasFalling)
	{
		// A walk-off has no successful character jump and goes straight to the fall search.
		bJumpTakeoff = Movement->GetCharacterOwner()->JumpCurrentCount > 0;
		PairedFlight = bJumpTakeoff ? MovingJumpFlight : nullptr;
		TouchdownFootSeparation = 0.f;
		bMovingTakeoff = PairedFlight || Movement->Velocity.SizeSquared2D() > FMath::Square(MovingJumpSpeed);
		bLandingPending = false;
	}
	if (bFalling)
	{
		const float Gravity = -Movement->GetGravityZ();
		const float VerticalSpeed = Movement->Velocity.Z;
		HeightAboveLaunch = Movement->GetCharacterOwner()->GetActorLocation().Z - LaunchHeight;
		if (Gravity > UE_SMALL_NUMBER)
		{
			SecondsToLaunchHeight = (VerticalSpeed + FMath::Sqrt(FMath::Max(0.f,
				VerticalSpeed * VerticalSpeed + 2.f * Gravity * HeightAboveLaunch))) / Gravity;
		}
		else { SecondsToLaunchHeight = 0.f; }
	}
	if (PairedFlight && WasFalling && (bGrounded || (bFalling && Movement->Velocity.Z <= 0.f)))
	{
		// The flight ends with the ankles side by side. Retain the last distinct
		// lead on descent through that neutral contact pose.
		const float Separation = ReadFootSeparation(Movement->GetCharacterOwner()->GetMesh());
		if (FMath::Abs(Separation) > FLastBreathFootEntries::NeutralDistance)
		{
			TouchdownFootSeparation = Separation;
		}
	}
	if (WasFalling && bGrounded && bHasTouchedGround)
	{
		bLandingPending = true;
		const auto* Mesh = Movement->GetCharacterOwner()->GetMesh();
		// At the end of flight the ankles line up horizontally. Toe height
		// distinguishes the supporting foot from the foot about to swing.
		const float LeftZ = Mesh->GetSocketLocation(TEXT("LeftFootThumb1")).Z;
		const float RightZ = Mesh->GetSocketLocation(TEXT("RightFootThumb1")).Z;
		bLandedOnLeftToe = Phase == EPhase::Flight && LeftZ + 2.f < RightZ;
	}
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
				bRightFootForward = ReadFootSeparation(Movement->GetCharacterOwner()->GetMesh()) < 0.f;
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
	IdleReturnDatabase = nullptr;
	PairedFlight = nullptr;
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
		// A settled idle can already be using a foot-specific database. A stationary
		// stop tail still needs the normal stop-to-idle search over both leads.
		const auto* ReturnIdle = Phase == EPhase::Idle ? ActiveDatabase : Set->StandingStopIdle.Get();
		const auto PhaseAtLaunch = bMovingTakeoff ? EPhase::Flight : EPhase::Takeoff;
		const auto* Database = PairedFlight ? PairedFlight : (bMovingTakeoff ? Air.MovingFlight.Get() : Air.IdleTakeoff.Get());
		if (!Search(Context, Database, PhaseAtLaunch)) { return; }
		IdleReturnDatabase = bMovingTakeoff ? nullptr : ReturnIdle;
		bJumpTakeoff = false;
		if (SecondsToLaunchHeight > UE_SMALL_NUMBER)
		{
			const float ContactTime = bMovingTakeoff ? GetCurrentAssetLength() : IdleJumpContact;
			FlightPlayRate = FMath::Clamp((ContactTime - GetAccumulatedTime()) / SecondsToLaunchHeight, 0.25f, 2.f);
			UpdatePlayRate(FlightPlayRate);
		}
		return;
	}
	if (Phase == EPhase::Takeoff && GetAccumulatedTime() <= IdleJumpContact + Context.GetDeltaTime()) { return; }
	if (Phase == EPhase::Flight && (PreviousVelocity.Z > 0.f || HeightAboveLaunch >= -5.f)) { return; }
	if (Phase != EPhase::Fall) { Search(Context, Air.Falling, EPhase::Fall); }
}

void FLastBreathGroundLocomotion::SelectLanding(const FAnimationUpdateContext& Context)
{
	const auto& Air = Set->Airborne;
	if (Phase == EPhase::Takeoff && !bMovingTakeoff && !bHasInput &&
		FMath::IsNearlyEqual(GetAccumulatedTime(), IdleJumpContact, 0.08f))
	{
		UpdatePlayRate(1.f);
		Phase = EPhase::Land;
		PhaseTime = 0.f;
		bLandingPending = false;
		return;
	}
	UPoseSearchDatabase* Landing = PairedFlight
		? Air.JogStopEntries.Choose(TouchdownFootSeparation, Air.LandStill) : Air.LandStill.Get();
	if (bHasInput && PreviousVelocity.SizeSquared2D() > FMath::Square(MovingJumpSpeed))
	{
		using G = ELastBreathGait;
		Landing = Gait == G::StandSprint ? Air.LandSprint :
			(Gait == G::StandRun ? Air.LandRun : Air.LandWalk);
		if (bLandedOnLeftToe)
		{
			if (const auto* Alternate = Air.LeftSupportLandings.Find(Landing); Alternate && *Alternate)
			{
				Landing = Alternate->Get();
			}
		}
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
		if (ActiveDatabase == Set->Airborne.IdleTakeoff && !bHasInput && GetAccumulatedTime() < IdleJumpRecovered) { return; }
		// Let the first recovery step transfer weight before searching the gait loop.
		if (bHasInput && Gait == ActiveGait)
		{
			const auto& Air = Set->Airborne;
			const float Time = GetAccumulatedTime();
			if ((Air.IsLandingVariant(ActiveDatabase, Air.LandWalk) && Time < 0.30f) ||
				(Air.IsLandingVariant(ActiveDatabase, Air.LandRun) && Time < 0.40f) ||
				(Air.IsLandingVariant(ActiveDatabase, Air.LandSprint) && Time < 0.27f)) { return; }
		}
		if (PairedFlight && Set->Airborne.IsStopLanding(ActiveDatabase) && !bHasInput && !bCrouched)
		{
			// The trailing foot is still settling during the first recovery step.
			if (GetAccumulatedTime() >= 0.80f) { Search(Context, Set->StandingStopIdle, EPhase::Idle); }
			return;
		}
		if (PhaseTime < 0.16f) { return; }
		if (!bHasInput)
		{
			if (ActiveDatabase == Set->Airborne.IdleTakeoff && IdleReturnDatabase && !bCrouched)
			{
				Search(Context, IdleReturnDatabase, EPhase::Idle);
			}
			else { PlayIdle(Context); }
			return;
		}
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

bool FLastBreathGroundLocomotion::Search(const FAnimationUpdateContext& Context, const UPoseSearchDatabase* Database,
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
		FlightPlayRate = 1.f;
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
