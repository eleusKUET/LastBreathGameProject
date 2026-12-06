#if WITH_DEV_AUTOMATION_TESTS

#include "Animation/LastBreathAnimInstance.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Misc/AutomationTest.h"
#include "Player/LastBreathPlayerCharacter.h"
#include "Tests/AutomationCommon.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLastBreathTrajectoryTest, "LastBreath.Player.Trajectory",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FLastBreathTrajectoryTest::RunTest(const FString& Parameters)
{
	if (!AutomationOpenMap(TEXT("/Game/LastBreath/Levels/L_PlayerFoundation")))
	{
		AddError(TEXT("Could not open the player foundation level."));
		return false;
	}

	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, StartTime = -1.0f, bMoving = false]() mutable
	{
		UWorld* World = AutomationCommon::GetAnyGameWorld();
		APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
		auto* Pawn = PC ? Cast<ALastBreathPlayerCharacter>(PC->GetPawn()) : nullptr;
		auto* Anim = Pawn ? Cast<ULastBreathAnimInstance>(Pawn->GetMesh()->GetAnimInstance()) : nullptr;
		if (!TestNotNull(TEXT("Native player animation is active"), Anim))
		{
			return true;
		}

		const float Now = World->GetTimeSeconds();
		if (StartTime < 0.0f)
		{
			StartTime = Now;
		}
		if (bMoving)
		{
			Pawn->AddMovementInput(FVector::ForwardVector);
		}
		if (Now - StartTime < 1.0f)
		{
			return false;
		}

		const FTransformTrajectory& Path = Anim->GetLocomotionTrajectory();
		if (!TestEqual(TEXT("Pose History received all trajectory samples"), Path.Samples.Num(), 45))
		{
			return true;
		}
		const FVector Origin = Path.GetSampleAtTime(0.0f).Position;
		const FVector Future = Path.GetSampleAtTime(0.7f).Position - Origin;
		if (!bMoving)
		{
			TestTrue(TEXT("Standing prediction stays at the mesh"), Origin.Equals(Pawn->GetMesh()->GetComponentLocation(), 1.0f) && Future.IsNearlyZero(1.0f));
			TestTrue(TEXT("Samples cover the locomotion schema"), Path.Samples[0].TimeInSeconds <= -0.1f && Path.Samples.Last().TimeInSeconds >= 1.0f);
			TestTrue(TEXT("Future samples are 75 ms apart"), FMath::IsNearlyEqual(Path.Samples[44].TimeInSeconds - Path.Samples[43].TimeInSeconds, 0.075f, 0.00001f));
			bMoving = true;
			StartTime = Now;
			return false;
		}

		const FVector History = Origin - Path.GetSampleAtTime(-0.1f).Position;
		const FVector Velocity = Pawn->GetVelocity();
		TestTrue(TEXT("Character reached a forward jog"), Velocity.X > 300.0f);
		TestTrue(TEXT("History tracks the previous tenth of a second"), History.Equals(Velocity * 0.1f, 8.0f));
		TestTrue(TEXT("Predicted displacement follows jog velocity"), Future.Equals(Velocity * 0.7f, 8.0f));
		return true;
	}));
	return true;
}

#endif
