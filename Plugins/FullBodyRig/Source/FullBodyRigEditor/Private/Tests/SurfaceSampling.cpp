#if WITH_DEV_AUTOMATION_TESTS
#include "Animation/AnimSequence.h"
#include "Animation/SkeletalMeshActor.h"
#include "AssetCompilingManager.h"
#include "Components/SkeletalMeshComponent.h"
#include "Editor.h"
#include "Engine/World.h"
#include "FullBodyControlRig.h"
#include "FullBodyRigComponent.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/ScopeExit.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "Rendering/SkinWeightVertexBuffer.h"
#include "RenderingThread.h"

namespace FullBodySampling
{
	using namespace FullBodyRig;
	using Part = EFullBodyPart;
	static constexpr Part Arms[] = {Part::LeftArm,Part::RightArm};
	static constexpr Part Legs[] = {Part::LeftLeg,Part::RightLeg};

	/** Binary arrays are little-endian. LOD 0 render indices, including UV splits, are stable across all passes. */
	struct FWriter
	{
		FString Folder;
		TUniquePtr<FArchive> Geometry, Poses;
		TArray<FVector3f> Vertices;
		TArray<float> Transforms;
		FString Frames = TEXT("id,case,sample,layer,time_s,surface_ms,morph_samples\n");
		int32 Index = 0;

