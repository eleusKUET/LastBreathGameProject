#if WITH_DEV_AUTOMATION_TESTS

#include "Animation/LastBreathAnimInstance.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Misc/AutomationTest.h"
#include "Player/LastBreathPlayerCharacter.h"
#include "Tests/AutomationCommon.h"
#include "PoseSearch/PoseSearchDatabase.h"
#if WITH_EDITOR
#include "PoseSearch/PoseSearchDerivedData.h"
#endif

IMPLEMENT_COMPLEX_AUTOMATION_TEST(FLastBreathRunStartRotationTest, "LastBreath.Player.RunStartRotation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

void FLastBreathRunStartRotationTest::GetTests(TArray<FString>& Names, TArray<FString>& Cases) const
{
	Names.Append({ TEXT("Left90"), TEXT("Right90"), TEXT("Behind180") });
	Cases.Append({ TEXT("-90"), TEXT("90"), TEXT("180") });
}

bool FLastBreathRunStartRotationTest::RunTest(const FString& Parameters)
{
	if (!AutomationOpenMap(TEXT("/Game/LastBreath/Levels/L_PlayerFoundation")))
	{
		AddError(TEXT("Could not open the player foundation level."));
		return false;
	}

	auto VerifyTurn = [this, Angle = FCString::Atof(*Parameters),
		StartTime = -1.0, WaitDeadline = FPlatformTime::Seconds() + 60.0, InitialRoot = FTransform::Identity, Direction = FVector::ZeroVector,
		StartClip = FString(), PeakYaw = 0.0, MaxTranslation = 0.0, MaxSpeed = 0.0,
		PreviousTickOption = EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered]() mutable
	{
		UWorld* World = AutomationCommon::GetAnyGameWorld();
		APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
		auto* Pawn = PC ? Cast<ALastBreathPlayerCharacter>(PC->GetPawn()) : nullptr;
		auto* Mesh = Pawn ? Pawn->GetMesh() : nullptr;
		auto* Anim = Mesh ? Cast<ULastBreathAnimInstance>(Mesh->GetAnimInstance()) : nullptr;
		if (!TestNotNull(TEXT("The native player anim instance is active"), Anim))
		{
			return true;
		}

		const double Now = World->GetTimeSeconds();
		if (StartTime < 0.0)
		{
#if WITH_EDITOR
			// Fixed-step automation can advance seconds while the editor compiles its indices.
			using namespace UE::PoseSearch;
			const auto* Library = Anim->GetGroundedLocomotionSet();
			const auto* Run = Library ? Library->Gaits.Find(ELastBreathGait::StandRun) : nullptr;
			if (!Run || !Run->Starts || !Run->Loop || !Run->Stop || !Library->StandingStopIdle)
			{
				AddError(TEXT("Standing run databases are missing."));
				return true;
			}
			for (const auto* Database : { Run->Starts.Get(), Run->Loop.Get(), Run->Stop.Get(), Library->StandingStopIdle.Get() })
			{
				const auto Ready = FAsyncPoseSearchDatabasesManagement::RequestAsyncBuildIndex(Database, ERequestAsyncBuildFlag::ContinueRequest);
				if (Ready == EAsyncBuildIndexResult::Failed || FPlatformTime::Seconds() > WaitDeadline)
				{
					AddError(FString::Printf(TEXT("Index unavailable: %s"), *GetNameSafe(Database)));
					return true;
				}
				if (Ready == EAsyncBuildIndexResult::InProgress) { return false; }
			}
#endif
			// A headless run needs evaluated bones to measure the actual output on the mesh.
			PreviousTickOption = Mesh->VisibilityBasedAnimTickOption;
			Mesh->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
			StartTime = Now;
		}
		const double Elapsed = Now - StartTime;
		const FTransform Root = Mesh->GetSocketTransform(TEXT("root"), RTS_Component);
		if (Elapsed < 0.6)
		{
			InitialRoot = Root;
			Direction = Pawn->GetActorForwardVector().RotateAngleAxis(Angle, FVector::UpVector);
			return false;
		}
		if (Elapsed < 2.3)
		{
			Pawn->AddMovementInput(Direction);
		}
		const double Yaw = (Root.GetRotation() * InitialRoot.GetRotation().Inverse()).Rotator().Yaw;
		if (FMath::Abs(Yaw) > FMath::Abs(PeakYaw))
		{
			PeakYaw = Yaw;
		}
		MaxTranslation = FMath::Max(MaxTranslation, FVector::Distance(Root.GetTranslation(), InitialRoot.GetTranslation()));
		MaxSpeed = FMath::Max(MaxSpeed, Pawn->GetVelocity().Size2D());
		const TArray<FAnimTickRecord>& Players = Anim->GetUngroupedActivePlayersRead();
		for (const FAnimTickRecord& Player : Players)
		{
			if (StartClip.IsEmpty() && Player.EffectiveBlendWeight >= 0.5f && Player.SourceAsset)
			{
				const FString Name = Player.SourceAsset->GetName();
				if (Name.StartsWith(TEXT("AN_Run_Start_")))
				{
					StartClip = Name;
				}
			}
		}
		// Standalone automation can reuse this pawn for the next test. Finish the stop blend.
		const auto* IdleSet = Anim->GetGroundedLocomotionSet()->StandingStopIdle.Get();
		const bool bSettled = Players.Num() == 1 && IdleSet && IdleSet->Contains(Players[0].SourceAsset.Get());
		if (Elapsed < 3.5 || (!bSettled && Elapsed < 6.0))
		{
			return false;
		}

		Mesh->VisibilityBasedAnimTickOption = PreviousTickOption;
		TestTrue(TEXT("The stop blend finished in idle"), bSettled);
		AddInfo(FString::Printf(TEXT("%.0f degree start: %s, peak root yaw %.1f°, final yaw %.2f°, max root translation %.4f cm"),
			Angle, *StartClip, PeakYaw, Yaw, MaxTranslation));
		TestTrue(TEXT("A start clip matched the requested turn magnitude"),
			StartClip.Contains(FMath::Abs(Angle) == 90.f ? TEXT("90deg") : TEXT("180deg")));
		TestTrue(TEXT("The root turned independently of the capsule"), FMath::Abs(PeakYaw) > 5.0);
		if (FMath::Abs(Angle) == 90.f)
		{
			TestTrue(TEXT("The visual root initially trails the capsule into the turn"), PeakYaw * Angle < 0.0);
		}
		TestTrue(TEXT("Root translation stayed at its standing value on all three axes"), MaxTranslation < 0.1);
		TestTrue(TEXT("Character Movement reached its jog speed and turned to the input"),
			MaxSpeed > 440.0 && FVector::DotProduct(Pawn->GetActorForwardVector(), Direction) > 0.999);
		TestTrue(TEXT("The root recovered to capsule facing after release"), FMath::Abs(Yaw) < 2.0);
		return true;
	};
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(MoveTemp(VerifyTurn)));
	return true;
}

#endif
