#include "Characters/LastBreathCharacterBase.h"

#include "AbilitySystemComponent.h"

ALastBreathCharacterBase::ALastBreathCharacterBase()
{
	AbilitySystem = CreateDefaultSubobject<UAbilitySystemComponent>(TEXT("AbilitySystem"));
}

UAbilitySystemComponent* ALastBreathCharacterBase::GetAbilitySystemComponent() const
{
	return AbilitySystem;
}

void ALastBreathCharacterBase::NotifyControllerChanged()
{
	// The ASC initializes on spawn. Keep the same avatar when a controller takes or releases possession.
	AbilitySystem->InitAbilityActorInfo(this, this);
	Super::NotifyControllerChanged();
}
