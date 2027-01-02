#include "FullBodyRigComponent.h"

#include "Animation/MorphTarget.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SphereComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "Rendering/SkinWeightVertexBuffer.h"
#include "SkinContact.h"

UFullBodyRigComponent::UFullBodyRigComponent(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PostPhysics;
	bTickInEditor = true;
	SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SetGenerateOverlapEvents(false);
}

void UFullBodyRigComponent::BeginPlay()
{
	Super::BeginPlay();
	if (USkeletalMeshComponent* Parent = Cast<USkeletalMeshComponent>(GetAttachParent()))
	{
		BindSurface(Parent);
	}
}

void UFullBodyRigComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	UnbindSurface();
	Super::EndPlay(Reason);
}

void UFullBodyRigComponent::OnUnregister()
{
	// ClearAllMeshSections updates collision. Finish unregistering before that update
	// so that it cannot recreate a physics state during world teardown.
	Super::OnUnregister();
	if (Source) UnbindSurface();
}

bool UFullBodyRigComponent::Fail(const FString& Reason)
{
	BindingError = Reason;
	UnbindSurface();
	UE_LOG(LogTemp, Warning, TEXT("FullBodyRig · %s"), *BindingError);
	return false;
}

bool UFullBodyRigComponent::BindSurface(USkeletalMeshComponent* Mesh)
{
	UnbindSurface();
	BindingError.Reset();
	if (!IsValid(Mesh) || !Mesh->GetSkeletalMeshAsset() || !Mesh->IsRegistered())
	{
		return Fail(TEXT("找不到已注册的骨骼网格组件。"));
	}
	FString Error;
	if (Profile && !Profile->Validate(Mesh->GetSkeletalMeshAsset(), Error)) return Fail(Error);
	const FSkeletalMeshRenderData* Data = Mesh->GetSkeletalMeshRenderData();
	if (!Data || Data->LODRenderData.IsEmpty())
	{
		return Fail(TEXT("缺少驻留的 LOD 0 数据。"));
	}
	const FSkeletalMeshLODRenderData& LOD = Data->LODRenderData[0];
	const auto& Buffers = LOD.StaticVertexBuffers;
	const auto& IndexBuffer = LOD.MultiSizeIndexContainer;
	const FSkinWeightVertexBuffer* Weights = Mesh->GetSkinWeightBuffer(0);
	if (!LOD.GetNumVertices() || !Weights || !Weights->GetNeedsCPUAccess() ||
		!Buffers.PositionVertexBuffer.GetAllowCPUAccess() || !Buffers.StaticMeshVertexBuffer.GetAllowCPUAccess() ||
		!IndexBuffer.IsIndexBufferValid() || !IndexBuffer.GetIndexBuffer()->GetNeedsCPUAccess())
	{
		return Fail(TEXT("LOD 0 需要允许 CPU 访问位置、权重、UV 及三角形索引。"));
	}
	IndexBuffer.GetIndexBuffer(Indices);
	if (Indices.IsEmpty() || Indices.Num() % 3 != 0)
	{
		return Fail(TEXT("LOD 0 三角形索引无效。"));
	}
	if (Profile && (uint32(Profile->Zones.Num()) != LOD.GetNumVertices() ||
		Profile->VertexColors.Num() != Profile->Zones.Num() || Buffers.StaticMeshVertexBuffer.GetNumTexCoords() < 2 ||
		Profile->LayoutCRC != FCrc::MemCrc32(Indices.GetData(), Indices.Num() * sizeof(uint32))))
		return Fail(TEXT("网格拓扑或双 UV 已变化，请重新生成角色配置。"));
	const auto& Colors = Buffers.ColorVertexBuffer;
	const bool bHasColors = Colors.GetNumVertices() == LOD.GetNumVertices() && Colors.GetAllowCPUAccess();
	if (!Profile && bUseContactVertexColors && !bHasColors)
	{
		return Fail(TEXT("缺少线性接触顶点色。"));
	}
	TMap<FIntVector,int32> Coincident;
	for (uint32 V = 0; V < LOD.GetNumVertices(); ++V)
	{
		Rest.Emplace(Buffers.PositionVertexBuffer.VertexPosition(V));
		SurfaceColors.Add(bHasColors ? Colors.VertexColor(V) : (Profile ? Profile->VertexColors[V] : FColor::White));
		if (Profile)
		{
			const FFullBodyMaterial* Mat = Profile->Materials.Find(Profile->Zones[V]);
			if (!Mat) return Fail(TEXT("缺少分区接触材料。"));
			ContactMaterials.Add(Mat->Encode());
			const FVector Milli = Rest[V]*1000.;
			const FIntVector Key(FMath::RoundToInt32(Milli.X),FMath::RoundToInt32(Milli.Y),FMath::RoundToInt32(Milli.Z));
			if (const int32* Owner = Coincident.Find(Key))
			{
				if (Profile->Zones[V] == Profile->Zones[*Owner]) Seams.Emplace(*Owner, int32(V));
			}
			else Coincident.Add(Key,int32(V));
		}
	}
	WeightStarts.SetNumZeroed(Rest.Num() + 1);
	for (const FSkelMeshRenderSection& Section : LOD.RenderSections)
	{
		for (uint32 V = Section.BaseVertexIndex; V < Section.BaseVertexIndex + Section.NumVertices; ++V)
		{
			WeightStarts[V] = SkinWeights.Num();
			uint32 Offset, Count;
			Weights->GetVertexInfluenceOffsetCount(V, Offset, Count);
			for (uint32 J = 0; J < Count; ++J)
			{
				const float W = Weights->GetDataVertexBuffer()->GetBoneWeight(Offset, Count, J) / 65535.f;
				if (W == 0.f) continue;
				const uint32 I = Weights->GetDataVertexBuffer()->GetBoneIndex(Offset, Count, J);
				if (!Section.BoneMap.IsValidIndex(I)) return Fail(TEXT("LOD 0 骨骼权重映射无效。"));
				SkinWeights.Add({Section.BoneMap[I], W});
			}
			WeightStarts[V+1] = SkinWeights.Num();
		}
	}

	if (Profile)
	{
		BuildFolds();
		BuildDrape();
	}
	Source = Mesh;
	BoundAsset = Mesh->GetSkeletalMeshAsset();
	MorphProfile = Profile;
	if (!MorphProfile && !JointCorrectives.IsEmpty())
	{
		// Legacy showcase components keep their original rules and appearance.
		MorphProfile = UFullBodyRigProfile::FindForMesh(BoundAsset);
		if (MorphProfile && (MorphProfile->Zones.Num() != Rest.Num() ||
			MorphProfile->LayoutCRC != FCrc::MemCrc32(Indices.GetData(), Indices.Num() * sizeof(uint32))))
			MorphProfile = nullptr;
	}
	PreviousLOD = Mesh->GetForcedLOD();
	bWasHidden = Mesh->bHiddenInGame;
	bEditorPreview = Mesh->GetWorld() && !Mesh->GetWorld()->IsGameWorld();
	PreviousTickOption = Mesh->VisibilityBasedAnimTickOption;
	Mesh->SetForcedLOD(1);
	Mesh->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	if (!AttachToComponent(Mesh, FAttachmentTransformRules::SnapToTargetIncludingScale))
	{
		return Fail(TEXT("表面组件无法附加到角色。"));
	}
	AddTickPrerequisiteComponent(Mesh);
	if (!UpdateSurface(true, {}))
	{
		return Fail(TEXT("首次求值失败，请检查骨姿、活动形态键及 CPU 数据。"));
	}
	if (bEditorPreview)
	{
		// The Control Rig editor hides all handles when its host component is
		// invisible. Mask only the drawn LOD and preserve existing per-slot choices.
		for (int32 M = 0; M < BoundAsset->GetMaterials().Num(); ++M)
		{
			PreviousMaterials.Add(Mesh->IsMaterialSectionShown(M,0));
			Mesh->ShowMaterialSection(M,INDEX_NONE,false,0);
		}
		for (int32 I = 0; I < LOD.RenderSections.Num(); ++I)
		{
			const int32 Slot = LOD.RenderSections[I].MaterialIndex;
			if (PreviousMaterials.IsValidIndex(Slot) && !PreviousMaterials[Slot] && GetProcMeshSection(I))
				SetMeshSectionVisible(I,false);
		}
	}
	else Mesh->SetHiddenInGame(true, false);
	return true;
}

