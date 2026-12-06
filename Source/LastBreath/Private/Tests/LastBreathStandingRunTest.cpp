#if WITH_DEV_AUTOMATION_TESTS

#include "Animation/LastBreathAnimInstance.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Misc/AutomationTest.h"
#include "Player/LastBreathPlayerCharacter.h"
#include "PoseSearch/PoseSearchDatabase.h"
#include "Tests/AutomationCommon.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLastBreathStandingRunTest, "LastBreath.Player.StandingRun",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FLastBreathStandingRunTest::RunTest(const FString& Parameters)
{
	if (!AutomationOpenMap(TEXT("/Game/LastBreath/Levels/L_PlayerFoundation")))
	{
		AddError(TEXT("Could not open the player foundation level."));
		return false;
	}

	const auto* Set = GetDefault<ULastBreathAnimInstance>()->GetGroundedLocomotionSet();
	const auto* Run = Set ? Set->Gaits.Find(ELastBreathGait::StandRun) : nullptr;
	if (!TestTrue(TEXT("All three standing run databases load"), Run && Run->Starts && Run->Loop && Run->Stop))
	{
		return false;
	}
	const auto* Starts = Run->Starts.Get();
	const auto* Loop = Run->Loop.Get();
	const auto* Stops = Run->Stop.Get();

	struct FStep
	{
		const TCHAR* Name;
		float ForwardInput;
		const UPoseSearchDatabase* ExpectedDatabase;
		float HoldSeconds;
	};
	const TArray<FStep> Steps = {
		{ TEXT("Idle"), 0, nullptr, 0.5f },
		{ TEXT("Forward start"), 1, Starts, 0 },
		{ TEXT("Sustained loop"), 1, Loop, 0.5f },
		{ TEXT("Stop on release"), 0, Stops, 0 },
		{ TEXT("Reverse during stop"), -1, Starts, 0 },
		{ TEXT("Release during start"), 0, Stops, 0 },
		{ TEXT("Settle into idle"), 0, nullptr, 0.3f }
	};

	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Steps, Loop, Index = 0,
		StepTime = -1.0f, MatchedSince = -1.0f, StartingForward = FVector::ZeroVector,
		PreviousTickOption = EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered]() mutable
	{
		UWorld* World = AutomationCommon::GetAnyGameWorld();
		APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
		auto* Pawn = PC ? Cast<ALastBreathPlayerCharacter>(PC->GetPawn()) : nullptr;
		auto* Anim = Pawn ? Cast<ULastBreathAnimInstance>(Pawn->GetMesh()->GetAnimInstance()) : nullptr;
		if (!TestNotNull(TEXT("Native player animation is active"), Anim))
		{
			return true;
		}

		const FStep& Step = Steps[Index];
		const float Now = World->GetTimeSeconds();
		if (StepTime < 0.0f)
		{
			if (Index == 0)
			{
				// Standalone test runs reuse the pawn. Put it at the start of the open test lane.
				const float Height = Pawn->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
				Pawn->SetActorLocationAndRotation(FVector(-1500.0f, 0.0f, Height + 6.0f), FRotator::ZeroRotator,
					false, nullptr, ETeleportType::TeleportPhysics);
				StartingForward = Pawn->GetActorForwardVector();
				// Pose Search needs evaluated bone history even when automation has no viewport.
				PreviousTickOption = Pawn->GetMesh()->VisibilityBasedAnimTickOption;
				Pawn->GetMesh()->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
			}
			StepTime = Now;
		}
		Pawn->AddMovementInput(StartingForward, Step.ForwardInput);

		// Verify the pose that dominates the mesh, including blends between databases.
		const FAnimTickRecord* Dominant = nullptr;
		for (const FAnimTickRecord& Player : Anim->GetUngroupedActivePlayersRead())
		{
			if (Player.SourceAsset && (!Dominant || Player.EffectiveBlendWeight > Dominant->EffectiveBlendWeight))
			{
				Dominant = &Player;
			}
		}
		const UAnimationAsset* Clip = Dominant ? Dominant->SourceAsset.Get() : nullptr;
		const bool bMatches = Step.ExpectedDatabase
			? Clip && Step.ExpectedDatabase->Contains(Clip) && Dominant->bLooping == (Step.ExpectedDatabase == Loop)
			: Clip && Anim->GetGroundedLocomotionSet()->StandingStopIdle &&
				Anim->GetGroundedLocomotionSet()->StandingStopIdle->Contains(Clip) && Pawn->GetVelocity().IsNearlyZero();
		if (bMatches)
		{
			if (MatchedSince < 0.0f)
			{
				MatchedSince = Now;
			}
			if (Now - MatchedSince >= Step.HoldSeconds)
			{
				if (Step.ExpectedDatabase == Loop)
				{
					TestTrue(TEXT("The capsule is travelling during the sustained run"), Pawn->GetVelocity().Size2D() > 0.0f);
				}
				AddInfo(FString::Printf(TEXT("%s played %s, capsule speed %.0f cm/s"),
					Step.Name, *GetNameSafe(Clip), Pawn->GetVelocity().Size2D()));
				++Index;
				StepTime = MatchedSince = -1.0f;
				if (Index == Steps.Num())
				{
					Pawn->GetMesh()->VisibilityBasedAnimTickOption = PreviousTickOption;
					return true;
				}
				return false;
			}
		}
		else
		{
			MatchedSince = -1.0f;
		}
		if (Now - StepTime > 5.0f)
		{
			Pawn->GetMesh()->VisibilityBasedAnimTickOption = PreviousTickOption;
			AddError(FString::Printf(TEXT("%s timed out. Dominant animation was %s."), Step.Name, *GetNameSafe(Clip)));
			return true;
		}
		return false;
	}));
	return true;
}

#endif
