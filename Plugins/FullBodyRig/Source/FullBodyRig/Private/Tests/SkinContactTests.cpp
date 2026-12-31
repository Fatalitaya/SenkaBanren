#if WITH_DEV_AUTOMATION_TESTS

#include "SkinContact.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SphereComponent.h"
#include "Engine/Engine.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkinContactTest, "Plugins.FullBodyRig.Surface",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSkinContactTest::RunTest(const FString& Parameters)
{
	const TArray<FVector> Rest{ FVector(0, 0, 0), FVector(0, 2, 0), FVector(2, 0, 0) };
	const TArray<uint32> Indices{ 0, 1, 2 };
	TArray<FVector> Points = Rest, Normals;
	FullBodyRig::FSkinSurface Surface{ Rest, Indices, {}, Points, Normals };
	TArray<FFullBodyContact> Contacts;
	FFullBodyContact& Probe = Contacts.AddDefaulted_GetRef();
	Probe.Center = FVector(0, 0, 0.2);
	Probe.Radius = 1;
	Surface.Solve(Contacts, false, 0.5);
	TestEqual(TEXT("Clamp indentation in cm"), Points[0], FVector(0, 0, -0.5));
	TestEqual(TEXT("No contact outside sphere"), Points[1], Rest[1]);
	Points = Rest;
	Probe.Center = FVector(2, 0, 0.2);
	Surface.Solve(Contacts, false, 1);
	TestEqual(TEXT("Previous position recovers"), Points[0], Rest[0]);
	TestEqual(TEXT("Moving contact"), Points[2], FVector(2, 0, -0.8));
	Points = Rest;
	Probe.HalfAxis = FVector(3, 0, 0);
	const TArray<FColor> Colors{ FColor(0, 0, 51), FColor(0, 0, 255), FColor(255, 0, 255) };
	Surface.Materials = Colors;
	Surface.Solve(Contacts, false, 5);
	TestEqual(TEXT("Capsule spans two vertices"), Points[0], FVector(0, 0, -0.8));
	TestEqual(TEXT("Hard vertex stays fixed"), Points[2], Rest[2]);
	Points = Rest;
	Probe.Radius = 2;
	Surface.Solve(Contacts, false, 5);
	TestEqual(TEXT("Blue channel limits displacement"), Points[0], FVector(0, 0, -1));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkinSelfTest, "Plugins.FullBodyRig.SelfContact",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSkinSelfTest::RunTest(const FString& Parameters)
{
	const TArray<uint32> Indices{ 0, 1, 2, 3, 4, 5 };
	TArray<FVector> Points{ FVector(-3, -3, 0), FVector(0, 3, 0), FVector(3, -3, 0),
		FVector(0, 0, -0.4), FVector(1, 0, -0.4), FVector(0, 1, -0.4) };
	TArray<FVector> Rest = Points, Normals;
	FullBodyRig::FSkinSurface Surface{ Rest, Indices, {}, Points, Normals };
	Surface.Solve({}, true, 1);
	TestEqual(TEXT("Adjacent in bind pose"), Points[3], Rest[3]);
	for (int32 V = 3; V < 6; ++V)
	{
		Rest[V].Z = 10;
	}
	Surface.Solve({}, true, 1);
	TestEqual(TEXT("Opposing surface shares penetration"), Points[3], FVector(0, 0, -0.2));

	FJointCorrective Rule;
	Rule.StartDegrees = 0;
	Rule.FullDegrees = 90;
	TestEqual(TEXT("Straight joint"), Rule.Weight(FVector::ZeroVector, FVector(1, 0, 0), FVector(2, 0, 0)), 0.f);
	TestEqual(TEXT("Bent joint"), Rule.Weight(FVector::ZeroVector, FVector(1, 0, 0), FVector(1, 1, 0)), 1.f);
	return true;
}

#if WITH_EDITOR
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSkinBindingTest, "Plugins.FullBodyRig.SkeletalMesh",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FSkinBindingTest::RunTest(const FString& Parameters)
{
	UWorld* World = nullptr;
	for (const FWorldContext& Context : GEngine->GetWorldContexts())
	{
		if (Context.World() && Context.World()->IsGameWorld())
		{
			World = Context.World();
			break;
		}
	}
	USkeletalMesh* Cube = LoadObject<USkeletalMesh>(nullptr, TEXT("/Engine/EngineMeshes/SkeletalCube.SkeletalCube"));
	if (!TestNotNull(TEXT("Game world"), World) || !TestNotNull(TEXT("Engine skeletal cube"), Cube))
	{
		return false;
	}
	AActor* Actor = World->SpawnActor<AActor>();
	USkeletalMeshComponent* Mesh = NewObject<USkeletalMeshComponent>(Actor);
	Actor->SetRootComponent(Mesh);
	Mesh->SetSkeletalMeshAsset(Cube);
	Mesh->RegisterComponent();
	UFullBodyRigComponent* Rig = NewObject<UFullBodyRigComponent>(Actor);
	Rig->bSelfContact = false;
	Rig->RegisterComponent();
	if (TestTrue(TEXT("Bind source"), Rig->BindSurface(Mesh)) &&
		TestTrue(TEXT("Mesh sections"), Rig->GetNumSections() > 0))
	{
		const FProcMeshSection* Section = Rig->GetProcMeshSection(0);
		if (TestTrue(TEXT("Skin vertices"), Section && !Section->ProcVertexBuffer.IsEmpty()))
		{
			const FVector Before = Section->ProcVertexBuffer[0].Position;
			USphereComponent* Probe = NewObject<USphereComponent>(Actor);
			Probe->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Probe->InitSphereRadius(1.f);
			Probe->RegisterComponent();
			Probe->SetWorldLocation(Before + FVector(0, 0, 0.5));
			Rig->ContactShapes.Add(Probe);
			Rig->TickComponent(0.f, LEVELTICK_All, &Rig->PrimaryComponentTick);
			TestEqual(TEXT("Rendered vertex indentation"), Section->ProcVertexBuffer[0].Position, Before - FVector(0, 0, 0.5));
			Probe->SetWorldLocation(Before + FVector(0, 0, 10));
			Rig->TickComponent(0.f, LEVELTICK_All, &Rig->PrimaryComponentTick);
			TestEqual(TEXT("Released vertex"), Section->ProcVertexBuffer[0].Position, Before);
		}
		TestTrue(TEXT("Source hidden while bound"), bool(Mesh->bHiddenInGame));
	}
	Rig->UnbindSurface();
	TestFalse(TEXT("Restore source visibility"), bool(Mesh->bHiddenInGame));
	Actor->Destroy();
	return true;
}
#endif

#endif
