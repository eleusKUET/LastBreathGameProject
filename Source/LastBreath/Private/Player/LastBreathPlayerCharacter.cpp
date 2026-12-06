#include "Player/LastBreathPlayerCharacter.h"

#include "Animation/LastBreathAnimInstance.h"
#include "AbilitySystemComponent.h"
#include "Abilities/GameplayAbility_CharacterJump.h"
#include "Player/LastBreathLocomotionAbility.h"
#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "Engine/LocalPlayer.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "UObject/ConstructorHelpers.h"

ALastBreathPlayerCharacter::ALastBreathPlayerCharacter()
{
	bUseControllerRotationYaw = false;
	GetCapsuleComponent()->InitCapsuleSize(42.0f, 96.0f);
	UCharacterMovementComponent* Movement = GetCharacterMovement();
	Movement->bOrientRotationToMovement = true;
	Movement->RotationRate = FRotator(0.0f, -1.0f, 0.0f);
	Movement->GetNavAgentPropertiesRef().bCanCrouch = true;
	Movement->SetCrouchedHalfHeight(56.0f);
	Movement->bUseSeparateBrakingFriction = true;
	Movement->BrakingFriction = 0.f;
	using G = ELastBreathGait;
	// Traversal speed at the loop's authored cadence, and braking for that stride.
	GaitMovement = {
		{ G::StandWalk, {80.f, 250.f} }, { G::StandFastWalk, {240.f, 850.f} },
		{ G::StandRun, {560.f, 1900.f} }, { G::StandSprint, {680.f, 1250.f} },
		{ G::CrouchSlowWalk, {80.f, 300.f} }, { G::CrouchWalk, {240.f, 1450.f} },
		{ G::CrouchFastWalk, {350.f, 1500.f} }, { G::CrouchJog, {450.f, 2400.f} }
	};
	UpdateSpeedLimits();

	CameraBoom = CreateDefaultSubobject<USpringArmComponent>(TEXT("CameraBoom"));
	CameraBoom->SetupAttachment(GetRootComponent());
	CameraBoom->TargetArmLength = 360.0f;
	CameraBoom->TargetOffset.Z = 60.0f;
	CameraBoom->bUsePawnControlRotation = true;

	FollowCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("FollowCamera"));
	FollowCamera->SetupAttachment(CameraBoom, USpringArmComponent::SocketName);

	static ConstructorHelpers::FObjectFinder<USkeletalMesh> Humanoid(TEXT("/Game/Prototype/Rigs/HumanoidComplete/SK_HumanoidComplete"));
	GetMesh()->SetSkeletalMeshAsset(Humanoid.Object);
	// HumanoidComplete faces -Y. Match the reference pawn's mesh offset from the capsule floor.
	const float MeshZ = -GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight() - 2.0f;
	GetMesh()->SetRelativeLocationAndRotation(FVector(0.0f, 0.0f, MeshZ), FRotator(0.0f, 90.0f, 0.0f));
	GetMesh()->SetAnimInstanceClass(ULastBreathAnimInstance::StaticClass());

	static ConstructorHelpers::FObjectFinder<UInputMappingContext> Mapping(TEXT("/Game/LastBreath/Input/IMC_Player"));
	static ConstructorHelpers::FObjectFinder<UInputAction> MoveInput(TEXT("/Game/LastBreath/Input/IA_Move"));
	static ConstructorHelpers::FObjectFinder<UInputAction> MouseInput(TEXT("/Game/LastBreath/Input/IA_MouseLook"));
	static ConstructorHelpers::FObjectFinder<UInputAction> LookInput(TEXT("/Game/Input/Actions/IA_Look"));
	PlayerMapping = Mapping.Object;
	MoveAction = MoveInput.Object;
	MouseLookAction = MouseInput.Object;
	LookAction = LookInput.Object;
	static ConstructorHelpers::FObjectFinder<UInputAction> Walk(TEXT("/Game/LastBreath/Input/IA_Walk"));
	static ConstructorHelpers::FObjectFinder<UInputAction> Sprint(TEXT("/Game/LastBreath/Input/IA_Sprint"));
	static ConstructorHelpers::FObjectFinder<UInputAction> CrouchInput(TEXT("/Game/LastBreath/Input/IA_Crouch"));
	static ConstructorHelpers::FObjectFinder<UInputAction> JumpInput(TEXT("/Game/LastBreath/Input/IA_JumpParkour"));
	WalkAction = Walk.Object;
	SprintAction = Sprint.Object;
	CrouchAction = CrouchInput.Object;
	JumpAction = JumpInput.Object;
}

