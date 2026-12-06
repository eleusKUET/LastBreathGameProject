#include "Animation/LastBreathGroundPrediction.h"
#include "Animation/TrajectoryTypes.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"

void UpdateLastBreathGroundPrediction(const UCharacterMovementComponent& Movement,
	FTransformTrajectory& Trajectory, int32 PresentIndex)
{
	const ACharacter* Character = Movement.GetCharacterOwner();
	if (!Character || !Movement.IsMovingOnGround()) { return; }
	const UCapsuleComponent* Capsule = Character->GetCapsuleComponent();
	UWorld* World = Character->GetWorld();
	const ECollisionChannel Channel = Capsule->GetCollisionObjectType();
	const FCollisionQueryParams Params(SCENE_QUERY_STAT(LastBreathGroundPrediction), false, Character);
	const FCollisionResponseParams Response(Capsule->GetCollisionResponseToChannels());
	const FVector Up = FVector::UpVector;
	const double Step = Movement.MaxStepHeight;
	const auto FindFloor = [&](FVector At, double Range, FHitResult& Hit)
	{
		return World->LineTraceSingleByChannel(Hit, At + Up * Range, At - Up * Range, Channel, Params, Response)
			&& Movement.IsWalkable(Hit);
	};

	auto& Samples = Trajectory.Samples;
	const FVector Origin = Samples[PresentIndex].Position;
	if (Origin.Equals(Samples.Last().Position, 0.1) && Movement.GetCurrentAcceleration().IsNearlyZero())
	{
		return;
	}
	FHitResult Floor;
	if (!FindFloor(Origin, Step + 4.0, Floor)) { return; }
	const double MeshAboveFloor = Origin.Z - Floor.ImpactPoint.Z;
	const FVector Support(Origin.X, Origin.Y, Floor.ImpactPoint.Z);

	const double Radius = Capsule->GetScaledCapsuleRadius();
	const double Height = Capsule->GetScaledCapsuleHalfHeight();
	// Keep head clearance and body width while allowing the same low steps as Character Movement.
	const double Lift = FMath::Min(Step, 2.0 * (Height - Radius));
	const FCollisionShape Shape = FCollisionShape::MakeCapsule(Radius - 1.0, Height - Lift * 0.5 - 1.0);
	const FVector CenterOffset = Up * (Height + Lift * 0.5);
	const auto Sweep = [&](FVector From, FVector To, FHitResult& Hit)
	{
		return World->SweepSingleByChannel(Hit, From + CenterOffset, To + CenterOffset, FQuat::Identity,
			Channel, Shape, Params, Response) && !Movement.IsWalkable(Hit);
	};
	FVector LastRaw = Origin;
	FVector Ground = Support;
	FQuat Facing = Samples[PresentIndex].Facing;
	const FQuat MeshRotation = Character->GetMesh()->GetRelativeTransform().GetRotation();
	for (int32 Index = PresentIndex + 1; Index < Samples.Num(); ++Index)
	{
		auto& Sample = Samples[Index];
		FVector Delta = Sample.Position - LastRaw;
		LastRaw = Sample.Position;
		Delta.Z = 0.0;
		FVector Target = Ground + Delta;
		const double Range = Step + Delta.Size2D() + 3.0;
		FHitResult NextFloor;
		const bool bHasFloor = FindFloor(Target, Range, NextFloor);
		// A tread above MaxStepHeight is a barrier. A continuous walkable incline
		// may legitimately rise farther over a long prediction segment.
		const double PlaneRise = bHasFloor ? -FVector::DotProduct(NextFloor.ImpactNormal, Delta) /
			FMath::Max(NextFloor.ImpactNormal.Z, UE_SMALL_NUMBER) : 0.0;
		const bool bReachable = bHasFloor && NextFloor.ImpactPoint.Z - Ground.Z <= FMath::Max(Step, PlaneRise + 2.0);
		if (bReachable) { Target.Z = NextFloor.ImpactPoint.Z; }
		FHitResult Hit;
		if (Sweep(Ground, Target, Hit))
		{
			const FVector Contact = FMath::Lerp(Ground, Target, FMath::Max(0.f, Hit.Time - 0.001f));
			const FVector Slide = FVector::VectorPlaneProject(Target - Contact, Hit.Normal.GetSafeNormal2D());
			Target = Contact + Slide;
			FHitResult Second;
			if (!Slide.IsNearlyZero() && Sweep(Contact, Target, Second))
			{
				Target = FMath::Lerp(Contact, Target, FMath::Max(0.f, Second.Time - 0.001f));
			}
			if (FindFloor(Target, Range, NextFloor)) { Target.Z = NextFloor.ImpactPoint.Z; }
			else { Target = Ground; }
		}
		else if (!bReachable) { Target = Ground; }
		const FVector Direction = (Target - Ground).GetSafeNormal2D();
		if (!Direction.IsNearlyZero())
		{
			Facing = Direction.ToOrientationQuat() * MeshRotation;
		}
		Sample.Facing = Facing;
		Sample.Position = Target + Up * MeshAboveFloor;
		Ground = Target;
	}
}