void UFullBodyRigComponent::ApplyCorrectives(TMap<FName, float>& MorphWeights)
{
	const auto& Skeleton = BoundAsset->GetRefSkeleton();
	if (bHelpers)
	{
		for (const FFullBodyHelper& H : Profile->Helpers)
		{
			const auto& A = *Profile->Joint(H.Parent);
			const auto& B = *Profile->Joint(H.Child);
			// Replace the baked orientation in component space. Never add a delta to an animation helper.
			EvaluatedPose[Skeleton.FindBoneIndex(H.Bone)] = FullBodyRig::HelperTransform(H, A, B, EvaluatedPose[A.Index],
				EvaluatedPose[B.Index], Profile->ScapulaTravelCm);
		}
	}
	for (const FFullBodyLimb& L : Profile->Limbs)
	{
		const bool bLeft = FullBodyRig::Left(L.Part);
		const FName Name = L.IsArm() ? (bLeft ? TEXT("Elbow_l") : TEXT("Elbow_r")) : (bLeft ? TEXT("Knee_l") : TEXT("Knee_r"));
		FJointCorrective Rule;
		Rule.StartDegrees = L.IsArm() ? 24.f : 28.f;
		Rule.FullDegrees = L.IsArm() ? Profile->ElbowFullDegrees : Profile->KneeFullDegrees;
		auto Position = [&](FName Id) { return EvaluatedPose[Profile->Joint(Id)->Index].GetLocation(); };
		MorphWeights.Add(Name, bBaseCorrectives ? Rule.Weight(Position(L.Upper), Position(L.Lower), Position(L.End)) : 0.f);
	}
	if (!bLiveCorrectives) return;
	for (const FFullBodyCorrective& C : Profile->Correctives)
	{
		if (C.Strength <= 0 || C.FullDegrees <= C.StartDegrees) continue;
		const FFullBodyJoint& J = *Profile->Joint(C.Joint);
		const FQuat Local = EvaluatedPose[J.Parent].GetRotation().Inverse() * EvaluatedPose[J.Index].GetRotation();
		const FQuat Bind = J.RestGlobal.GetRotation();
		const FQuat Delta = (Bind * J.RestLocal.GetRotation().Inverse() * Local * Bind.Inverse()).GetNormalized();
		const FVector Dir = Delta.RotateVector(C.Axis);
		const double Swing = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(C.Axis.Dot(Dir), -1., 1.)));
		const double Twist = FMath::Abs(FMath::RadiansToDegrees(Delta.GetTwistAngle(C.Axis)));
		const double W = FMath::SmoothStep(double(C.StartDegrees), double(C.FullDegrees), Swing);
		const double Roll = .35 * FMath::SmoothStep(22., 110., Twist);
		if (W + Roll < 1.e-6) continue;
		const FVector Bend = FVector::VectorPlaneProject(Dir, C.Axis).GetSafeNormal();
		const double Direction = J.Part == EFullBodyPart::Body ? FMath::Abs(Bend.Y) : FMath::Clamp(.6 + .4 * Dir.Y, 0., 1.);
		for (int32 K = 0; K < C.Indices.Num(); ++K)
		{
			const FVector R(C.Radial[K]);
			// Restore width across the bend. Keep the closing side free to form a crease.
			const FVector Width = R - Bend * FMath::Max(0., R.Dot(Bend));
			Positions[C.Indices[K]] += (Width * W + FVector(C.Slide[K]) * (W * Direction) + R * Roll) * C.Strength;
		}
	}
}

