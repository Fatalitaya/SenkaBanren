#include "FullBodyRigProfile.h"

#include "Animation/MorphTarget.h"
#include "Engine/SkeletalMesh.h"
#include "Rendering/SkeletalMeshRenderData.h"

FName FFullBodyLimb::Goal() const { return FName(*(TEXT("ik_") + End.ToString())); }
FName FFullBodyLimb::Pole() const { return FName(*(TEXT("pole_") + Lower.ToString())); }
FName FFullBodyLimb::Switch() const { return FName(*(TEXT("use_ik_") + End.ToString())); }

FColor FFullBodyMaterial::Encode() const
{
	return FLinearColor(Hardness, Spread, DepthMm / 50.f, 1).ToFColor(false);
}

FString UFullBodyRigProfile::AssetPath(FName Id)
{
	return FString::Printf(TEXT("/Game/SenkaBanren/Demo/Rig/%s/RP_%s.RP_%s"), *Id.ToString(), *Id.ToString(), *Id.ToString());
}

UFullBodyRigProfile* UFullBodyRigProfile::FindForMesh(const USkeletalMesh* Asset)
{
	if (!Asset) return nullptr;
	FString Id = Asset->GetName();
	Id.RemoveFromStart(TEXT("SK_"));
	if (Id != TEXT("Sphene") && Id != TEXT("Yshtola")) return nullptr;
	UFullBodyRigProfile* Profile = LoadObject<UFullBodyRigProfile>(nullptr, *AssetPath(FName(*Id)));
	return Profile && Profile->Mesh.ToSoftObjectPath() == FSoftObjectPath(Asset) ? Profile : nullptr;
}

const FFullBodyJoint* UFullBodyRigProfile::Joint(FName Id) const
{
	return Joints.FindByPredicate([Id](const FFullBodyJoint& J) { return J.Id == Id; });
}

const FFullBodyLimb* UFullBodyRigProfile::Limb(EFullBodyPart Part) const
{
	return Limbs.FindByPredicate([Part](const FFullBodyLimb& L) { return L.Part == Part; });
}

bool UFullBodyRigProfile::Validate(const USkeletalMesh* Asset, FString& Error) const
{
	if (!Asset || Mesh.ToSoftObjectPath() != FSoftObjectPath(Asset))
	{
		Error = TEXT("网格与绑定配置不匹配，请选整合角色。");
		return false;
	}
	const FReferenceSkeleton& Skel = Asset->GetRefSkeleton();
	for (const FFullBodyJoint& J : Joints)
	{
		if (J.Index < 0 || J.Parent < 0 || Skel.FindBoneIndex(J.Bone) != J.Index || Skel.GetParentIndex(J.Index) != J.Parent ||
			!Skel.GetRefBonePose()[J.Index].Equals(J.RestLocal, 0.001))
		{
			Error = FString::Printf(TEXT("缺少骨骼或静息姿势已变更 · %s"), *J.Bone.ToString());
			return false;
		}
	}
	for (const FFullBodyHelper& H : Helpers)
	{
		if (Skel.FindBoneIndex(H.Bone) == INDEX_NONE || !Joint(H.Parent) || !Joint(H.Child))
		{
			Error = FString::Printf(TEXT("缺少辅助骨映射 · %s"), *H.Bone.ToString());
			return false;
		}
	}
	for (const FFullBodyLimb& L : Limbs)
	{
		if (!Joint(L.Upper) || !Joint(L.Lower) || !Joint(L.End) || L.Length <= UE_SMALL_NUMBER ||
			L.PoleDirection.IsNearlyZero() || L.MaxFlexion <= 0 || L.MaxFlexion >= 180)
		{
			Error = FString::Printf(TEXT("肢链不完整 · %s"), *L.End.ToString());
			return false;
		}
	}
	for (const FFullBodySkirtLink& Link : Skirt)
	{
		if (Skel.FindBoneIndex(Link.Bone) == INDEX_NONE || !Limb(Link.Leg) || Link.Segment < 0 || Link.Segment > 2)
		{
			Error = FString::Printf(TEXT("衣摆骨链错误 · %s"), *Link.Bone.ToString());
			return false;
		}
	}
	if (Limbs.Num() != 4 || !Limb(EFullBodyPart::LeftLeg) || !Limb(EFullBodyPart::RightLeg) ||
		!Limb(EFullBodyPart::LeftArm) || !Limb(EFullBodyPart::RightArm) ||
		!Joint(TEXT("pelvis")) || !Joint(TEXT("spine_03")) || Helpers.Num() < 8 || Zones.IsEmpty() ||
		Zones.ContainsByPredicate([](EFullBodyZone Z) { return Z >= EFullBodyZone::Count; }))
	{
		Error = TEXT("绑定数据不完整，请重新生成配置。");
		return false;
	}
	for (const auto& Pair : Morphs)
	{
		if (Pair.Value.Deltas.Num() != Pair.Value.Indices.Num() ||
			Pair.Value.Indices.ContainsByPredicate([this](int32 I) { return !Zones.IsValidIndex(I); }))
		{
			Error = FString::Printf(TEXT("CPU 形态键索引错误 · %s"), *Pair.Key.ToString());
			return false;
		}
	}
	for (const FFullBodyCorrective& C : Correctives)
	{
		if (!Joint(C.Joint) || C.Indices.Num() != C.Radial.Num() || C.Indices.Num() != C.Slide.Num() ||
			C.Indices.ContainsByPredicate([this](int32 I) { return !Zones.IsValidIndex(I); }))
		{
			Error = FString::Printf(TEXT("修形数据无效 · %s"), *C.Joint.ToString());
			return false;
		}
	}
	for (const FName Key : {FName("Knee_l"), FName("Knee_r"), FName("Elbow_l"), FName("Elbow_r")})
	{
		const FFullBodyMorph* Morph = Morphs.Find(Key);
		if (!Morph || Morph->Indices.IsEmpty())
		{
			Error = FString::Printf(TEXT("缺少 CPU 形态键 · %s"), *Key.ToString());
			return false;
		}
	}
	Error.Reset();
	return true;
}

