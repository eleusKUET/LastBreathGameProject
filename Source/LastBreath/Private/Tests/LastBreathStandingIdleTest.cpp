#if WITH_DEV_AUTOMATION_TESTS

#include "Animation/AnimSequence.h"
#include "Animation/LastBreathAnimInstance.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Misc/AutomationTest.h"
#include "Player/LastBreathPlayerCharacter.h"
#include "PoseSearch/PoseSearchDatabase.h"
#include "Tests/AutomationCommon.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLastBreathStandingIdleTest, "LastBreath.Player.StandingIdle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FLastBreathStandingIdleTest::RunTest(const FString& Parameters)
{
	if (!AutomationOpenMap(TEXT("/Game/LastBreath/Levels/L_PlayerFoundation")))
	{
		AddError(TEXT("Could not open the player foundation level."));
		return false;
	}

	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, FirstPose = TArray<FTransform>(),
		FirstClipTime = 0.0f, StartTime = -1.0f]() mutable
	{
		UWorld* World = AutomationCommon::GetAnyGameWorld();
		APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
		auto* Pawn = PC ? Cast<ALastBreathPlayerCharacter>(PC->GetPawn()) : nullptr;
		if (!TestNotNull(TEXT("Native player is possessed"), Pawn))
		{
			return true;
		}

		USkeletalMeshComponent* Mesh = Pawn->GetMesh();
		auto* Anim = Cast<ULastBreathAnimInstance>(Mesh->GetAnimInstance());
		if (!TestNotNull(TEXT("Native animation instance is active"), Anim))
		{
			return true;
		}

		const float Now = World->GetTimeSeconds();
		if (StartTime < 0.0f)
		{
			StartTime = Now;
		}
		const TArray<FAnimTickRecord>& Players = Anim->GetUngroupedActivePlayersRead();
		if (Players.IsEmpty() && Now - StartTime < 2.0f)
		{
			return false;
		}
		if (!TestEqual(TEXT("One sequence player is active"), Players.Num(), 1)
			|| !TestNotNull(TEXT("Sequence has a playback clock"), Players[0].TimeAccumulator))
		{
			return true;
		}

		if (!FirstPose.IsEmpty() && Now - StartTime < 0.5f)
		{
			return false;
		}
		// Headless runs also need finalized bone transforms for the two samples.
		Mesh->RefreshBoneTransforms();
		const TArray<FTransform>& Pose = Mesh->GetComponentSpaceTransforms();
		if (!TestTrue(TEXT("The mesh has an evaluated skeleton"), Pose.Num() > 1))
		{
			return true;
		}
		const float ClipTime = *Players[0].TimeAccumulator;
		if (FirstPose.IsEmpty())
		{
			TestEqual(TEXT("The rig is HumanoidComplete"), GetNameSafe(Mesh->GetSkeletalMeshAsset()), FString(TEXT("SK_HumanoidComplete")));
			const auto* IdleSet = Anim->GetGroundedLocomotionSet()->StandingStopIdle.Get();
			TestTrue(TEXT("An authored standing idle is active"), IdleSet && IdleSet->Contains(Players[0].SourceAsset.Get()));
			TestTrue(TEXT("The idle loops"), Players[0].bLooping);
			FirstPose = Pose;
			FirstClipTime = ClipTime;
			StartTime = Now;
			return false;
		}

		TestTrue(TEXT("Idle time advanced"), !FMath::IsNearlyEqual(FirstClipTime, ClipTime));
		bool bPoseChanged = false;
		if (TestEqual(TEXT("Both samples use the same bones"), Pose.Num(), FirstPose.Num()))
		{
			for (int32 Bone = 1; Bone < Pose.Num(); ++Bone)
			{
				if (!Pose[Bone].Equals(FirstPose[Bone], 0.001f))
				{
					bPoseChanged = true;
					break;
				}
			}
		}
		TestTrue(TEXT("The evaluated character pose moves"), bPoseChanged);
		return true;
	}));
	return true;
}

#endif