		bool Open(UFullBodyRigComponent* Surface, USkeletalMeshComponent* Mesh, const FString& Label)
		{
			Folder = FPaths::ProjectSavedDir() / TEXT("PoseLab/Samples") / Label / Surface->Profile->Character.ToString();
			IFileManager::Get().MakeDirectory(*Folder, true);
			Geometry.Reset(IFileManager::Get().CreateFileWriter(*(Folder / TEXT("vertices.f32"))));
			Poses.Reset(IFileManager::Get().CreateFileWriter(*(Folder / TEXT("bones.f32"))));
			if (!Geometry || !Poses) return false;
			const auto& Indices = Surface->GetTriangles();
			if (!FFileHelper::SaveArrayToFile(TArrayView<const uint8>(reinterpret_cast<const uint8*>(Indices.GetData()),
				Indices.Num()*sizeof(uint32)), *(Folder / TEXT("triangles.u32")))) return false;
			const auto& Skeleton = Mesh->GetSkeletalMeshAsset()->GetRefSkeleton();
			FString Names = TEXT("index,bone,parent,role\n");
			for (int32 B = 0; B < Skeleton.GetNum(); ++B)
			{
				FName Name = Skeleton.GetBoneName(B);
				const bool bHelper = Surface->Profile->Helpers.ContainsByPredicate([Name](const auto& H){ return H.Bone == Name; });
				Names += FString::Printf(TEXT("%d,%s,%d,%s\n"),B,*Name.ToString(),Skeleton.GetParentIndex(B),
					bHelper ? TEXT("helper") : Surface->Profile->Joint(Name) ? TEXT("main") : TEXT("other"));
			}
			if (!FFileHelper::SaveStringToFile(Names,*(Folder / TEXT("skeleton.csv")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)) return false;
			FString Skin = TEXT("index,x,y,z,zone,material,influences\n");
			const auto& LOD = Mesh->GetSkeletalMeshRenderData()->LODRenderData[0];
			const auto* Weights = Mesh->GetSkinWeightBuffer(0);
			for (const auto& Section : LOD.RenderSections)
			{
				for (uint32 I = Section.BaseVertexIndex; I < Section.BaseVertexIndex+Section.NumVertices; ++I)
				{
					const FVector& P = Surface->GetRest()[I];
					Skin += FString::Printf(TEXT("%d,%.6f,%.6f,%.6f,%s,%d,"),I,P.X,P.Y,P.Z,
						*StaticEnum<EFullBodyZone>()->GetNameStringByValue(int64(Surface->Profile->Zones[I])),Section.MaterialIndex);
					for (uint32 K = 0; K < Weights->GetMaxBoneInfluences(); ++K)
					{
						const uint16 Weight = Weights->GetBoneWeight(I,K);
						if (Weight) Skin += FString::Printf(TEXT("%d=%d "),Section.BoneMap[Weights->GetBoneIndex(I,K)],Weight);
					}
					Skin += TEXT("\n");
				}
			}
			return FFileHelper::SaveStringToFile(Skin,*(Folder / TEXT("skin.csv")),FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		}

		bool Write(const FString& Case, int32 Sample, const TCHAR* Layer, double Seconds, const UFullBodyRigComponent* Surface)
		{
			const auto& Points = Surface->GetSurface();
			const auto& Bones = Surface->GetEvaluatedPose();
			Vertices.SetNumUninitialized(Points.Num());
			Transforms.Reset(Bones.Num()*10);
			for (int32 V = 0; V < Points.Num(); ++V)
			{
				if (Points[V].ContainsNaN()) return false;
				Vertices[V] = FVector3f(Points[V]);
			}
			for (const FTransform& T : Bones)
			{
				if (T.ContainsNaN()) return false;
				FVector3f P(T.GetLocation()), S(T.GetScale3D());
				FQuat4f Q(T.GetRotation());
				Transforms.Append({P.X,P.Y,P.Z,Q.X,Q.Y,Q.Z,Q.W,S.X,S.Y,S.Z});
			}
			Geometry->Serialize(Vertices.GetData(),Vertices.Num()*sizeof(FVector3f));
			Poses->Serialize(Transforms.GetData(),Transforms.Num()*sizeof(float));
			Frames += FString::Printf(TEXT("%d,%s,%d,%s,%.7f,%.5f,%d\n"), Index++, *Case, Sample, Layer, Seconds,
				Surface->GetSurfaceMs(),Surface->GetMorphSamples());
			if (!(Index%80)) FlushRenderingCommands();
			return !Geometry->IsError() && !Poses->IsError();
		}

		bool Close()
		{
			return Geometry->Close() && Poses->Close() &&
				FFileHelper::SaveStringToFile(Frames,*(Folder / TEXT("frames.csv")),FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		}
	};

	struct FScanner
	{
		UFullBodyControlRig* Rig;
		UFullBodyRigComponent* Surface;
		USkeletalMeshComponent* Mesh;
		FWriter Writer;
		TArray<FTransform> Pose;
		TArray<FVector> Neutral;
		bool bOK = true;
		double MaxStepError = 0, MaxRepeatMm = 0, MaxOffAxis = 0;
		int32 ReleaseCount = 0;

		FScanner(UFullBodyControlRig* R, UFullBodyRigComponent* S, USkeletalMeshComponent* M) : Rig(R), Surface(S), Mesh(M)
		{
			Rig->bSolveHelpers = false;
			Rig->StepHeight = MakeShared<TAtomic<float>>(0.f);
		}

		void Reset()
		{
			Rig->StepHeight->Store(0);
			Rig->ResetPart(Part::All);
		}

		void Read()
		{
			Rig->Evaluate_AnyThread();
			const auto& Skel = Mesh->GetSkeletalMeshAsset()->GetRefSkeleton();
			Pose.SetNumUninitialized(Skel.GetNum());
			for (int32 I = 0; I < Pose.Num(); ++I)
				Pose[I] = Rig->GetHierarchy()->GetGlobalTransform(FRigElementKey(Skel.GetBoneName(I),ERigElementType::Bone));
		}

		void Layer(const FString& Case, int32 Sample, const TCHAR* Tag, int32 Level, double Time = 0.)
		{
			if (!bOK) return;
			Surface->bHelpers = Level >= 1;
			Surface->bBaseCorrectives = Level >= 2;
			Surface->bLiveCorrectives = Level >= 3;
			Surface->bGarmentFloor = Level >= 3;
			Surface->bSelfContact = Level >= 4;
			Surface->bFullInspection = Level >= 5;
			bOK = Surface->RefreshSurface(Pose) && Writer.Write(Case,Sample,Tag,Time,Surface);
			if (!bOK) UE_LOG(LogTemp,Error,TEXT("PoseLab sampling failed %s %d %s"),*Case,Sample,Tag);
		}

		void Record(const FString& Case, int32 Sample, bool bAll = false)
		{
			if (bAll)
			{
				Rig->bSolveHelpers = false;
				Read();
				Layer(Case,Sample,TEXT("raw"),0);
			}
			Rig->bSolveHelpers = true;
			Read();
			if (bAll)
			{
				Layer(Case,Sample,TEXT("helpers"),1);
				Layer(Case,Sample,TEXT("base"),2);
			}
			Layer(Case,Sample,TEXT("live"),3);
			if (bAll) Layer(Case,Sample,TEXT("fast"),4);
			Layer(Case,Sample,TEXT("full"),5);
		}

		void Repeat(const TArray<FVector>& Expected)
		{
			if (!bOK || Expected.Num() != Surface->GetSurface().Num()) { bOK = false; return; }
			for (int32 V = 0; V < Expected.Num(); ++V)
				MaxRepeatMm = FMath::Max(MaxRepeatMm,10.*FVector::Distance(Expected[V], Surface->GetSurface()[V]));
			++ReleaseCount;
		}

		// Rotations are expressed in the component rest frame, independent of each joint's local axes.
		void Turn(FName Bone, FQuat Rotation)
		{
			const auto& J = *Rig->Profile->Joint(Bone);
			FTransform Local = J.RestLocal;
			const FQuat Q = J.RestGlobal.GetRotation();
			Local.SetRotation((J.RestLocal.GetRotation()*Q.Inverse()*Rotation*Q).GetNormalized());
			Rig->SetDesiredLocal(J, Local);
		}

		void Bend(const FFullBodyLimb& L, FQuat TurnUpper, FVector Toward, double Degrees)
		{
			Turn(L.Upper,TurnUpper);
			const FVector A = Rig->Profile->Joint(L.Upper)->RestGlobal.GetLocation();
			const FVector B = Rig->Profile->Joint(L.Lower)->RestGlobal.GetLocation();
			const FVector C = Rig->Profile->Joint(L.End)->RestGlobal.GetLocation();
			const FVector Axis = TurnUpper.RotateVector((B-A).GetSafeNormal());
			const FVector Side = FVector::VectorPlaneProject(Toward,Axis).GetSafeNormal();
			const double Flex = FMath::DegreesToRadians(Degrees);
			const FVector Goal = Axis * FMath::Cos(Flex) + Side * FMath::Sin(Flex);
			Turn(L.Lower,FQuat::FindBetweenNormals((C-B).GetSafeNormal(),TurnUpper.UnrotateVector(Goal)));
		}

		void Presets();
		void Angles();
		void HandsAndFeet();
		void Steps();
		void Clips();
	};

	void FScanner::Presets()
	{
		// Match the anatomy-space directions in character-rig-craft bl_check.py.
		// Coordinates below are forward, outward, up. UE meshes face +Y with left at +X.
		const FVector Shoulders[] = {
			{0,.05,-1},{-.64,.1,-.77},{.87,0,-.5},{1,0,0},{.71,.71,0},{0,1,0},
			{.5,0,.87},{0,.5,.87},{.55,-.4,-.73},{.8,-.6,0},{.6,-.5,.62}
		};
		struct FHip { FVector Direction; int32 Fold, Angle; bool bBoth; };
		const FHip Hips[] = {
			{{.87,0,-.5},0,60,false},{{1,.1,0},0,90,true},{{.9,.2,.4},0,140,true},
			{{.66,.66,.36},0,130,true},{{.62,.78,0},1,130,true},{{0,.87,-.5},2,0,false},
			{{.7,.7,-.17},0,45,false},{{-.42,0,-.91},2,0,false},{{-.42,0,-.91},2,90,false},{{.35,-.35,-.87},2,20,false}
		};
		for (Part Side : Arms)
		{
			const auto& L = *Rig->Profile->Limb(Side);
			const double Sign = Left(Side) ? 1. : -1.;
			const FVector Rest = (Rig->Profile->Joint(L.Lower)->RestGlobal.GetLocation()-Rig->Profile->Joint(L.Upper)->RestGlobal.GetLocation()).GetSafeNormal();
			int32 Sample = 0;
			for (FVector Angles : Shoulders)
			for (int32 Twist : {-40,0,40})
			{
				Reset();
				const FVector D = FVector(Sign*Angles.Y,Angles.X,Angles.Z).GetSafeNormal();
				// Reflect Blender's Y coordinate. Axial vectors also change sign.
				Turn(L.Upper,FQuat(D,FMath::DegreesToRadians(-Sign*Twist))*FQuat::FindBetweenNormals(Rest,D));
				Record(Sign>0 ? TEXT("shoulder_l") : TEXT("shoulder_r"),++Sample,true);
			}
			TArray<FVector> First;
			for (int32 I = 0; I <= 48; ++I)
			{
				Reset();
				const double Angle = UE_TWO_PI * (I%48) / 48.;
				const FVector Dir = FVector(Sign*.65,FMath::Sin(Angle),-FMath::Cos(Angle)).GetSafeNormal();
				Turn(L.Upper, FQuat::FindBetweenNormals(Rest,Dir));
				Record(Sign>0 ? TEXT("circle_l") : TEXT("circle_r"),I);
				if (I == 0) First = Surface->GetSurface();
				if (I == 48) Repeat(First);
			}
		}
		for (Part Side : Legs)
		{
			int32 Sample = 0;
			for (const FHip& Hip : Hips)
			for (int32 Twist : {-25,0,25})
			{
				Reset();
				for (Part Leg : Legs)
				{
					if (Leg != Side && !Hip.bBoth) continue;
					const auto& L = *Rig->Profile->Limb(Leg);
					const double Sign = Left(Leg) ? 1. : -1.;
					const FVector Rest = (Rig->Profile->Joint(L.Lower)->RestGlobal.GetLocation()-Rig->Profile->Joint(L.Upper)->RestGlobal.GetLocation()).GetSafeNormal();
					const FVector D = FVector(Sign*Hip.Direction.Y,Hip.Direction.X,Hip.Direction.Z).GetSafeNormal();
					const FVector Fold = Hip.Fold == 0 ? FVector::DownVector : Hip.Fold == 1 ? FVector(-Sign,0,0) : -FVector::RightVector;
					const auto Initial = FRotationMatrix::MakeFromXY(Rest,-FVector::RightVector).ToQuat();
					const auto Final = FRotationMatrix::MakeFromXY(D,Fold).ToQuat();
					const FQuat Spin(D,FMath::DegreesToRadians(-Sign*Twist));
					Bend(L,Spin*Final*Initial.Inverse(), Spin.RotateVector(Fold), Hip.Angle);
				}
				Record(Left(Side) ? TEXT("hip_l") : TEXT("hip_r"),++Sample,true);
			}
		}
	}

	void FScanner::Angles()
	{
		for (const auto& L : Rig->Profile->Limbs)
		{
			const FString Case = (L.IsArm() ? FString(TEXT("elbow")) : FString(TEXT("knee"))) + (Left(L.Part) ? TEXT("_l") : TEXT("_r"));
			const FVector Toward = L.IsArm() ? FVector::RightVector : -FVector::RightVector;
			TMap<int32,TArray<FVector>> Outward;
			for (int32 I = 0; I <= 64; ++I)
			{
				const int32 Angle = 160 - FMath::Abs(160-5*I);
				Reset();
				Bend(L,FQuat::Identity,Toward,Angle);
				Record(Case,I,Angle==0 || Angle==90 || Angle==110 || Angle==130 || Angle==150 || Angle==160);
				if (I <= 32) Outward.Add(Angle, Surface->GetSurface());
				else Repeat(Outward.FindChecked(Angle));
			}
			for (int32 Angle : {130,0,160,90,150,110})
			{
				Reset();
				Bend(L,FQuat::Identity,Toward,Angle);
				Record(Case + TEXT("_seek"),Angle);
				Repeat(Outward.FindChecked(Angle));
			}
			if (!FParse::Param(FCommandLine::Get(),TEXT("FullBodyCoarse")))
			{
				// Resolve the onset and progression of contact independently of the
				// reversal at 160, where the direction of input changes abruptly.
				for (int32 Angle = 0; Angle <= 160; ++Angle)
				{
					Reset();
					Bend(L,FQuat::Identity,Toward,Angle);
					Record(Case + TEXT("_fine"), Angle);
					if (Angle%5 == 0) Repeat(Outward.FindChecked(Angle));
				}
			}
		}
		for (int32 I = 0; I <= 12; ++I)
		{
			Reset();
			Turn(TEXT("spine_01"),FQuat(FVector::ForwardVector,FMath::DegreesToRadians(-24.+4*I)));
			Turn(TEXT("spine_03"),FQuat(FVector::UpVector,FMath::DegreesToRadians(-30.+5*I)));
			Record(TEXT("waist"),I,true);
		}
	}

	void FScanner::HandsAndFeet()
	{
		if (!FParse::Param(FCommandLine::Get(),TEXT("FullBodyCoarse")))
		{
			for (int32 I = 0; I <= 100; ++I)
			{
				Reset();
				Rig->SetGrip(true,I/100.f);
				Rig->SetGrip(false,I/100.f);
				Record(TEXT("grip_fine"),I);
			}
		}
		for (int32 I = 0; I <= 20; ++I)
		{
			Reset();
			Rig->SetGrip(true,I/20.f);
			Rig->SetGrip(false,I/20.f);
			Record(TEXT("grip"),I,true);
		}
		for (int32 I = 0; I < Fingers().Num(); ++I)
		{
			Reset();
			for (bool bLeft : {true,false})
			{
				Rig->SetGrip(bLeft,0);
				Rig->SetGrip(bLeft,1,Fingers()[I]);
			}
			Record(TEXT("finger"),I,true);
		}
		for (int32 I = 0; I < 8; ++I)
		{
			Reset();
			for (Part Side : Arms)
			{
				const auto& L = *Rig->Profile->Limb(Side);
				const double Sign = Left(Side) ? 1. : -1.;
				const FVector D = (Rig->Profile->Joint(L.End)->RestGlobal.GetLocation()-Rig->Profile->Joint(L.Lower)->RestGlobal.GetLocation()).GetSafeNormal();
				const double A = UE_TWO_PI*I/8.;
				const FVector Axis = FVector::RightVector*FMath::Cos(A) + D.Cross(FVector::RightVector)*FMath::Sin(A);
				Turn(L.End,FQuat(Axis.GetSafeNormal(),Sign*FMath::DegreesToRadians(32.+29.*FMath::Abs(FMath::Cos(A)))));
			}
			Record(TEXT("wrist"),I,true);
		}
		for (int32 A = -50; A <= 40; A += 5)
		{
			Reset();
			for (Part Side : Legs) Turn(Rig->Profile->Limb(Side)->End,FQuat(FVector::ForwardVector,FMath::DegreesToRadians(double(A))));
			Record(TEXT("ankle"),A,true);
		}
		// Cross-body reach and a hand grasping the other upper arm. No root rescale or bone shortening.
		for (int32 I = 0; I <= 24; ++I)
		{
			Reset();
			const double Alpha = I/24.;
			for (Part Side : Arms)
			{
				const auto& L = *Rig->Profile->Limb(Side);
				const double S = Left(Side) ? 1. : -1.;
				const FVector Other = Rig->Profile->Joint(Left(Side) ? TEXT("upperarm_r") : TEXT("upperarm_l"))->RestGlobal.GetLocation();
				const FVector Aim = Other + FVector(S*6.,19.+S,-17.+S*6.);
				FTransform Goal = Rig->Bone(L.End);
				// Approach around the chest, then settle onto the opposite upper arm.
				Goal.SetLocation(FMath::Lerp(Goal.GetLocation(),Aim,Alpha) + FVector::RightVector * (15.*FMath::Sin(UE_PI*Alpha)));
				const FVector FingersOut = FVector(S,0,-1);
				const FQuat From = FRotationMatrix::MakeFromXY(FingersOut,FVector::RightVector).ToQuat();
				const FQuat To = FRotationMatrix::MakeFromXY(FVector(-S,-.31,-S*.25),FVector::UpVector).ToQuat();
				Goal.SetRotation(FQuat::Slerp(Goal.GetRotation(),To*From.Inverse()*Goal.GetRotation(),Alpha));
				Rig->SetGoal(L,Goal, Rig->Bone(L.Upper).GetLocation()+FVector(21*S,36,-32));
				Rig->SetControlValue(L.Switch(),true,false);
				Rig->SetGrip(Left(Side),.26*Alpha);
			}
			Record(TEXT("embrace"),I,true);
		}
		// Isolate one hand closing over the other forearm. The support arm
		// stays put during approach, compression and release on both sides.
		for (Part Side : Arms)
		{
			const auto& Active = *Rig->Profile->Limb(Side);
			const auto& Support = *Rig->Profile->Limb(MirrorPart(Side));
			const bool bLeft = Left(Side);
			const double S = bLeft ? 1. : -1.;
			const FVector Upper = Rig->Profile->Joint(Support.Upper)->RestGlobal.GetLocation();
			const FVector Lower = Rig->Profile->Joint(Support.Lower)->RestGlobal.GetLocation();
			const FVector Dir = FVector(-.15*S,.22,-1.).GetSafeNormal();
			const FQuat Swing = FQuat::FindBetweenNormals((Lower-Upper).GetSafeNormal(),Dir);
			const FQuat From = FRotationMatrix::MakeFromXY(FVector(S,0,-1),FVector::RightVector).ToQuat();
			const FQuat To = FRotationMatrix::MakeFromXY(FVector(-S,0,0),-FVector::RightVector).ToQuat();
			TArray<TArray<FVector>> Approach;
			for (int32 I = 0; I <= 48; ++I)
			{
				Reset();
				Bend(Support,Swing,FVector::RightVector,102.);
				Rig->Evaluate_AnyThread();
				const int32 J = FMath::Min(I,48-I);
				const double T = FMath::SmoothStep(0.,21.,double(J));
				const FVector Center = FMath::Lerp(Rig->Bone(Support.Lower).GetLocation(),Rig->Bone(Support.End).GetLocation(),.56);
				FTransform Goal = Rig->Bone(Active.End);
				Goal.SetLocation(Center + FVector(8.*S,0.,5.4+11.*(1.-T)));
				Goal.SetRotation(To*From.Inverse()*Goal.GetRotation());
				Rig->SetGoal(Active,Goal,Rig->Bone(Active.Upper).GetLocation()+FVector(21*S,34,-29));
				Rig->SetControlValue(Active.Switch(),true,false);
				Rig->SetGrip(bLeft,.4*FMath::SmoothStep(9.,24.,double(J)));
				Record(bLeft ? TEXT("grasp_l") : TEXT("grasp_r"),I,J%6==0);
				if (I <= 24) Approach.Add(Surface->GetSurface());
				else Repeat(Approach[J]);
			}
		}
		Reset();
		Record(TEXT("release"),0,true);
		Repeat(Neutral);
	}

	void FScanner::Steps()
	{
		Reset();
		const FVector Foot = Rig->Bone(TEXT("foot_r")).GetLocation();
		const FVector Support = Rig->Bone(TEXT("foot_l")).GetLocation();
		for (int32 Height : {0,10,18,25,30})
		{
			Reset();
			Rig->StepHeight->Store(Height);
			Surface->StepHeight->Store(Height);
			Record(TEXT("step"),Height,true);
			const FVector Goal = Foot+FVector::UpVector*Height;
			MaxStepError = FMath::Max3(MaxStepError,10.*FVector::Distance(Rig->Bone(TEXT("foot_r")).GetLocation(),Goal),
				10.*FVector::Distance(Rig->Bone(TEXT("foot_l")).GetLocation(),Support));
			if (!Height) continue;
			const auto& Leg = *Rig->Profile->Limb(Part::RightLeg);
			Rig->Match(Leg,true);
			const FTransform End = Rig->Bone(Leg.End);
			const FVector Origin = Rig->Bone(Leg.Upper).GetLocation();
			const FVector Axis = (Goal-Origin).GetSafeNormal();
			const FVector Pole = Rig->GetControlGlobalTransform(Leg.Pole()).GetLocation();
			for (int32 Degrees : {-35,-15,0,15,35})
			{
				Rig->SetGoal(Leg,End, Origin + FQuat(Axis,FMath::DegreesToRadians(double(Degrees))).RotateVector(Pole-Origin));
				Record(FString::Printf(TEXT("pole_%d"),Height),Degrees);
				MaxOffAxis = FMath::Max(MaxOffAxis,10.*FVector::Distance(Rig->Bone(Leg.End).GetLocation(),Goal));
			}
		}
		Reset();
		Surface->StepHeight->Store(0);
		Record(TEXT("step_release"),0);
		Repeat(Neutral);
	}

	void FScanner::Clips()
	{
		const FString Id = Rig->Profile->Character.ToString();
		for (const FString& Name : {FString(TEXT("Capoeira")),FString(TEXT("TwoHandedSwordDeath"))})
		{
			const FString Path = FString::Printf(TEXT("/Game/SenkaBanren/Demo/Rig/%s/A_%s_%s.A_%s_%s"),*Id,*Id,*Name,*Id,*Name);
			UAnimSequence* Clip = LoadObject<UAnimSequence>(nullptr,*Path);
			if (!Clip) { bOK = false; return; }
			// Keep forward and reverse on the same animation data even on a cold DDC.
			UObject* Pending[] = { Clip };
			FAssetCompilingManager::Get().FinishCompilationForObjects(Pending);
			const int32 Last = FMath::Max(1,2*(Clip->GetNumberOfSampledKeys()-1));
			const double Duration = Clip->GetPlayLength();
			Mesh->SetAnimationMode(EAnimationMode::AnimationSingleNode);
			Mesh->SetAnimation(Clip);
			Mesh->Stop();
			auto At = [&](double T, double Delta)
			{
				Mesh->SetPosition(T,false);
				if (Delta == 0) Mesh->ResetAnimInstanceDynamics(ETeleportType::ResetPhysics);
				Mesh->TickAnimation(Delta,false);
				Mesh->RefreshBoneTransforms();
				Pose = Mesh->GetComponentSpaceTransforms();
			};
			// Compare the unretouched source and post-process at every source frame and half frame.
			Mesh->SetDisablePostProcessBlueprint(true);
			for (int32 I = 0; I <= Last; ++I)
			{
				const double T = I*Duration/Last;
				At(T,0.);
				Layer(Name,I,TEXT("source"),0,T);
			}
			Mesh->SetDisablePostProcessBlueprint(false);
			if (!Mesh->GetPostProcessInstance()) { bOK = false; return; }
			TArray<TArray<FVector>> Forward;
			Forward.Reserve(Last+1);
			for (int32 I = 0; I <= Last; ++I)
			{
				const double T = I*Duration/Last;
				At(T,0.);
				Layer(Name,I,TEXT("swing"),0,T);
				Layer(Name,I,TEXT("live"),3,T);
				Layer(Name,I,TEXT("full"),5,T);
				Forward.Add(Surface->GetSurface());
			}
			for (int32 I = Last; I >= 0; --I)
			{
				const double T = I*Duration/Last;
				At(T,0.);
				Layer(Name,I,TEXT("reverse"),5,T);
				Repeat(Forward[I]);
			}
			FRandomStream Shuffle(28);
			for (int32 J = 0; J < 30; ++J)
			{
				const int32 I = Shuffle.RandRange(0,Last);
				const double T = I*Duration/Last;
				At(T,0.);
				Layer(Name,I,TEXT("seek"),5,T);
				Repeat(Forward[I]);
			}
			for (int32 Rate : {24,60})
			{
				// Clip lengths arrive as floats. A rounding tail must not produce a second
				// last frame or a zero-duration velocity sample.
				const int32 N = FMath::CeilToInt(Duration*Rate - 1.e-4);
				double Prev = 0;
				for (int32 I = 0; I <= N; ++I)
				{
					const double T = I == N ? Duration : I/double(Rate);
					At(T,T-Prev);
					Layer(Name,I,Rate == 24 ? TEXT("play24") : TEXT("play60"),5,T);
					Prev = T;
				}
				if (Name == TEXT("Capoeira"))
				{
					// The first pass starts with cold springs. Carry their actual state
					// across the boundary to separate settling from the repeating seam.
					const auto* Tag = Rate == 24 ? TEXT("loop24") : TEXT("loop60");
					Layer(Name,0,Tag,5,0.);
					Prev = 0.;
					for (int32 I = 1; I <= N; ++I)
					{
						const double T = I == N ? Duration : I/double(Rate);
						At(T,T-Prev);
						Layer(Name,I,Tag,5,T);
						Prev = T;
					}
				}
			}
			UE_LOG(LogTemp,Display,TEXT("PoseLab sampled %s %s %d half-frame positions over %.4f s"),*Id,*Name,Last+1,Duration);
		}
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFullBodySurfaceExportTest, "Plugins.FullBodyRig.Editor.Samples",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FFullBodySurfaceExportTest::RunTest(const FString& Parameters)
{
	using namespace FullBodySampling;
	FString Label;
	if (!FParse::Value(FCommandLine::Get(),TEXT("FullBodySamples="),Label))
	{
		AddInfo(TEXT("Use -FullBodySamples=Label for the full LOD 0 geometry and motion sweep."));
		return true;
	}
	Label = FPaths::MakeValidFileName(Label);
	if (Label.IsEmpty() || Label.Contains(TEXT(".."))) return false;
	UWorld* World = GEditor->GetEditorWorldContext().World();
	if (!World) return false;
	for (const FString& Id : {FString(TEXT("Sphene")),FString(TEXT("Yshtola"))})
	{
		const FString Path = FString::Printf(TEXT("/Game/SenkaBanren/Demo/Rig/%s/SK_%s.SK_%s"),*Id,*Id,*Id);
		auto* Asset = LoadObject<USkeletalMesh>(nullptr,*Path);
		auto* Profile = UFullBodyRigProfile::FindForMesh(Asset);
		if (!TestNotNull(TEXT("Required profile"), Profile)) return false;
		FActorSpawnParameters Spawn;
		Spawn.ObjectFlags = RF_Transient | RF_DuplicateTransient;
		auto* Actor = World->SpawnActor<ASkeletalMeshActor>(Spawn);
		if (!Actor) return false;
		ON_SCOPE_EXIT { World->DestroyActor(Actor); };
		auto* Mesh = Actor->GetSkeletalMeshComponent();
		Mesh->SetDisablePostProcessBlueprint(true);
		Mesh->SetSkeletalMeshAsset(Asset);
		Mesh->SetUpdateAnimationInEditor(true);
		Mesh->RefreshBoneTransforms();
		auto* Surface = NewObject<UFullBodyRigComponent>(Actor, NAME_None, RF_Transient);
		Surface->Profile = Profile;
		Surface->MaxIndentationMm = 7.f;
		Surface->SetupAttachment(Mesh);
		Surface->RegisterComponent();
		if (!TestTrue(TEXT("Bind surface"),Surface->BindSurface(Mesh))) return false;
		auto* Rig = UFullBodyControlRig::Create(Actor, Mesh, Profile, false);
		if (!TestNotNull(TEXT("Sampling rig"), Rig)) return false;
		FScanner Scan(Rig,Surface,Mesh);
		if (!TestTrue(TEXT("Create sample stream"), Scan.Writer.Open(Surface,Mesh,Label))) return false;
		Scan.Reset();
		Scan.Record(TEXT("rest"),0,true);
		Scan.Neutral = Surface->GetSurface();
		if (!FParse::Param(FCommandLine::Get(),TEXT("FullBodyClipsOnly")))
		{
			Scan.Presets();
			Scan.Angles();
			Scan.HandsAndFeet();
			Scan.Steps();
		}
		if (!FParse::Param(FCommandLine::Get(),TEXT("FullBodyPosesOnly"))) Scan.Clips();
		TestTrue(TEXT("Sampled finite poses and LOD 0 vertices"),Scan.bOK && Scan.Writer.Close());
		TestTrue(TEXT("Both feet reach stairs within 0.5 mm"),Scan.MaxStepError <= .5);
		TestTrue(TEXT("Foot locked when moving pole"),Scan.MaxOffAxis <= .5);
		TestTrue(TEXT("Return, jump and release consistent within 0.01 mm"),Scan.MaxRepeatMm < .01);
		AddInfo(FString::Printf(TEXT("PoseLab %s %d samples, step %.6f mm pole %.6f mm repeat %.6f mm over %d poses"),
			*Id,Scan.Writer.Index,Scan.MaxStepError,Scan.MaxOffAxis,Scan.MaxRepeatMm,Scan.ReleaseCount));
		Surface->UnbindSurface();
	}
	return !HasAnyErrors();
}
#endif
