#if WITH_DEV_AUTOMATION_TESTS

#include "AbilitySystemComponent.h"
#include "EnhancedInputSubsystems.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "InputMappingContext.h"
#include "Misc/AutomationTest.h"
#include "Player/LastBreathPlayerCharacter.h"
#include "Tests/AutomationCommon.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FLastBreathPossessionTest, "LastBreath.Player.Possession",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FLastBreathPossessionTest::RunTest(const FString& Parameters)
{
	if (!AutomationOpenMap(TEXT("/Game/LastBreath/Levels/L_PlayerFoundation")))
	{
		AddError(TEXT("Could not open the player foundation level."));
		return false;
	}

	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this]()
	{
		UWorld* World = AutomationCommon::GetAnyGameWorld();
		APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
		ALastBreathPlayerCharacter* Pawn = PC ? Cast<ALastBreathPlayerCharacter>(PC->GetPawn()) : nullptr;
		if (!TestNotNull(TEXT("GameMode spawned and possessed the native player"), Pawn))
		{
			return true;
		}

		UAbilitySystemComponent* ASC = Pawn->GetAbilitySystemComponent();
		auto* Inputs = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(PC->GetLocalPlayer());
		const auto* Mapping = LoadObject<UInputMappingContext>(nullptr, TEXT("/Game/LastBreath/Input/IMC_Player.IMC_Player"));
		if (!TestNotNull(TEXT("Pawn owns an ASC"), ASC) || !TestNotNull(TEXT("Local input subsystem exists"), Inputs)
			|| !TestNotNull(TEXT("Player input mapping exists"), Mapping))
		{
			return true;
		}

		TestTrue(TEXT("GAS knows the player controller"), ASC->AbilityActorInfo->PlayerController.Get() == PC);
		TestTrue(TEXT("Local player owns its mapping"), Inputs->HasMappingContext(Mapping));
		PC->UnPossess();
		TestTrue(TEXT("Unpossessed character remains the GAS owner and avatar"), ASC->GetOwnerActor() == Pawn && ASC->GetAvatarActor() == Pawn);
		TestFalse(TEXT("GAS released the old player controller"), ASC->AbilityActorInfo->PlayerController.IsValid());
		TestFalse(TEXT("Unpossessing removes the local mapping"), Inputs->HasMappingContext(Mapping));

		Pawn->SpawnDefaultController();
		AController* AI = Pawn->GetController();
		TestTrue(TEXT("An AI controller can possess the character"), AI && !AI->IsPlayerController());
		TestTrue(TEXT("AI possession keeps the same avatar"), ASC->GetAvatarActor() == Pawn);
		TestFalse(TEXT("AI possession does not acquire the local mapping"), Inputs->HasMappingContext(Mapping));

		PC->Possess(Pawn);
		TestTrue(TEXT("Repossessing refreshes the GAS controller"), ASC->AbilityActorInfo->PlayerController.Get() == PC);
		TestTrue(TEXT("Repossessing restores the mapping"), Inputs->HasMappingContext(Mapping));
		if (IsValid(AI))
		{
			AI->Destroy();
		}
		return true;
	}));
	return true;
}

#endif
