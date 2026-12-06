#if WITH_DEV_AUTOMATION_TESTS

#include "Camera/PlayerCameraManager.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GenericPlatform/GenericPlatformInputDeviceMapper.h"
#include "Input/Events.h"
#include "Misc/AutomationTest.h"
#include "Player/LastBreathPlayerCharacter.h"
#include "Slate/SceneViewport.h"
#include "Tests/AutomationCommon.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLastBreathStickCameraTest, "LastBreath.Player.StickCamera",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FLastBreathStickCameraTest::RunTest(const FString& Parameters)
{
	if (!AutomationOpenMap(TEXT("/Game/LastBreath/Levels/L_PlayerFoundation"))) { return false; }

	auto CheckOrbit = [this, Start = -1.0, Index = 0, SavedView = FRotator::ZeroRotator,
		ReleasedView = FRotator::ZeroRotator, PawnFacing = FRotator::ZeroRotator, bReleased = false]() mutable
	{
		UWorld* World = AutomationCommon::GetAnyGameWorld();
		APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
		auto* Pawn = PC ? Cast<ALastBreathPlayerCharacter>(PC->GetPawn()) : nullptr;
		UGameViewportClient* Client = World ? World->GetGameViewport() : nullptr;
		FSceneViewport* Viewport = Client ? Client->GetGameViewport() : nullptr;
		if (!TestNotNull(TEXT("Local player in the foundation level"), Pawn) ||
			!TestNotNull(TEXT("Gameplay viewport"), Viewport) || !TestNotNull(TEXT("Gameplay camera"), PC->PlayerCameraManager.Get()))
		{
			return true;
		}
		const FVector2D Cases[] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {0.707, 0.707}, {-0.707, -0.707}, {0.1, 0.1}};
		const double Now = World->GetTimeSeconds();
		if (Start < 0.0)
		{
			if (Index == 0)
			{
				SavedView = PC->GetControlRotation();
				PawnFacing = Pawn->GetActorRotation();
			}
			PC->SetControlRotation(FRotator::ZeroRotator);
			Start = Now;
			bReleased = false;
			return false;
		}

		const FVector2D Stick = Cases[Index];
		const double Elapsed = Now - Start;
		const FRotator View = PC->PlayerCameraManager->GetCameraRotation().GetNormalized();
		if (Elapsed >= 0.35 && !bReleased)
		{
			const bool bDeadZone = Stick.Size() < 0.2;
			const auto AxisMatches = [bDeadZone](double Angle, double Axis)
			{
				return bDeadZone || Axis == 0.0 ? FMath::Abs(Angle) < 0.1 : Angle * FMath::Sign(Axis) > 2.0;
			};
			TestTrue(FString::Printf(TEXT("Stick (%.2f, %.2f) gives camera yaw %.2f, pitch %.2f"),
				Stick.X, Stick.Y, View.Yaw, View.Pitch), AxisMatches(View.Yaw, Stick.X) && AxisMatches(View.Pitch, Stick.Y));
			bReleased = true;
		}
		if (Elapsed < 0.45)
		{
			// Send device-space events through the game viewport, including its axis conversions.
			const FInputDeviceId Device = IPlatformInputDeviceMapper::Get().GetDefaultInputDevice();
			const auto SendAxis = [&](FKey Key, float Amount)
			{
				Viewport->OnAnalogValueChanged(FGeometry(), FAnalogInputEvent(Key, FModifierKeysState(), Device, false, 0, 0, Amount));
			};
			SendAxis(EKeys::Gamepad_RightX, bReleased ? 0.f : Stick.X);
			SendAxis(EKeys::Gamepad_RightY, bReleased ? 0.f : Stick.Y);
			ReleasedView = View;
			return false;
		}
		if (Elapsed < 0.55) { return false; }
		TestTrue(TEXT("View stays still after stick release"), View.Equals(ReleasedView, 0.05));
		TestTrue(TEXT("Stationary pawn keeps its facing"), Pawn->GetActorRotation().Equals(PawnFacing, 0.05));
		Start = -1.0;
		if (++Index < UE_ARRAY_COUNT(Cases)) { return false; }
		PC->SetControlRotation(SavedView);
		return true;
	};
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(MoveTemp(CheckOrbit)));
	return true;
}

#endif
