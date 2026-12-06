#pragma once

#include "AbilitySystemInterface.h"
#include "GameFramework/Character.h"
#include "LastBreathCharacterBase.generated.h"

class UAbilitySystemComponent;

/** Shared GAS owner and avatar for player, enemy and NPC characters. */
UCLASS(Abstract)
class LASTBREATH_API ALastBreathCharacterBase : public ACharacter, public IAbilitySystemInterface
{
	GENERATED_BODY()

public:
	ALastBreathCharacterBase();
	virtual UAbilitySystemComponent* GetAbilitySystemComponent() const override;

protected:
	virtual void NotifyControllerChanged() override;

private:
	UPROPERTY(VisibleAnywhere, Category = "Abilities")
	TObjectPtr<UAbilitySystemComponent> AbilitySystem;
};