namespace FullBodyRig
{
	bool Left(EFullBodyPart Part)
	{
		return Part == EFullBodyPart::LeftArm || Part == EFullBodyPart::LeftHand || Part == EFullBodyPart::LeftLeg;
	}

	bool Hand(EFullBodyPart Part)
	{
		return Part == EFullBodyPart::LeftHand || Part == EFullBodyPart::RightHand;
	}

	EFullBodyPart MirrorPart(EFullBodyPart Part)
	{
		if (Part < EFullBodyPart::LeftArm) return Part;
		return EFullBodyPart(int32(Part) + (Left(Part) ? 1 : -1));
	}

	FName MirrorName(FName Name)
	{
		FString S = Name.ToString();
		if (S.EndsWith(TEXT("_l"))) return FName(*(S.LeftChop(2) + TEXT("_r")));
		if (S.EndsWith(TEXT("_r"))) return FName(*(S.LeftChop(2) + TEXT("_l")));
		return Name;
	}

	FName FK(FName Bone)
	{
		return FName(*(TEXT("fk_") + Bone.ToString()));
	}

	FName Grip(bool bLeft, FName Finger)
	{
		const FString S = Finger.IsNone() ? TEXT("grip") : Finger.ToString();
		return FName(*(S + (bLeft ? TEXT("_l") : TEXT("_r"))));
	}

	const TArray<FName>& Fingers()
	{
		static const TArray<FName> Names{ TEXT("thumb"), TEXT("index"), TEXT("middle"), TEXT("ring"), TEXT("pinky") };
		return Names;
	}

	static FVector ProjectBend(const FVector& Axis, FVector Hint)
	{
		FVector Side = FVector::VectorPlaneProject(Hint, Axis);
		if (!Side.Normalize())
		{
			FVector Perpendicular;
			Axis.FindBestAxisVectors(Side, Perpendicular);
		}
		return Side;
	}

	FVector FLimbPose::Bend(const FVector& Fallback) const
	{
		const FVector Axis = (End.GetLocation() - Upper.GetLocation()).GetSafeNormal();
		FVector Side = FVector::VectorPlaneProject(Lower.GetLocation() - Upper.GetLocation(), Axis);
		return Side.Normalize(1.e-6) ? Side : ProjectBend(Axis, Fallback);
	}

	double FLimbPose::Length() const
	{
		return FVector::Distance(Upper.GetLocation(), Lower.GetLocation()) + FVector::Distance(Lower.GetLocation(), End.GetLocation());
	}

