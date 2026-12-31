#include "FullBodyRigComponent.h"

#include "Animation/MorphTarget.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SphereComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "Rendering/SkinWeightVertexBuffer.h"
#include "SkinContact.h"

UFullBodyRigComponent::UFullBodyRigComponent(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PostPhysics;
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

bool UFullBodyRigComponent::BindSurface(USkeletalMeshComponent* Mesh)
{
	UnbindSurface();
	if (!IsValid(Mesh) || !Mesh->GetSkeletalMeshAsset() || !Mesh->IsRegistered())
	{
		return false;
	}
	const FSkeletalMeshRenderData* Data = Mesh->GetSkeletalMeshRenderData();
	if (!Data || Data->LODRenderData.IsEmpty())
	{
		return false;
	}
	const FSkeletalMeshLODRenderData& LOD = Data->LODRenderData[0];
	const auto& Buffers = LOD.StaticVertexBuffers;
	const auto& IndexBuffer = LOD.MultiSizeIndexContainer;
	const FSkinWeightVertexBuffer* Weights = Mesh->GetSkinWeightBuffer(0);
	if (!LOD.GetNumVertices() || !Weights || !Weights->GetNeedsCPUAccess() ||
		!Buffers.PositionVertexBuffer.GetAllowCPUAccess() || !Buffers.StaticMeshVertexBuffer.GetAllowCPUAccess() ||
		!IndexBuffer.IsIndexBufferValid() || !IndexBuffer.GetIndexBuffer()->GetNeedsCPUAccess())
	{
		UE_LOG(LogTemp, Warning, TEXT("FullBodyRig needs CPU access to the resident LOD 0 of %s."), *Mesh->GetName());
		return false;
	}
	IndexBuffer.GetIndexBuffer(Indices);
	if (Indices.IsEmpty() || Indices.Num() % 3 != 0)
	{
		return false;
	}
	const auto& Colors = Buffers.ColorVertexBuffer;
	const bool bHasColors = Colors.GetNumVertices() == LOD.GetNumVertices() && Colors.GetAllowCPUAccess();
	if (bUseContactVertexColors && !bHasColors)
	{
		UE_LOG(LogTemp, Warning, TEXT("FullBodyRig needs linear v028 vertex colors on %s."), *Mesh->GetName());
		return false;
	}
	for (uint32 V = 0; V < LOD.GetNumVertices(); ++V)
	{
		Rest.Emplace(Buffers.PositionVertexBuffer.VertexPosition(V));
		SurfaceColors.Add(bHasColors ? Colors.VertexColor(V) : FColor::White);
	}

	Source = Mesh;
	BoundAsset = Mesh->GetSkeletalMeshAsset();
	PreviousLOD = Mesh->GetForcedLOD();
	bWasHidden = Mesh->bHiddenInGame;
	PreviousTickOption = Mesh->VisibilityBasedAnimTickOption;
	Mesh->SetForcedLOD(1);
	Mesh->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	if (!AttachToComponent(Mesh, FAttachmentTransformRules::SnapToTargetIncludingScale))
	{
		UnbindSurface();
		return false;
	}
	AddTickPrerequisiteComponent(Mesh);
	if (!UpdateSurface(true))
	{
		UnbindSurface();
		return false;
	}
	Mesh->SetHiddenInGame(true, false);
	return true;
}

void UFullBodyRigComponent::UnbindSurface()
{
	if (IsValid(Source))
	{
		RemoveTickPrerequisiteComponent(Source);
		Source->SetForcedLOD(PreviousLOD);
		Source->VisibilityBasedAnimTickOption = PreviousTickOption;
		Source->SetHiddenInGame(bWasHidden, false);
	}
	Source = nullptr;
	BoundAsset = nullptr;
	ClearAllMeshSections();
	Rest.Reset();
	SurfaceColors.Reset();
	Indices.Reset();
}

void UFullBodyRigComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* TickFunction)
{
	Super::TickComponent(DeltaTime, TickType, TickFunction);
	if (Source && !UpdateSurface(false))
	{
		UnbindSurface();
	}
}

