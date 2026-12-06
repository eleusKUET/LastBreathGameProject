#include "LastBreathGameMode.h"

#include "Player/LastBreathPlayerCharacter.h"

ALastBreathGameMode::ALastBreathGameMode()
{
	DefaultPawnClass = ALastBreathPlayerCharacter::StaticClass();
}