void UFullBodyRigComponent::UnbindSurface()
{
	if (IsValid(Source))
	{
		RemoveTickPrerequisiteComponent(Source);
		Source->SetForcedLOD(PreviousLOD);
		Source->VisibilityBasedAnimTickOption = PreviousTickOption;
		if (!bEditorPreview) Source->SetHiddenInGame(bWasHidden, false);
		else if (Source->GetSkeletalMeshAsset() == BoundAsset)
		{
			for (int32 M = 0; M < PreviousMaterials.Num(); ++M)
				Source->ShowMaterialSection(M,INDEX_NONE,PreviousMaterials[M],0);
		}
	}
	PreviousMaterials.Reset();
	Source = nullptr;
	BoundAsset = nullptr;
	MorphProfile = nullptr;
	if (GetNumSections()) ClearAllMeshSections();
	Rest.Reset();
	SurfaceColors.Reset();
	ContactMaterials.Reset();
	Seams.Reset();
	Folds.Reset();
	Drape = {};
	Positions.Reset();
	EvaluatedPose.Reset();
	WeightStarts.Reset();
	SkinWeights.Reset();
	Indices.Reset();
}

bool UFullBodyRigComponent::UpdateStep()
{
	float Height = 0;
	if (IsValid(RightFootStep) && GetAttachParent())
	{
		FVector Center, Extent;
		RightFootStep->GetActorBounds(false, Center, Extent);
		const FVector Top(Center.X, Center.Y, Center.Z + Extent.Z);
		Height = FMath::Clamp(float(GetAttachParent()->GetComponentTransform().InverseTransformPosition(Top).Z), 0.f, 45.f);
	}
	return !FMath::IsNearlyEqual(StepHeight->Exchange(Height), Height, .001f);
}

void UFullBodyRigComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* TickFunction)
{
	Super::TickComponent(DeltaTime, TickType, TickFunction);
	if (UpdateStep() && GetWorld() && !GetWorld()->IsGameWorld())
	{
		if (USkeletalMeshComponent* Parent = Cast<USkeletalMeshComponent>(GetAttachParent()))
		{
			Parent->TickAnimation(0, false);
			Parent->RefreshBoneTransforms();
		}
	}
	if (Source) RefreshSurface();
}

bool UFullBodyRigComponent::RefreshSurface(TConstArrayView<FTransform> Pose)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FullBodyRig_Surface);
	const double Start = FPlatformTime::Seconds();
	const bool bSuccess = UpdateSurface(false, Pose);
	SurfaceMs = (FPlatformTime::Seconds() - Start) * 1000.;
	return bSuccess || Fail(TEXT("网格、骨姿或形态数据已失效，已恢复原网格。"));
}

bool UFullBodyRigComponent::UpdateSurface(bool bCreate, TConstArrayView<FTransform> Pose)
{
	if (!IsValid(Source) || !Source->IsRegistered() || Source->GetSkeletalMeshAsset() != BoundAsset)
	{
		return false;
	}
	const FSkeletalMeshRenderData* Data = Source->GetSkeletalMeshRenderData();
	const FSkinWeightVertexBuffer* Weights = Source->GetSkinWeightBuffer(0);
	if (!Data || Data->LODRenderData.IsEmpty() || !Weights || !Weights->GetNeedsCPUAccess())
	{
		return false;
	}
	const FSkeletalMeshLODRenderData& LOD = Data->LODRenderData[0];
	if (LOD.GetNumVertices() != uint32(Rest.Num()) || Weights->GetNumVertices() != LOD.GetNumVertices())
	{
		return false;
	}

	const TArray<FMatrix44f>& Inverse = BoundAsset->GetRefBasesInvMatrix();
	if (Pose.IsEmpty()) Pose = Source->GetComponentSpaceTransforms();
	if (Pose.IsEmpty() || Pose.Num() < Inverse.Num()) return false;
	EvaluatedPose = Pose;
	Positions = Rest;
	TMap<FName, float> MorphWeights;
	for (const auto& Morph : Source->ActiveMorphTargets)
	{
		if (Morph.Key && Source->MorphTargetWeights.IsValidIndex(Morph.Value))
			MorphWeights.Add(Morph.Key->GetFName(), Source->MorphTargetWeights[Morph.Value]);
	}
	if (Profile) ApplyCorrectives(MorphWeights);
	else if (bBaseCorrectives)
	{
		for (const FJointCorrective& Rule : JointCorrectives)
		{
			if (Source->DoesSocketExist(Rule.Start) && Source->DoesSocketExist(Rule.Joint) && Source->DoesSocketExist(Rule.End))
				MorphWeights.Add(Rule.MorphTarget, Rule.Weight(Source->GetSocketLocation(Rule.Start),
					Source->GetSocketLocation(Rule.Joint), Source->GetSocketLocation(Rule.End)));
		}
	}
	MorphSamples = 0;
	for (const auto& Morph : MorphWeights)
	{
		if (FMath::IsNearlyZero(Morph.Value)) continue;
		if (MorphProfile)
		{
			const FFullBodyMorph* Sparse = MorphProfile->Morphs.Find(Morph.Key);
			if (!Sparse) return false;
			MorphSamples += Sparse->Indices.Num();
			for (int32 K = 0; K < Sparse->Indices.Num(); ++K)
				Positions[Sparse->Indices[K]] += FVector(Sparse->Deltas[K]) * Morph.Value;
		}
		else if (const UMorphTarget* Target = BoundAsset->FindMorphTarget(Morph.Key))
		{
			auto It = Target->GetDeltaIteratorForLOD(0);
			if (It.AtEnd() && Target->GetNumDeltasForLOD(0)) return false;
			for (; !It.AtEnd(); ++It)
				if (Positions.IsValidIndex(It->SourceIdx)) Positions[It->SourceIdx] += FVector(It->PositionDelta) * Morph.Value;
		}
	}

	Matrices.SetNumUninitialized(Inverse.Num());
	for (int32 B = 0; B < Inverse.Num(); ++B)
		Matrices[B] = Inverse[B] * FMatrix44f(EvaluatedPose[B].ToMatrixWithScale());
	const FTransform World = Source->GetComponentTransform();
	const auto& Vertices = LOD.StaticVertexBuffers.StaticMeshVertexBuffer;
	Tangents.SetNum(Positions.Num());
	for (int32 V = 0; V < Positions.Num(); ++V)
	{
		const FVector3f Local(Positions[V]);
		const FVector3f Tangent(Vertices.VertexTangentX(V));
		FVector3f P = FVector3f::ZeroVector;
		FVector3f X = FVector3f::ZeroVector;
		for (int32 K = WeightStarts[V]; K < WeightStarts[V+1]; ++K)
		{
			const auto& W = SkinWeights[K];
			if (!Matrices.IsValidIndex(W.Bone)) return false;
			const FMatrix44f& Matrix = Matrices[W.Bone];
			P += FVector3f(Matrix.TransformPosition(Local)) * W.Amount;
			X += FVector3f(Matrix.TransformVector(Tangent)) * W.Amount;
		}
		Positions[V] = FVector(P);
		Tangents[V] = FProcMeshTangent(FVector(X.GetSafeNormal()), Vertices.VertexTangentZ(V).W < 0);
	}

	if (Profile && bSelfContact && MaxIndentationMm > 0.f)
	{
		SolveFolds();
		if (!Drape.Points.IsEmpty()) SettleDrape();
	}
	for (FVector& P : Positions) P = World.TransformPosition(P);
	TConstArrayView<FColor> Masks = ContactMaterials;
	if (!Profile && bUseContactVertexColors) Masks = SurfaceColors;
	FullBodyRig::FSkinSurface Surface{Rest, Indices, Masks, Positions, Normals};
	if (Profile)
	{
		Surface.Zones = Profile->Zones;
		Surface.Seams = Seams;
		Surface.bFullInspection = bFullInspection;
	}
	TArray<FFullBodyContact> Probes = Contacts;
	for (const UShapeComponent* Shape : ContactShapes)
	{
		if (!IsValid(Shape) || !Shape->IsRegistered())
		{
			continue;
		}
		if (const USphereComponent* Sphere = Cast<USphereComponent>(Shape))
		{
			Probes.Add({ Sphere->GetComponentLocation(), FVector::ZeroVector, Sphere->GetScaledSphereRadius() });
		}
		else if (const UCapsuleComponent* Capsule = Cast<UCapsuleComponent>(Shape))
		{
			const FVector Axis = Capsule->GetUpVector() * Capsule->GetScaledCapsuleHalfHeight_WithoutHemisphere();
			Probes.Add({ Capsule->GetComponentLocation(), Axis, Capsule->GetScaledCapsuleRadius() });
		}
	}
	Surface.Solve(Probes, bSelfContact, FMath::Clamp(MaxIndentationMm, 0.f, 50.f) * 0.1);

	for (int32 V = 0; V < Positions.Num(); ++V)
	{
		Positions[V] = World.InverseTransformPosition(Positions[V]);
		Normals[V] = (World.InverseTransformVectorNoScale(Normals[V]) * World.GetScale3D()).GetSafeNormal();
	}
	if (Profile && bGarmentFloor && ApplyFloor()) Surface.UpdateNormals();
	for (int32 V = 0; V < Positions.Num(); ++V)
	{
		Tangents[V].TangentX = FVector::VectorPlaneProject(Tangents[V].TangentX, Normals[V]).GetSafeNormal();
	}

	for (int32 S = 0; S < LOD.RenderSections.Num(); ++S)
	{
		const FSkelMeshRenderSection& Section = LOD.RenderSections[S];
		if (Section.bDisabled || !Section.NumTriangles)
		{
			continue;
		}
		const int32 First = Section.BaseVertexIndex;
		const int32 Count = Section.NumVertices;
		TArray<FVector> Points(Positions.GetData() + First, Count);
		TArray<FVector> Directions(Normals.GetData() + First, Count);
		TArray<FProcMeshTangent> Axes(Tangents.GetData() + First, Count);
		if (bCreate)
		{
			TArray<int32> Triangles;
			for (uint32 I = 0; I < Section.NumTriangles * 3; ++I)
			{
				Triangles.Add(int32(Indices[Section.BaseIndex + I]) - First);
			}
			TArray<FVector2D> UVs[4];
			for (uint32 Channel = 0; Channel < FMath::Min(4u, Vertices.GetNumTexCoords()); ++Channel)
			{
				for (int32 V = First; V < First + Count; ++V)
				{
					UVs[Channel].Emplace(Vertices.GetVertexUV(V, Channel));
				}
			}
			TArray<FColor> Colors(SurfaceColors.GetData() + First, Count);
			CreateMeshSection(S, Points, Triangles, Directions, UVs[0], UVs[1], UVs[2], UVs[3], Colors, Axes, false);
			SetMaterial(S, Source->GetMaterial(Section.MaterialIndex));
		}
		else
		{
			UpdateMeshSection(S, Points, Directions, {}, {}, Axes);
		}
	}
	return true;
}

