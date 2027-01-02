#include "FullBodyRigProfile.h"

#if WITH_EDITOR
#include "Animation/MorphTarget.h"
#include "Engine/SkeletalMesh.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "Rendering/SkinWeightVertexBuffer.h"

namespace FullBodyRig
{
	static EFullBodyZone Classify(const FString& Name)
	{
		using Z = EFullBodyZone;
		if (Name.StartsWith(TEXT("j_sk_"))) return Z::Skirt;
		if (Name.StartsWith(TEXT("n_sippo"))) return Z::Tail;
		if (Name.StartsWith(TEXT("j_ex_h")) || Name.StartsWith(TEXT("j_kami")) ||
			Name.StartsWith(TEXT("j_ex_met")) || Name.StartsWith(TEXT("j_mimi"))) return Z::Hair;
		const bool L = Name.EndsWith(TEXT("_l"));
		if (Name.Contains(TEXT("sode"))) return L ? Z::SleeveL : Z::SleeveR;
		if (Name.StartsWith(TEXT("j_ex_top"))) return Z::Cape;
		if (Name.StartsWith(TEXT("upperarm")) || Name.StartsWith(TEXT("shoulder"))) return L ? Z::UpperArmL : Z::UpperArmR;
		if (Name.StartsWith(TEXT("lowerarm")) || Name.StartsWith(TEXT("elbow"))) return L ? Z::ForearmL : Z::ForearmR;
		if (Name.StartsWith(TEXT("hand")) || Name.StartsWith(TEXT("wrist"))) return L ? Z::PalmL : Z::PalmR;
		if (Name.StartsWith(TEXT("thumb"))) return L ? Z::ThumbL : Z::ThumbR;
		for (FName F : Fingers())
		{
			if (Name.StartsWith(F.ToString())) return L ? Z::FingersL : Z::FingersR;
		}
		if (Name.StartsWith(TEXT("thigh"))) return L ? Z::ThighL : Z::ThighR;
		if (Name.StartsWith(TEXT("calf")) || Name.StartsWith(TEXT("knee"))) return L ? Z::CalfL : Z::CalfR;
		if (Name.StartsWith(TEXT("foot")) || Name.StartsWith(TEXT("ball"))) return L ? Z::BootL : Z::BootR;
		if (Name.StartsWith(TEXT("head")) || Name.StartsWith(TEXT("j_f_"))) return Z::Head;
		if (Name.StartsWith(TEXT("spine")) || Name.StartsWith(TEXT("clavicle")) || Name.StartsWith(TEXT("pelvis")) ||
			Name.StartsWith(TEXT("neck")) || Name.StartsWith(TEXT("j_mune")) || Name.StartsWith(TEXT("n_hara"))) return Z::Trunk;
		return Z::Other;
	}

	static FFullBodyMaterial Material(EFullBodyZone Zone, bool bSphene)
	{
		using Z = EFullBodyZone;
		switch (Zone)
		{
		case Z::BootL: case Z::BootR: return {0.92f, 0.3f, 0.6f};
		case Z::Skirt: return {0.06f, 0.72f, bSphene ? 5.f : 9.f};
		case Z::SleeveL: case Z::SleeveR: case Z::Cape: return {0.12f, 0.7f, bSphene ? 7.f : 5.f};
		case Z::PalmL: case Z::PalmR: return {0.35f, 0.42f, 2.5f};
		case Z::FingersL: case Z::FingersR: case Z::ThumbL: case Z::ThumbR: return {0.28f, 0.32f, 1.7f};
		case Z::Hair: case Z::Tail: return {0.24f, 0.55f, 4.f};
		case Z::Head: case Z::Other: return {0.95f, 0.15f, 0.5f};
		default: return {0.18f, 0.52f, bSphene ? 5.f : 4.5f};
		}
	}
}

