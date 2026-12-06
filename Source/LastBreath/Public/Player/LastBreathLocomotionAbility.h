#pragma once

#include "Abilities/GameplayAbility.h"
#include "LastBreathLocomotionAbility.generated.h"

enum class ELastBreathToggle : uint8 { Walk, Sprint, Crouch };

/** Each granted spec identifies its locomotion toggle through its GAS input ID. */
UCLASS()
class LASTBREATH_API ULastBreathLocomotionAbility : public UGameplayAbility
{
	GENERATED_BODY()

public:
	ULastBreathLocomotionAbility();
	virtual void ActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* EventData) override;
};
