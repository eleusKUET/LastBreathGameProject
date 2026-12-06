#pragma once

#include "Engine/DataAsset.h"
#include "LastBreathLocomotionSet.generated.h"

class UPoseSearchDatabase;

UENUM(BlueprintType)
enum class ELastBreathGait : uint8
{
	StandWalk, StandFastWalk, StandRun, StandSprint,
	CrouchSlowWalk, CrouchWalk, CrouchFastWalk, CrouchJog
};

USTRUCT(BlueprintType)
struct FLastBreathGaitAnimations
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, Category = "Pose Search")
	TObjectPtr<UPoseSearchDatabase> Starts;
	UPROPERTY(EditAnywhere, Category = "Pose Search")
	TObjectPtr<UPoseSearchDatabase> Pivots;
	UPROPERTY(EditAnywhere, Category = "Pose Search")
	TObjectPtr<UPoseSearchDatabase> Loop;
	UPROPERTY(EditAnywhere, Category = "Pose Search")
	TObjectPtr<UPoseSearchDatabase> Stop;
	/** Entry clips keyed by the gait the player is leaving. */
	UPROPERTY(EditAnywhere, Category = "Pose Search")
	TMap<ELastBreathGait, TObjectPtr<UPoseSearchDatabase>> Transitions;
};

/** Idle and stance entry searches for one leading foot. */
USTRUCT(BlueprintType)
struct FLastBreathStanceDatabases
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, Category = "Stance")
	TObjectPtr<UPoseSearchDatabase> StandingIdle;
	UPROPERTY(EditAnywhere, Category = "Stance")
	TObjectPtr<UPoseSearchDatabase> CrouchedIdle;
	UPROPERTY(EditAnywhere, Category = "Stance")
	TObjectPtr<UPoseSearchDatabase> CrouchEnter;
	UPROPERTY(EditAnywhere, Category = "Stance")
	TObjectPtr<UPoseSearchDatabase> CrouchExit;
};

USTRUCT(BlueprintType)
struct FLastBreathAirDatabases
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, Category = "Jump")
	TObjectPtr<UPoseSearchDatabase> IdleTakeoff;
	UPROPERTY(EditAnywhere, Category = "Jump")
	TObjectPtr<UPoseSearchDatabase> MovingTakeoff;
	UPROPERTY(EditAnywhere, Category = "Jump")
	TObjectPtr<UPoseSearchDatabase> MovingFlight;
	UPROPERTY(EditAnywhere, Category = "Jump")
	TObjectPtr<UPoseSearchDatabase> Falling;
	UPROPERTY(EditAnywhere, Category = "Jump")
	TObjectPtr<UPoseSearchDatabase> LandStill;
	UPROPERTY(EditAnywhere, Category = "Jump")
	TObjectPtr<UPoseSearchDatabase> LandWalk;
	UPROPERTY(EditAnywhere, Category = "Jump")
	TObjectPtr<UPoseSearchDatabase> LandRun;
	UPROPERTY(EditAnywhere, Category = "Jump")
	TObjectPtr<UPoseSearchDatabase> LandSprint;
};

UCLASS(BlueprintType)
class LASTBREATH_API ULastBreathLocomotionSet : public UDataAsset
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, Category = "Locomotion")
	TMap<ELastBreathGait, FLastBreathGaitAnimations> Gaits;
	UPROPERTY(EditAnywhere, Category = "Locomotion|Stance")
	FLastBreathStanceDatabases DefaultStance;
	UPROPERTY(EditAnywhere, Category = "Locomotion|Stance")
	FLastBreathStanceDatabases RightLeadStance;
	UPROPERTY(EditAnywhere, Category = "Locomotion")
	TObjectPtr<UPoseSearchDatabase> StandingStopIdle;
	UPROPERTY(EditAnywhere, Category = "Locomotion")
	TObjectPtr<UPoseSearchDatabase> CrouchedStopIdle;
	UPROPERTY(EditAnywhere, Category = "Locomotion|Jump")
	FLastBreathAirDatabases Airborne;

	/** Source times in seconds that contain the actual change of posture. */
	UPROPERTY(EditAnywhere, Category = "Locomotion|Stance")
	FVector2D CrouchEnterWindow = FVector2D(1.65, 2.95);
	UPROPERTY(EditAnywhere, Category = "Locomotion|Stance")
	FVector2D CrouchExitWindow = FVector2D(0.14, 1.65);
	UPROPERTY(EditAnywhere, Category = "Locomotion|Stance", meta = (ClampMin = "0.1"))
	float StancePlayRate = 1.6f;
};
