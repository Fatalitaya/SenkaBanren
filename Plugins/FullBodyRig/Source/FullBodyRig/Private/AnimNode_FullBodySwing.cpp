#include "AnimNode_FullBodySwing.h"

#include "Animation/AnimInstanceProxy.h"

void FAnimNode_FullBodySwing::InitializeBoneReferences(const FBoneContainer& RequiredBones)
{
	if (!MotionRoot.BoneName.IsNone())
	{
		InitializeAndValidateBoneRef(MotionRoot, RequiredBones);
	}
	for (FFullBodySwingBone& Entry : Bones)
	{
		InitializeAndValidateBoneRef(Entry.Bone, RequiredBones);
	}
	for (FFullBodySwingCapsule& Capsule : Colliders)
	{
		InitializeAndValidateBoneRef(Capsule.Start, RequiredBones);
		InitializeAndValidateBoneRef(Capsule.End, RequiredBones);
	}
	for (FFullBodyFloorSample& Sample : FloorSamples)
	{
		for (FFullBodyFloorInfluence& Influence : Sample.Influences)
		{
			InitializeAndValidateBoneRef(Influence.Bone, RequiredBones);
		}
	}
	ResetDynamics(ETeleportType::ResetPhysics);
}

void FAnimNode_FullBodySwing::ResetDynamics(ETeleportType InTeleportType)
{
	Particles.Init(FParticle(), Bones.Num());
	PendingTime = 0.f;
}

bool FAnimNode_FullBodySwing::IsValidToEvaluate(const USkeleton* Skeleton, const FBoneContainer& RequiredBones)
{
	return !Bones.IsEmpty() && Bones.Num() == Particles.Num();
}

void FAnimNode_FullBodySwing::UpdateInternal(const FAnimationUpdateContext& Context)
{
	PendingTime += Context.GetDeltaTime();
}

void FAnimNode_FullBodySwing::EvaluateSkeletalControl_AnyThread(FComponentSpacePoseContext& Output,
	TArray<FBoneTransform>& OutBoneTransforms)
{
	const FBoneContainer& Required = Output.Pose.GetPose().GetBoneContainer();
	const FTransform& World = Output.AnimInstanceProxy->GetComponentTransform();
	// Sequencer may evaluate the pose more than once without advancing time.
	const float Dt = PendingTime;
	PendingTime = 0.f;
	const float Hz = FMath::Max(0.5f, Frequency);
	const FVector Sag = FVector::DownVector * (GravityScale * 980.f / FMath::Square(UE_TWO_PI * Hz));
	const double SwingLimit = FMath::Tan(FMath::DegreesToRadians(MaxAngle));

	// Reset the entire chain on a cut, including tips that happen to stay near the floor.
	if (MotionRoot.IsValidToEvaluate(Required))
	{
		const FVector Root = Output.Pose.GetComponentSpaceTransform(MotionRoot.GetCompactPoseIndex(Required)).GetLocation();
		if (FVector::DistSquared(Root, PreviousRoot) > FMath::Square(45.0))
		{
			ResetDynamics(ETeleportType::ResetPhysics);
		}
		PreviousRoot = Root;
	}

	for (int32 I = 0; I < Bones.Num(); ++I)
	{
		const FFullBodySwingBone& Entry = Bones[I];
		if (!Entry.Bone.IsValidToEvaluate(Required))
		{
			continue;
		}
		const FCompactPoseBoneIndex Index = Entry.Bone.GetCompactPoseIndex(Required);
		FTransform Pivot = Output.Pose.GetComponentSpaceTransform(Index);
		const FVector Arm = Pivot.TransformVector(Entry.LocalTip);
		const FVector Tip = Pivot.GetLocation() + Arm;
		const FVector Target = World.TransformPosition(Tip);
		FParticle& P = Particles[I];

		// A cut or a loop from prone to standing is a pose change, not an impulse.
		if (!P.bInitialized || Dt > 0.125f || FVector::DistSquared(Target, P.Target) > FMath::Square(60.0)
			|| (Dt <= UE_SMALL_NUMBER && !Target.Equals(P.Target, 0.01)))
		{
			P = FParticle();
			P.bInitialized = true;
			P.Target = Target;
		}
		else if (Dt > UE_SMALL_NUMBER)
		{
			// Integrate in a frame moving with the animated tip. Carry world velocity
			// across frames so changes in speed and direction excite the spring.
			const FVector Speed = (Target - P.Target) / Dt;
			P.Velocity -= Speed;
			const int32 Steps = FMath::Max(1, FMath::CeilToInt(Dt * 120.f));
			for (int32 Step = 0; Step < Steps; ++Step)
			{
				FMath::SpringDamper(P.Offset, P.Velocity, Sag, -0.12 * Speed, Dt / Steps, Hz, DampingRatio);
			}
			P.Velocity += Speed;
			P.Target = Target;
		}

		FVector Offset = World.InverseTransformVector(P.Offset) * Inertia;
		for (const FFullBodySwingCapsule& Capsule : Colliders)
		{
			if (Capsule.Start.IsValidToEvaluate(Required) && Capsule.End.IsValidToEvaluate(Required))
			{
				const FVector A = Output.Pose.GetComponentSpaceTransform(Capsule.Start.GetCompactPoseIndex(Required)).GetLocation();
				const FVector B = Output.Pose.GetComponentSpaceTransform(Capsule.End.GetCompactPoseIndex(Required)).GetLocation();
				const FVector ToTip = Tip - FMath::ClosestPointOnSegment(Tip, A, B);
				const FVector Normal = ToTip.GetSafeNormal();
				// Stay on the original side of the limb even during a fast kick.
				Offset += Normal * FMath::Max(0.0, Capsule.Radius - ToTip.Size() - FVector::DotProduct(Offset, Normal));
			}
		}
		if (FloorClearance >= 0.f && FloorSamples.IsEmpty())
		{
			Offset.Z = FMath::Max(Offset.Z, FloorClearance - Tip.Z);
		}

		// Only swing about the animated pivot. Keep the authored twist, length and scale.
		const FVector Side = FVector::VectorPlaneProject(Offset, Arm.GetSafeNormal()).GetClampedToMaxSize(Arm.Size() * SwingLimit);
		Pivot.SetRotation(FQuat::FindBetweenVectors(Arm, Arm + Side) * Pivot.GetRotation());
		OutBoneTransforms.Emplace(Index, Pivot);
	}
	OutBoneTransforms.Sort(FCompareBoneTransformIndex());
	if (!FloorSamples.IsEmpty() && (FloorClearance >= 0.f || !Colliders.IsEmpty()))
	{
		SolveContacts(Output, OutBoneTransforms);
	}
}