bool UFullBodyRigProfile::Calibrate(USkeletalMesh* Asset, FName Id, FString& Error)
{
	using namespace FullBodyRig;
	using Part = EFullBodyPart;
	const FSkeletalMeshRenderData* Data = Asset ? Asset->GetResourceForRendering() : nullptr;
	if (!Data || Data->LODRenderData.IsEmpty())
	{
		Error = TEXT("找不到 LOD 0。");
		return false;
	}
	Mesh = Asset;
	Character = Id;
	const bool bSphene = Id == TEXT("Sphene");
	ScapulaTravelCm = bSphene ? 1.25f : 1.1f;
	ElbowFullDegrees = bSphene ? 123.f : 118.f;
	KneeFullDegrees = bSphene ? 128.f : 132.f;
	Joints.Reset();
	Limbs.Reset();
	Helpers.Reset();
	Skirt.Reset();
	SkirtFollow = bSphene ? .73f : 1.f;
	DrapeStrength = bSphene ? 0.f : 1.f;
	Materials.Reset();
	Morphs.Reset();
	Correctives.Reset();
	const FReferenceSkeleton& Skel = Asset->GetRefSkeleton();
	const auto& Rest = Skel.GetRefBonePose();
	TArray<FTransform> Global;
	Skel.GetBoneAbsoluteTransforms(Global);
	auto AddJoint = [&](FName Bone, Part Group)
	{
		const int32 I = Skel.FindBoneIndex(Bone);
		if (I == INDEX_NONE)
		{
			Error = FString::Printf(TEXT("骨骼缺失 · %s"), *Bone.ToString());
			return false;
		}
		Joints.Add({Bone, Bone, Group, I, Skel.GetParentIndex(I), Rest[I], Global[I]});
		return true;
	};
	for (const TCHAR* Name : {TEXT("pelvis"), TEXT("spine_01"), TEXT("spine_02"), TEXT("spine_03"), TEXT("spine_04"), TEXT("spine_05")})
		if (!AddJoint(Name, Part::Body)) return false;
	for (const TCHAR* Name : {TEXT("neck_01"), TEXT("neck_02"), TEXT("head")})
		if (!AddJoint(Name, Part::Head)) return false;

	for (bool LeftSide : {true, false})
	{
		const double Sign = LeftSide ? 1. : -1.;
		const FString Suffix = LeftSide ? TEXT("_l") : TEXT("_r");
		auto Side = [&Suffix](const TCHAR* Name) { return FName(*(FString(Name) + Suffix)); };
		for (bool Arm : {true, false})
		{
			FFullBodyLimb& L = Limbs.AddDefaulted_GetRef();
			L.Part = Arm ? (LeftSide ? Part::LeftArm : Part::RightArm) : (LeftSide ? Part::LeftLeg : Part::RightLeg);
			L.Upper = Side(Arm ? TEXT("upperarm") : TEXT("thigh"));
			L.Lower = Side(Arm ? TEXT("lowerarm") : TEXT("calf"));
			L.End = Side(Arm ? TEXT("hand") : TEXT("foot"));
			if (Arm && !AddJoint(Side(TEXT("clavicle")), L.Part)) return false;
			if (!AddJoint(L.Upper, L.Part) || !AddJoint(L.Lower, L.Part) || !AddJoint(L.End, L.Part)) return false;
			if (!Arm && !AddJoint(Side(TEXT("ball")), L.Part)) return false;
			FLimbPose Bind{Joint(L.Upper)->RestGlobal, Joint(L.Lower)->RestGlobal, Joint(L.End)->RestGlobal};
			L.Length = Bind.Length();
			L.PoleDirection = Bind.Bend(Arm ? -FVector::RightVector : FVector::RightVector);
			L.MaxFlexion = Arm ? 164.f : 167.f;
			L.FoldLimitMm = Arm ? (bSphene ? 32.f : 31.f) : (bSphene ? 48.f : 65.f);
			L.FoldSpread = Arm ? .13f : (bSphene ? .22f : .18f);
		}
		auto Helper = [&](const TCHAR* Name, const TCHAR* Parent, const TCHAR* Child, float Follow)
		{
			const int32 I = Skel.FindBoneIndex(Side(Name));
			if (I != INDEX_NONE) Helpers.Add({Side(Name), Side(Parent), Side(Child), Global[I], Follow});
		};
		Helper(TEXT("shoulder_half"), TEXT("clavicle"), TEXT("upperarm"), bSphene ? .48f : .54f);
		Helper(TEXT("elbow_half"), TEXT("upperarm"), TEXT("lowerarm"), .5f);
		Helper(TEXT("wrist_half"), TEXT("lowerarm"), TEXT("hand"), .5f);
		Helper(TEXT("knee_half"), TEXT("thigh"), TEXT("calf"), .5f);
		Helper(TEXT("n_hijisoubi"), TEXT("upperarm"), TEXT("lowerarm"), .5f);
		Helper(TEXT("n_hizasoubi"), TEXT("thigh"), TEXT("calf"), .5f);

		for (int32 Panel = 0; Panel < 3; ++Panel)
		for (int32 Link = 0; Link < (bSphene ? 1 : 3); ++Link)
		{
			const FName Name(*FString::Printf(TEXT("j_sk_%c_%c%s"), TEXT("fsb")[Panel], TEXT("abc")[Link], *Suffix));
			const int32 Index = Skel.FindBoneIndex(Name);
			if (Index == INDEX_NONE) { Error = TEXT("缺少衣摆骨骼 · ") + Name.ToString(); return false; }
			Skirt.Add({Name,LeftSide ? Part::LeftLeg : Part::RightLeg, EFullBodyPanel(Panel),Link,Global[Index]});
		}

		// Handed flexion axes follow the bind-pose metacarpals. The thumb first opposes
		// the palm, then folds over the index and middle fingers.
		const FVector SpheneAngles[] = {{0, 39, 53}, {80,106,63}, {82,104,67}, {84,102,68}, {85,100,67}};
		const FVector YshtolaAngles[] = {{0, 39, 53}, {69,92,60}, {81,104,65}, {82,100,67}, {84,99,65}};
		const FVector* GripAngles = bSphene ? SpheneAngles : YshtolaAngles;
		for (int32 F = 0; F < Fingers().Num(); ++F)
		{
			for (int32 K = 0; K < 3; ++K)
			{
				const FName Bone(*FString::Printf(TEXT("%s_0%d%s"), *Fingers()[F].ToString(), K+1, *Suffix));
				if (!AddJoint(Bone, LeftSide ? Part::LeftHand : Part::RightHand)) return false;
				FFullBodyJoint& J = Joints.Last();
				const FQuat Bind = J.RestGlobal.GetRotation();
				FVector Rotation = FVector(0, Sign, 0) * FMath::DegreesToRadians(GripAngles[F][K]);
				if (F == 0)
				{
					if (K == 0)
					{
						const int32 Thumb = Skel.FindBoneIndex(Side(TEXT("thumb_02")));
						if (Thumb == INDEX_NONE) { Error = TEXT("缺少拇指第二节"); return false; }
						const FVector Dir = Global[Thumb].GetLocation() - J.RestGlobal.GetLocation();
						const FVector Toward = bSphene ? FVector(.16*Sign,.32,-1) : FVector(.15*Sign,.34,-1);
						Rotation = FQuat::FindBetweenVectors(Dir,Toward).ToRotationVector();
					}
					else Rotation = FVector(-Sign, 0, 0).GetSafeNormal() * FMath::DegreesToRadians(GripAngles[F][K]);
				}
				J.Closed = Bind.UnrotateVector(Rotation);
			}
		}
	}

	const FSkeletalMeshLODRenderData& LOD = Data->LODRenderData[0];
	const FSkinWeightVertexBuffer* Weights = LOD.GetSkinWeightVertexBuffer();
	const auto& Buffers = LOD.StaticVertexBuffers;
	if (!Weights || !Weights->GetNeedsCPUAccess() || !Buffers.PositionVertexBuffer.GetAllowCPUAccess() ||
		!LOD.MultiSizeIndexContainer.IsIndexBufferValid() || Buffers.StaticMeshVertexBuffer.GetNumTexCoords() < 2 ||
		Buffers.ColorVertexBuffer.GetNumVertices() != LOD.GetNumVertices())
	{
		Error = TEXT("需要 LOD 0 的 CPU 权重、位置、顶点色和双 UV。");
		return false;
	}
	TArray<uint32> Triangles;
	LOD.MultiSizeIndexContainer.GetIndexBuffer(Triangles);
	LayoutCRC = FCrc::MemCrc32(Triangles.GetData(), Triangles.Num() * sizeof(uint32));
	Zones.Init(EFullBodyZone::Other, LOD.GetNumVertices());
	VertexColors.SetNum(LOD.GetNumVertices());
	for (int32 I = 0; I < int32(EFullBodyZone::Count); ++I)
		Materials.Add(EFullBodyZone(I), Material(EFullBodyZone(I), bSphene));
	TArray<EFullBodyZone> BoneZones;
	for (int32 I = 0; I < Skel.GetNum(); ++I)
		BoneZones.Add(Classify(Skel.GetBoneName(I).ToString()));

	for (const TObjectPtr<UMorphTarget>& Morph : Asset->GetMorphTargets())
	{
		if (!Morph) continue;
		FFullBodyMorph& Sparse = Morphs.Add(Morph->GetFName());
		for (auto It = Morph->GetDeltaIteratorForLOD(0); !It.AtEnd(); ++It)
		{
			if (It->PositionDelta.IsNearlyZero(1.e-7f)) continue;
			Sparse.Indices.Add(It->SourceIdx);
			Sparse.Deltas.Add(It->PositionDelta);
		}
	}

	// Anchor each response in the skin weights of this mesh. A signed driver in the
	// parent bind frame separates swing, twist and forward reach at evaluation time.
	struct FRegion
	{
		int32 A, B;
		double Radius, Amplitude;
		FVector Slide;
	};
	TArray<FRegion> Regions;
	auto Region = [&](FName JointId, FName Next, double Radius, double Amount, FVector Slide, float Start, float Full)
	{
		const FFullBodyJoint& J = *Joint(JointId);
		FFullBodyCorrective& C = Correctives.AddDefaulted_GetRef();
		C.Joint = JointId;
		C.StartDegrees = Start;
		C.FullDegrees = Full;
		C.Axis = (Joint(Next)->RestGlobal.GetLocation() - J.RestGlobal.GetLocation()).GetSafeNormal();
		Regions.Add({J.Parent, J.Index, Radius * (bSphene ? 1. : .96), Amount, Slide});
	};
	for (const FFullBodyLimb& L : Limbs)
	{
		const bool bLeft = Left(L.Part);
		const double S = bLeft ? 1. : -1.;
		if (L.IsArm())
		{
			Region(L.Upper, L.Lower, 13., bSphene ? .52 : .47, FVector(-S*.14, .45, .46), 18, 118);
			Region(L.End, bLeft ? TEXT("middle_01_l") : TEXT("middle_01_r"), 4.4, .17, FVector(0, 0, .04), 12, 72);
		}
		else
		{
			Region(L.Upper, L.Lower, 15., bSphene ? .64 : .49, FVector(.36*S, -.45, -.20), 22, 120);
			Region(L.End, bLeft ? TEXT("ball_l") : TEXT("ball_r"), 6., .18, FVector(0, -.1, 0), 10, 60);
		}
		Region(L.Lower, L.End, L.IsArm() ? 5.2 : 7.5, L.IsArm() ? .15 : .26,
			FVector(0, L.IsArm() ? -.16 : .30, 0), 100, 155);
	}
	for (const FFullBodyJoint& J : Joints)
	{
		if (Hand(J.Part) && !J.Id.ToString().Contains(TEXT("_03_")))
		{
			const auto* Child = Joints.FindByPredicate([&](const FFullBodyJoint& Other){ return Other.Parent == J.Index; });
			if (!Child) { Error = TEXT("手指层级错误 · ") + J.Id.ToString(); return false; }
			Region(J.Id, Child->Id, 1.85, .085, FVector::ZeroVector, 18, 93);
		}
	}
	Region(TEXT("spine_01"), TEXT("spine_03"), 14, .26, FVector(0, -.28, .12), 3, 24);
	Region(TEXT("spine_03"), TEXT("spine_05"), 14, .24, FVector(0, -.32, .14), 3, 24);

	for (const FSkelMeshRenderSection& Section : LOD.RenderSections)
	{
		for (uint32 V = Section.BaseVertexIndex; V < Section.BaseVertexIndex + Section.NumVertices; ++V)
		{
			VertexColors[V] = Buffers.ColorVertexBuffer.VertexColor(V);
			const FVector P(Buffers.PositionVertexBuffer.VertexPosition(V));
			TArray<TPair<int32,float>, TInlineAllocator<8>> Influences;
			float Max = 0;
			for (uint32 K = 0; K < Weights->GetMaxBoneInfluences(); ++K)
			{
				const float W = Weights->GetBoneWeight(V, K) / 65535.f;
				if (W == 0) continue;
				const int32 B = Section.BoneMap[Weights->GetBoneIndex(V,K)];
				Influences.Emplace(B,W);
				if (W > Max) { Max = W; Zones[V] = BoneZones[B]; }
			}
			for (int32 R = 0; R < Regions.Num(); ++R)
			{
				const FRegion& Zone = Regions[R];
				const FVector D = P - Global[Zone.B].GetLocation();
				const double Dist = D.Size();
				if (Dist >= Zone.Radius) continue;
				double Mask = 0;
				for (const auto& Pair : Influences)
					if (Pair.Key == Zone.B || Pair.Key == Zone.A) Mask += Pair.Value;
				if (Mask < 0.01) continue;
				FFullBodyCorrective& C = Correctives[R];
				Mask *= 1. - FMath::SmoothStep(.24, 1., Dist / Zone.Radius);
				const FVector Radial = FVector::VectorPlaneProject(D, C.Axis);
				C.Indices.Add(V);
				C.Radial.Emplace(Radial.GetSafeNormal() * (Mask * Zone.Amplitude * FMath::Min(1., Radial.Length() / (.23*Zone.Radius))));
				C.Slide.Emplace(Zone.Slide * Mask);
			}
		}
	}
	return Validate(Asset, Error);
}
#endif