	FReach Solve(FLimbPose& Pose, const FTransform& Target, const FVector& Pole, const FVector& PreviousBend, double MaxFlexion)
	{
		FReach Result;
		const FVector A = Pose.Upper.GetLocation();
		const FVector AB = Pose.Lower.GetLocation() - A;
		const FVector BC = Pose.End.GetLocation() - Pose.Lower.GetLocation();
		const FVector Goal = Target.GetLocation() - A;
		const double U = AB.Size(), L = BC.Size();
		if (U < UE_KINDA_SMALL_NUMBER || L < UE_KINDA_SMALL_NUMBER)
		{
			Result.ErrorMm = FVector::Dist(Pose.End.GetLocation(), Target.GetLocation()) * 10.;
			Result.bPoleSingular = true;
			return Result;
		}

		const FVector Axis = Goal.GetSafeNormal(UE_SMALL_NUMBER, (AB + BC).GetSafeNormal(UE_SMALL_NUMBER, AB / U));
		const double Minimum = FMath::Sqrt(FMath::Max(1.e-8, U*U + L*L + 2*U*L * FMath::Cos(FMath::DegreesToRadians(MaxFlexion))));
		const double Distance = FMath::Clamp(Goal.Size(), Minimum, U + L);
		const double Along = (U*U - L*L + Distance*Distance) / (2 * Distance);
		const double Across = FMath::Sqrt(FMath::Max(0., U*U - Along*Along));
		const FVector PoleAxis = FVector::VectorPlaneProject(Pole - A, Axis);
		Result.bPoleSingular = PoleAxis.SizeSquared() < FMath::Square((U + L) * 0.001);
		Result.Bend = ProjectBend(Axis, Result.bPoleSingular ? PreviousBend : PoleAxis);
		const FVector NewAB = Along * Axis + Across * Result.Bend;
		const FVector NewBC = Distance * Axis - NewAB;

		// Swing the original segment frames onto the new directions, retaining their axial spin.
		// In particular an exact match never reconstructs a roll from an arbitrary world up axis.
		auto Swing = [&Result](FVector Old, FVector New)
		{
			Old.Normalize();
			New.Normalize();
			if (Old.Dot(New) < -0.9999999)
			{
				const FQuat Flip(ProjectBend(Old, Result.Bend), UE_DOUBLE_PI);
				return FQuat::FindBetweenNormals(-Old, New) * Flip;
			}
			return FQuat::FindBetweenNormals(Old, New);
		};
		Pose.Upper.SetRotation((Swing(AB, NewAB) * Pose.Upper.GetRotation()).GetNormalized());
		Pose.Lower.SetLocation(A + NewAB);
		Pose.Lower.SetRotation((Swing(BC, NewBC) * Pose.Lower.GetRotation()).GetNormalized());
		Pose.End.SetLocation(A + Axis * Distance);
		Pose.End.SetRotation(Target.GetRotation().GetNormalized());
		Result.ErrorMm = FVector::Dist(Pose.End.GetLocation(), Target.GetLocation()) * 10.;
		return Result;
	}

	FTransform HelperTransform(const FFullBodyHelper& H, const FFullBodyJoint& A, const FFullBodyJoint& B,
		const FTransform& Parent, const FTransform& Child, double ScapulaTravel)
	{
		// Blend relative to each bone's own bind frame. The equipment pivots are offset from the joint.
		const FQuat P = Parent.GetRotation() * A.RestGlobal.GetRotation().Inverse();
		const FQuat C = Child.GetRotation() * B.RestGlobal.GetRotation().Inverse();
		const FQuat Follow = FQuat::Slerp(P, C, double(H.Follow));
		FVector Position = Child.GetLocation() + Follow.RotateVector(H.Rest.GetLocation() - B.RestGlobal.GetLocation());
		if (H.Bone.ToString().StartsWith(TEXT("shoulder_half")))
		{
			const FVector RestArm(Left(B.Part) ? 1 : -1, 0, -1);
			const FVector Arm = (P.Inverse() * C).RotateVector(RestArm.GetSafeNormal());
			const double Raise = FMath::SmoothStep(-0.42, 0.85, Arm.Z);
			const double Forward = FMath::SmoothStep(0.15, 0.95, Arm.Y);
			Position += P.RotateVector(FVector(-RestArm.X * Raise * 0.25, Forward * 0.65, Raise) * ScapulaTravel);
		}
		return FTransform((Follow * H.Rest.GetRotation()).GetNormalized(), Position, Child.GetScale3D());
	}
}