void FAnimNode_FullBodySwing::SolveContacts(FComponentSpacePoseContext& Output, TArray<FBoneTransform>& Transforms) const
{
	const FBoneContainer& Required = Output.Pose.GetPose().GetBoneContainer();
	const double Limit = FMath::DegreesToRadians(MaxAngle);
	struct FCapsule
	{
		FVector A, B;
		double Radius;
	};
	struct FInfluence
	{
		FBoneTransform* Pivot;
		FVector Lever;
		FVector Gradient;
	};
	TArray<FCapsule, TInlineAllocator<8>> Volumes;
	for (const auto& C : Colliders)
	{
		if (!C.Start.IsValidToEvaluate(Required) || !C.End.IsValidToEvaluate(Required) || C.Radius <= 0) continue;
		Volumes.Add({Output.Pose.GetComponentSpaceTransform(C.Start.GetCompactPoseIndex(Required)).GetLocation(),
			Output.Pose.GetComponentSpaceTransform(C.End.GetCompactPoseIndex(Required)).GetLocation(), C.Radius});
	}

	TArray<FInfluence, TInlineAllocator<8>> Movable;
	// A blended hem vertex can enter the boot while all three chain tips are clear.
	// Solve its actual position with the angular Jacobian of the influencing pivots.
	for (int32 Pass = 0; Pass < 4; ++Pass)
	{
		bool bMoved = false;
		for (const FFullBodyFloorSample& Sample : FloorSamples)
		{
			Movable.Reset();
			FVector Point = FVector::ZeroVector;
			for (const FFullBodyFloorInfluence& Influence : Sample.Influences)
			{
				if (!Influence.Bone.IsValidToEvaluate(Required))
				{
					Movable.Reset();
					break;
				}
				const FCompactPoseBoneIndex Index = Influence.Bone.GetCompactPoseIndex(Required);
				FBoneTransform* Pivot = Transforms.FindByPredicate([Index](const FBoneTransform& T){ return T.BoneIndex == Index; });
				const FTransform& T = Pivot ? Pivot->Transform : Output.Pose.GetComponentSpaceTransform(Index);
				const FVector Lever = T.TransformVector(Influence.LocalPoint) * Influence.Weight;
				Point += T.GetLocation()*Influence.Weight + Lever;
				if (Pivot) Movable.Add({Pivot,Lever,FVector::ZeroVector});
			}
			if (Movable.IsEmpty()) continue;
			FVector Normal = FVector::ZeroVector;
			double Depth = .01;
			for (const FCapsule& C : Volumes)
			{
				const FVector Delta = Point - FMath::ClosestPointOnSegment(Point,C.A,C.B);
				const double Sq = Delta.SizeSquared();
				if (Sq >= C.Radius*C.Radius || Sq <= UE_SMALL_NUMBER) continue;
				const double Distance = FMath::Sqrt(Sq);
				if (C.Radius-Distance > Depth)
				{
					Normal = Delta / Distance;
					Depth = C.Radius-Distance;
				}
			}
			// Give the floor priority on the last iteration, without pinning points above it.
			const double Below = FloorClearance - Point.Z;
			if (FloorClearance >= 0 && Below > .01 && (Pass == 3 || Below >= Depth))
			{
				Normal = FVector::UpVector;
				Depth = Below;
			}
			if (Normal.IsZero()) continue;
			double Leverage = 0.;
			for (auto& Entry : Movable)
			{
				Entry.Gradient = Entry.Lever.Cross(Normal);
				Leverage += Entry.Gradient.SizeSquared();
			}
			if (Leverage < 1.e-4) continue;
			for (auto& Entry : Movable)
			{
				const FQuat Base = Output.Pose.GetComponentSpaceTransform(Entry.Pivot->BoneIndex).GetRotation();
				const FQuat Swing = Entry.Pivot->Transform.GetRotation() * Base.Inverse();
				const FVector Change = (Entry.Gradient * (Depth/Leverage)).GetClampedToMaxSize(.095);
				const FVector R = (Swing.ToRotationVector() + Change).GetClampedToMaxSize(Limit);
				Entry.Pivot->Transform.SetRotation((FQuat::MakeFromRotationVector(R) * Base).GetNormalized());
			}
			bMoved = true;
		}
		if (!bMoved) break;
	}
}