bool UFullBodyRigComponent::UpdateSurface(bool bCreate)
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

	// Preserve facial animation and add the pose-driven keys before linear skinning.
	TMap<const UMorphTarget*, float> MorphWeights;
	for (const auto& Morph : Source->ActiveMorphTargets)
	{
		if (Morph.Key && Source->MorphTargetWeights.IsValidIndex(Morph.Value))
		{
			MorphWeights.Add(Morph.Key, Source->MorphTargetWeights[Morph.Value]);
		}
	}
	for (const FJointCorrective& Rule : JointCorrectives)
	{
		const UMorphTarget* Target = BoundAsset->FindMorphTarget(Rule.MorphTarget);
		if (Target && Source->DoesSocketExist(Rule.Start) && Source->DoesSocketExist(Rule.Joint) && Source->DoesSocketExist(Rule.End))
		{
			MorphWeights.Add(Target, Rule.Weight(Source->GetSocketLocation(Rule.Start),
				Source->GetSocketLocation(Rule.Joint), Source->GetSocketLocation(Rule.End)));
		}
	}
	Positions = Rest;
	for (const auto& Morph : MorphWeights)
	{
		if (FMath::IsNearlyZero(Morph.Value))
		{
			continue;
		}
		for (auto It = Morph.Key->GetDeltaIteratorForLOD(0); !It.AtEnd(); ++It)
		{
			if (Positions.IsValidIndex(It->SourceIdx))
			{
				Positions[It->SourceIdx] += FVector(It->PositionDelta) * Morph.Value;
			}
		}
	}

	TArray<FMatrix44f> Matrices;
	Source->GetCurrentRefToLocalMatrices(Matrices, 0);
	const FTransform World = Source->GetComponentTransform();
	const auto& Vertices = LOD.StaticVertexBuffers.StaticMeshVertexBuffer;
	TArray<FProcMeshTangent> Tangents;
	Tangents.SetNum(Positions.Num());
	for (const FSkelMeshRenderSection& Section : LOD.RenderSections)
	{
		for (uint32 V = Section.BaseVertexIndex; V < Section.BaseVertexIndex + Section.NumVertices; ++V)
		{
			uint32 Offset, Count;
			Weights->GetVertexInfluenceOffsetCount(V, Offset, Count);
			const FVector3f Local(Positions[V]);
			const FVector3f Tangent(Vertices.VertexTangentX(V));
			FVector3f P = FVector3f::ZeroVector;
			FVector3f X = FVector3f::ZeroVector;
			for (uint32 J = 0; J < Count; ++J)
			{
				const float W = Weights->GetDataVertexBuffer()->GetBoneWeight(Offset, Count, J) / 65535.f;
				if (W == 0.f)
				{
					continue;
				}
				const uint32 Bone = Weights->GetDataVertexBuffer()->GetBoneIndex(Offset, Count, J);
				if (!Section.BoneMap.IsValidIndex(Bone) || !Matrices.IsValidIndex(Section.BoneMap[Bone]))
				{
					return false;
				}
				const FMatrix44f& Matrix = Matrices[Section.BoneMap[Bone]];
				P += FVector3f(Matrix.TransformPosition(Local)) * W;
				X += FVector3f(Matrix.TransformVector(Tangent)) * W;
			}
			Positions[V] = World.TransformPosition(FVector(P));
			Tangents[V] = FProcMeshTangent(FVector(X.GetSafeNormal()), Vertices.VertexTangentZ(V).W < 0);
		}
	}

	FullBodyRig::FSkinSurface Surface{ Rest, Indices, bUseContactVertexColors ?
		MakeConstArrayView(SurfaceColors) : TConstArrayView<FColor>(), Positions, Normals };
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
