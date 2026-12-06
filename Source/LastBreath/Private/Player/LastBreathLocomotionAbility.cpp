#include "Player/LastBreathLocomotionAbility.h"
#include "AbilitySystemComponent.h"
#include "Player/LastBreathPlayerCharacter.h"

ULastBreathLocomotionAbility::ULastBreathLocomotionAbility()
{
	InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;
	NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::LocalOnly;
}

void ULastBreathLocomotionAbility::ActivateAbility(FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo, FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* EventData)
{
	const auto* Spec = ActorInfo->AbilitySystemComponent->FindAbilitySpecFromHandle(Handle);
	auto* Player = Cast<ALastBreathPlayerCharacter>(ActorInfo->AvatarActor.Get());
	const bool bCommitted = Spec && Player && CommitAbility(Handle, ActorInfo, ActivationInfo);
	if (bCommitted)
	{
		Player->ApplyLocomotionToggle(static_cast<ELastBreathToggle>(Spec->InputID));
	}
	EndAbility(Handle, ActorInfo, ActivationInfo, true, !bCommitted);
}
