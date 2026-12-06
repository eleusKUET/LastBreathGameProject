#pragma once

#include "Characters/LastBreathCharacterBase.h"
#include "Animation/LastBreathLocomotionSet.h"
#include "GameplayAbilitySpecHandle.h"
#include "LastBreathPlayerCharacter.generated.h"

class UCameraComponent;
class UEnhancedInputLocalPlayerSubsystem;
class UInputAction;
class UInputMappingContext;
class USpringArmComponent;
struct FInputActionValue;
enum class ELastBreathToggle : uint8;

USTRUCT()
struct FLastBreathGaitMovement
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = "Movement", meta = (ClampMin = "1", Units = "cm/s"))
	float Speed = 80.f;
	UPROPERTY(EditAnywhere, Category = "Movement", meta = (ClampMin = "1", Units = "cm/s^2"))
	float BrakingDeceleration = 250.f;
};

UCLASS()
class LASTBREATH_API ALastBreathPlayerCharacter : public ALastBreathCharacterBase
{
	GENERATED_BODY()

public:
	ALastBreathPlayerCharacter();
	bool ActivateGroundJump();
	ELastBreathGait GetGroundGait(bool bCrouched, float GroundSpeed) const;
	float GetGroundBrakingDeceleration(bool bCrouched, float GroundSpeed) const;
	bool IsGroundMovementBlocked() const { return bGroundMovementBlocked; }

protected:
	virtual void BeginPlay() override;
	virtual void MoveBlockedBy(const FHitResult& Impact) override;
	virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;
	virtual void UnPossessed() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	friend class ULastBreathLocomotionAbility;
	enum class EStandRequest : uint8 { None, Stand, Sprint };
	void RequestLocomotionToggle(ELastBreathToggle Toggle);
	void ApplyLocomotionToggle(ELastBreathToggle Toggle);
	void UpdateSpeedLimits();
	ELastBreathGait GetRequestedGait(bool bCrouched) const;
	float GetGaitSpeed(ELastBreathGait Gait) const;
	void RequestStand(EStandRequest Request);
	void RequestGroundJump();
	void ReleaseJump();
	void UpdateStanceCamera(float DeltaSeconds);
	UFUNCTION()
	void MovementUpdated(float DeltaSeconds, FVector PreviousLocation, FVector PreviousVelocity);

	FGameplayAbilitySpecHandle ToggleHandles[3];
	FGameplayAbilitySpecHandle JumpHandle;
	bool bHitGroundObstacle = false;
	bool bGroundMovementBlocked = false;
	bool bJumpStepPending = false;
	bool bJumpInputHeld = false;
	bool bWalkSelected = false;
	bool bSprintSelected = false;
	EStandRequest PendingStand = EStandRequest::None;

	int32 InputBand = INDEX_NONE;
	UPROPERTY(EditDefaultsOnly, EditFixedSize, Category = "Locomotion")
	TMap<ELastBreathGait, FLastBreathGaitMovement> GaitMovement;

	UPROPERTY(VisibleDefaultsOnly, Category = "Input")
	TObjectPtr<UInputAction> WalkAction;
	UPROPERTY(VisibleDefaultsOnly, Category = "Input")
	TObjectPtr<UInputAction> SprintAction;
	UPROPERTY(VisibleDefaultsOnly, Category = "Input")
	TObjectPtr<UInputAction> CrouchAction;
	UPROPERTY(VisibleDefaultsOnly, Category = "Input")
	TObjectPtr<UInputAction> JumpAction;
	void RemovePlayerMapping();
	void Move(const FInputActionValue& Value);
	void EndMove();
	void LookMouse(const FInputActionValue& Value);
	void LookStick(const FInputActionValue& Value);

	UPROPERTY(VisibleAnywhere, Category = "Camera")
	TObjectPtr<USpringArmComponent> CameraBoom;

	UPROPERTY(VisibleAnywhere, Category = "Camera")
	TObjectPtr<UCameraComponent> FollowCamera;

	/** Damping time in seconds for the camera's vertical response to a capsule resize. */
	UPROPERTY(EditDefaultsOnly, Category = "Camera", meta = (ClampMin = "0", Units = "s"))
	float StanceCameraSmoothingTime = 0.18f;
	float PreviousCapsuleHalfHeight = 0.f;
	double RestingCameraOffsetZ = 0.0;
	double StanceCameraVelocity = 0.0;

	UPROPERTY(EditDefaultsOnly, Category = "Camera", meta = (ClampMin = "0"))
	float StickYawRate = 120.0f;
	UPROPERTY(EditDefaultsOnly, Category = "Camera", meta = (ClampMin = "0"))
	float StickPitchRate = 85.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UInputMappingContext> PlayerMapping;

	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UInputAction> MoveAction;

	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UInputAction> MouseLookAction;

	UPROPERTY(EditDefaultsOnly, Category = "Input")
	TObjectPtr<UInputAction> LookAction;

	TWeakObjectPtr<UEnhancedInputLocalPlayerSubsystem> MappedSubsystem;
};