void ALastBreathPlayerCharacter::BeginPlay()
{
	Super::BeginPlay();
	UpdateSpeedLimits();
	PreviousCapsuleHalfHeight = GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	RestingCameraOffsetZ = CameraBoom->TargetOffset.Z;
	CameraBoom->AddTickPrerequisiteComponent(GetCharacterMovement());
	OnCharacterMovementUpdated.AddDynamic(this, &ThisClass::MovementUpdated);
	if (HasAuthority())
	{
		for (int32 InputID = 0; InputID < UE_ARRAY_COUNT(ToggleHandles); ++InputID)
		{
			ToggleHandles[InputID] = GetAbilitySystemComponent()->GiveAbility(
				FGameplayAbilitySpec(ULastBreathLocomotionAbility::StaticClass(), 1, InputID, this));
		}
		JumpHandle = GetAbilitySystemComponent()->GiveAbility(FGameplayAbilitySpec(UGameplayAbility_CharacterJump::StaticClass()));
	}
}

void ALastBreathPlayerCharacter::RequestLocomotionToggle(ELastBreathToggle Toggle)
{
	GetAbilitySystemComponent()->TryActivateAbility(ToggleHandles[static_cast<uint8>(Toggle)]);
}

void ALastBreathPlayerCharacter::RequestGroundJump()
{
	bJumpInputHeld = true;
	if (!GetCharacterMovement()->IsMovingOnGround() || !CanJump()) { return; }
	auto* Anim = Cast<ULastBreathAnimInstance>(GetMesh()->GetAnimInstance());
	if (Anim && Anim->BeginJumpMontage(GetVelocity().Size2D())) { return; }
	ActivateGroundJump();
}

bool ALastBreathPlayerCharacter::ActivateGroundJump()
{
	const bool Activated = Controller && JumpHandle.IsValid() && GetCharacterMovement()->IsMovingOnGround() &&
		GetAbilitySystemComponent()->TryActivateAbility(JumpHandle);
	bJumpStepPending = Activated;
	return Activated;
}

void ALastBreathPlayerCharacter::ReleaseJump()
{
	bJumpInputHeld = false;
	if (bJumpStepPending) { return; }
	if (JumpHandle.IsValid()) { GetAbilitySystemComponent()->CancelAbilityHandle(JumpHandle); }
}

void ALastBreathPlayerCharacter::RequestStand(EStandRequest Request)
{
	// Character Movement resizes the capsule and updates the mesh in the same movement step.
	PendingStand = Request;
	UnCrouch();
}

void ALastBreathPlayerCharacter::ApplyLocomotionToggle(ELastBreathToggle Toggle)
{
	auto* Movement = GetCharacterMovement();
	switch (Toggle)
	{
	case ELastBreathToggle::Walk:
		bWalkSelected = bSprintSelected || !bWalkSelected;
		bSprintSelected = false;
		break;
	case ELastBreathToggle::Sprint:
		if (Movement->IsCrouching() || Movement->bWantsToCrouch)
		{
			if (!GetVelocity().IsNearlyZero())
			{
				RequestStand(EStandRequest::Sprint);
			}
			return;
		}
		bSprintSelected = !bSprintSelected;
		break;
	case ELastBreathToggle::Crouch:
		if (Movement->bWantsToCrouch)
		{
			RequestStand(EStandRequest::Stand);
		}
		else if (Movement->IsMovingOnGround())
		{
			PendingStand = EStandRequest::None;
			bSprintSelected = false;
			// A second press can cancel a stand before movement processes the first press.
			if (Movement->IsCrouching()) { Movement->bWantsToCrouch = true; }
			else { Crouch(); }
		}
		break;
	}
	UpdateSpeedLimits();
}

ELastBreathGait ALastBreathPlayerCharacter::GetRequestedGait(bool bCrouched) const
{
	const int32 First = bCrouched ? int32(ELastBreathGait::CrouchSlowWalk) : int32(ELastBreathGait::StandWalk);
	const int32 MaxBand = bCrouched ? (bWalkSelected ? 1 : 3) : (bSprintSelected ? 3 : (bWalkSelected ? 1 : 2));
	// Native callers may drive AddMovementInput without an Enhanced Input action.
	const int32 Band = InputBand == INDEX_NONE ? MaxBand : FMath::Min(InputBand, MaxBand);
	return static_cast<ELastBreathGait>(First + Band);
}

float ALastBreathPlayerCharacter::GetGaitSpeed(ELastBreathGait Gait) const
{
	return GaitMovement.FindChecked(Gait).Speed;
}