bool UFullBodyRigComponent::ApplyFloor()
{
	using Z = EFullBodyZone;
	constexpr int32 Count = int32(Z::Count);
	const double Platform = StepHeight ? StepHeight->Load() : 0.;
	double Height[Count], Depth[Count]{}, Weight[Count];
	for (double& H : Height) H = FloorHeightCm;
	Height[int32(Z::BootR)] += Platform;
	for (int32 V = 0; V < Positions.Num(); ++V)
	{
		const int32 I = int32(Profile->Zones[V]);
		Depth[I] = FMath::Max(Depth[I],Height[I]-Positions[V].Z);
	}
	bool bAny = false;
	for (int32 I = 0; I < Count; ++I)
	{
		const Z Zone = Z(I);
		const bool bLoose = Zone == Z::Hair || Zone == Z::Tail || Zone == Z::Cape || Zone == Z::Skirt ||
			Zone == Z::SleeveL || Zone == Z::SleeveR;
		// Only absorb shallow contact of the boot sole, sleeves or skin. Do not
		// flatten a foot when the animator intentionally poses it below the floor.
		Weight[I] = bLoose ? 1. : 1. - FMath::SmoothStep(.6,1.2,Depth[I]);
		bAny |= Weight[I]*Depth[I] > UE_DOUBLE_SMALL_NUMBER;
	}
	if (!bAny) return false;
	for (int32 V = 0; V < Positions.Num(); ++V)
	{
		const int32 I = int32(Profile->Zones[V]);
		Positions[V].Z += Weight[I] * FMath::Max(Height[I] - Positions[V].Z, 0.);
	}
	return true;
}