ELastBreathGait ALastBreathPlayerCharacter::GetGroundGait(bool bCrouched, float GroundSpeed) const
{
	auto Gait = GetRequestedGait(bCrouched);
	const auto Last = bCrouched ? ELastBreathGait::CrouchJog : ELastBreathGait::StandSprint;
	// A downshift follows the speed of the outgoing stride, including a quick stick release.
	for (int32 Band = int32(Gait) + 1; Band <= int32(Last); ++Band)
	{
		const auto Faster = static_cast<ELastBreathGait>(Band);
		if (GroundSpeed < 0.5f * (GetGaitSpeed(Gait) + GetGaitSpeed(Faster))) { break; }
		Gait = Faster;
	}
	return Gait;
}

void ALastBreathPlayerCharacter::UpdateSpeedLimits()
{
	GetCharacterMovement()->MaxWalkSpeed = GetGaitSpeed(GetRequestedGait(false));
	GetCharacterMovement()->MaxWalkSpeedCrouched = GetGaitSpeed(GetRequestedGait(true));
}

float ALastBreathPlayerCharacter::GetGroundBrakingDeceleration(bool bCrouched, float GroundSpeed) const
{
	return GaitMovement.FindChecked(GetGroundGait(bCrouched, GroundSpeed)).BrakingDeceleration;
}

void ALastBreathPlayerCharacter::MoveBlockedBy(const FHitResult& Impact)
{
	Super::MoveBlockedBy(Impact);
	const auto* Movement = GetCharacterMovement();
	if (Movement->IsMovingOnGround() && !Movement->IsWalkable(Impact))
	{
		bHitGroundObstacle = true;
	}
}

void ALastBreathPlayerCharacter::MovementUpdated(float DeltaSeconds, FVector PreviousLocation, FVector PreviousVelocity)
{
	// A tap released during anticipation still supplies one movement step of jump input.
	if (bJumpStepPending)
	{
		bJumpStepPending = false;
		if (!bJumpInputHeld) { ReleaseJump(); }
	}

	auto* Movement = GetCharacterMovement();
	// An impact can also be a successful step or wall slide. Use the resolved speed after physics.
	bGroundMovementBlocked = bHitGroundObstacle && Movement->IsMovingOnGround()
		&& !Movement->GetCurrentAcceleration().IsNearlyZero() && Movement->Velocity.SizeSquared2D() <= FMath::Square(0.5f);
	bHitGroundObstacle = false;
	if (Movement->IsMovingOnGround() && !Movement->GetCurrentAcceleration().IsNearlyZero())
	{
		Movement->BrakingDecelerationWalking = GetGroundBrakingDeceleration(Movement->IsCrouching(), Movement->Velocity.Size2D());
	}
	if (PendingStand != EStandRequest::None)
	{
		if (Movement->IsCrouching())
		{
			// The standing capsule did not fit. Consume this attempt, including any sprint request.
			Movement->bWantsToCrouch = true;
		}
		else if (PendingStand == EStandRequest::Sprint && !GetVelocity().IsNearlyZero())
		{
			bSprintSelected = true;
			UpdateSpeedLimits();
		}
		PendingStand = EStandRequest::None;
	}
	const bool bStoppedOnRelease = PreviousVelocity.SizeSquared2D() > UE_SMALL_NUMBER
		&& Movement->Velocity.SizeSquared2D() <= UE_SMALL_NUMBER && Movement->GetCurrentAcceleration().IsNearlyZero();
	if (bSprintSelected && (bGroundMovementBlocked || bStoppedOnRelease))
	{
		bSprintSelected = false;
		UpdateSpeedLimits();
	}
	UpdateStanceCamera(DeltaSeconds);
}

void ALastBreathPlayerCharacter::UpdateStanceCamera(float DeltaSeconds)
{
	const float HalfHeight = GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	if (GetCharacterMovement()->bCrouchMaintainsBaseLocation)
	{
		// Cancel the center displacement before the spring arm solves this frame's camera collision.
		CameraBoom->TargetOffset.Z += PreviousCapsuleHalfHeight - HalfHeight;
	}
	PreviousCapsuleHalfHeight = HalfHeight;
	FMath::CriticallyDampedSmoothing(CameraBoom->TargetOffset.Z, StanceCameraVelocity, RestingCameraOffsetZ,
		0.0, DeltaSeconds, StanceCameraSmoothingTime);
}

void ALastBreathPlayerCharacter::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);
	UEnhancedInputComponent* Input = CastChecked<UEnhancedInputComponent>(PlayerInputComponent);
	const APlayerController* PC = CastChecked<APlayerController>(GetController());
	if (!ensure(PlayerMapping && MoveAction && MouseLookAction && LookAction && WalkAction && SprintAction && CrouchAction && JumpAction))
	{
		return;
	}

	RemovePlayerMapping();
	if (UEnhancedInputLocalPlayerSubsystem* Subsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(PC->GetLocalPlayer()))
	{
		Subsystem->AddMappingContext(PlayerMapping, 0);
		MappedSubsystem = Subsystem;
	}
	Input->BindAction(MoveAction, ETriggerEvent::Triggered, this, &ThisClass::Move);
	Input->BindAction(MoveAction, ETriggerEvent::Completed, this, &ThisClass::EndMove);
	Input->BindAction(MoveAction, ETriggerEvent::Canceled, this, &ThisClass::EndMove);
	Input->BindAction(MouseLookAction, ETriggerEvent::Triggered, this, &ThisClass::LookMouse);
	Input->BindAction(LookAction, ETriggerEvent::Triggered, this, &ThisClass::LookStick);
	Input->BindAction(WalkAction, ETriggerEvent::Started, this, &ThisClass::RequestLocomotionToggle, ELastBreathToggle::Walk);
	Input->BindAction(SprintAction, ETriggerEvent::Started, this, &ThisClass::RequestLocomotionToggle, ELastBreathToggle::Sprint);
	Input->BindAction(CrouchAction, ETriggerEvent::Started, this, &ThisClass::RequestLocomotionToggle, ELastBreathToggle::Crouch);
	Input->BindAction(JumpAction, ETriggerEvent::Started, this, &ThisClass::RequestGroundJump);
	Input->BindAction(JumpAction, ETriggerEvent::Completed, this, &ThisClass::ReleaseJump);
	Input->BindAction(JumpAction, ETriggerEvent::Canceled, this, &ThisClass::ReleaseJump);
}

void ALastBreathPlayerCharacter::UnPossessed()
{
	RemovePlayerMapping();
	Super::UnPossessed();
}

void ALastBreathPlayerCharacter::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	RemovePlayerMapping();
	Super::EndPlay(EndPlayReason);
}

void ALastBreathPlayerCharacter::RemovePlayerMapping()
{
	if (UEnhancedInputLocalPlayerSubsystem* Subsystem = MappedSubsystem.Get())
	{
		Subsystem->RemoveMappingContext(PlayerMapping);
	}
	MappedSubsystem.Reset();
	if (auto* Anim = Cast<ULastBreathAnimInstance>(GetMesh()->GetAnimInstance())) { Anim->CancelJumpMontage(); }
	bJumpStepPending = false;
	ReleaseJump();
	EndMove();
}

void ALastBreathPlayerCharacter::Move(const FInputActionValue& Value)
{
	const FVector2D Axis = Value.Get<FVector2D>();
	const double Amount = FMath::Min(Axis.Size(), 1.0);
	if (Amount <= UE_SMALL_NUMBER) { return; }
	// IA_Move has already applied the radial dead zone. Overlap adjacent bands at their edges.
	constexpr double Boundaries[] = {0.28, 0.57, 0.85};
	const double Hysteresis = InputBand == INDEX_NONE ? 0.0 : 0.025;
	int32 Band = 0;
	while (Band < UE_ARRAY_COUNT(Boundaries) &&
		Amount >= Boundaries[Band] + (InputBand <= Band ? Hysteresis : -Hysteresis))
	{
		++Band;
	}
	InputBand = Band;
	UpdateSpeedLimits();
	const FVector2D Direction = Axis.GetSafeNormal();
	const FRotationMatrix Heading(FRotator(0.0f, GetControlRotation().Yaw, 0.0f));
	AddMovementInput(Heading.TransformVector(FVector(Direction.Y, Direction.X, 0.f)));
}

void ALastBreathPlayerCharacter::EndMove()
{
	// Hitting a wall can stop the capsule while input is still held.
	if (InputBand != INDEX_NONE && GetCharacterMovement()->IsMovingOnGround() && GetVelocity().SizeSquared2D() <= UE_SMALL_NUMBER)
	{
		bSprintSelected = false;
	}
	InputBand = INDEX_NONE;
	UpdateSpeedLimits();
}

void ALastBreathPlayerCharacter::LookMouse(const FInputActionValue& Value)
{
	const FVector2D Delta = Value.Get<FVector2D>();
	AddControllerYawInput(Delta.X);
	AddControllerPitchInput(Delta.Y);
}

void ALastBreathPlayerCharacter::LookStick(const FInputActionValue& Value)
{
	APlayerController* PC = Cast<APlayerController>(GetController());
	if (PC && !PC->IsLookInputIgnored())
	{
		// The game viewport flips right-stick Y. Convert it back to positive-up camera pitch.
		const FVector2D Delta = Value.Get<FVector2D>() * GetWorld()->GetDeltaSeconds();
		PC->RotationInput += FRotator(-Delta.Y * StickPitchRate, Delta.X * StickYawRate, 0.f);
	}
}
