#include "FullBodyRigComponent.h"

void UFullBodyRigComponent::BuildDrape()
{
	using Z = EFullBodyZone;
	const bool bCape = Profile->Zones.Contains(Z::Cape);
	Drape.bCape = bCape;
	if (!bCape && Profile->DrapeStrength <= 0.f) return;
	const double Waist = Profile->Joint(TEXT("pelvis"))->RestGlobal.GetLocation().Z;
	// Welding is local to this constraint graph. Original triangle corners,
	// UV channels, material indices and authored split normals stay separate.
	TMap<FIntVector,int32> Weld;
	TArray<int32> Local;
	Local.Init(INDEX_NONE, Rest.Num());
	for (int32 V = 0; V < Rest.Num(); ++V)
	{
		const Z Zone = Profile->Zones[V];
		const bool bPanel = Zone == Z::Cape || Zone == Z::UpperArmL || Zone == Z::UpperArmR ||
			Zone == Z::ForearmL || Zone == Z::ForearmR;
		if (bCape ? (!bPanel && Zone != Z::Trunk) : (Zone != Z::Skirt)) continue;
		const FVector Key = Rest[V]*1000.;
		const FIntVector Cell(FMath::RoundToInt32(Key.X), FMath::RoundToInt32(Key.Y), FMath::RoundToInt32(Key.Z));
		int32* Owner = Weld.Find(Cell);
		if (!Owner)
		{
			const double Freedom = bCape ? (bPanel ? 1. : 0.) : FMath::SmoothStep(2., 33., Waist-Rest[V].Z);
			Owner = &Weld.Add(Cell,Drape.Points.Add({V,Freedom}));
		}
		Local[V] = *Owner;
		Drape.Corners.Emplace(V,*Owner);
	}

	TSet<FIntVector> Seen;
	TSet<FIntPoint> Linked;
	for (int32 I = 0; I < Indices.Num(); I+=3)
	{
		const int32 A = Local[Indices[I]], B = Local[Indices[I+1]], C = Local[Indices[I+2]];
		const int32 Lo = FMath::Min3(A,B,C), Hi = FMath::Max3(A,B,C);
		if (Lo < 0 || A == B || B == C || A == C) continue;
		const FIntVector Face(Lo,A+B+C-Lo-Hi,Hi);
		if (Seen.Contains(Face) || (Drape.Points[A].Mobility+Drape.Points[B].Mobility+Drape.Points[C].Mobility == 0.)) continue;
		Seen.Add(Face);
		Drape.Faces.Emplace(A,B,C);
		for (int32 J = 0; J < 3; ++J)
		{
			const int32 P = Face[J], Q = Face[(J+1)%3];
			const FIntPoint Edge(FMath::Min(P,Q),FMath::Max(P,Q));
			if (Linked.Contains(Edge)) continue;
			Linked.Add(Edge);
			const double Length = FVector::Distance(Rest[Drape.Points[P].Vertex], Rest[Drape.Points[Q].Vertex]);
			if (Length > .001) Drape.Edges.Add({P,Q,Length});
		}
	}
}

namespace FullBodyRig
{
	struct FClothGuide
	{
		FVector Center;
		double Radius;
	};
}

void UFullBodyRigComponent::SettleDrape()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FullBodyRig_Drape);
	using namespace FullBodyRig;
	const auto& Nodes = Drape.Points;
	if (Drape.bCape)
	{
		// Cape and sleeves have a fixed collar. Resist excessive strain in cloth
		// triangles without changing the skeleton, neckline or hand transforms.
		TArray<FVector> Points;
		Points.Reserve(Nodes.Num());
		for (const auto& N : Nodes) Points.Add(Positions[N.Vertex]);
		for (int32 Iter = 0; Iter < 10; ++Iter)
		{
			for (int32 J = 0; J < Drape.Edges.Num(); ++J)
			{
				const auto& E = Drape.Edges[Iter%2 ? Drape.Edges.Num()-1-J : J];
				const FVector D = Points[E.B]-Points[E.A];
				const double Dist = D.Size();
				const double High = 1.14 * E.RestLength;
				if (Dist < .001 || (Dist <= High && Dist >= .78*E.RestLength)) continue;
				const double U = Nodes[E.A].Mobility, V = Nodes[E.B].Mobility;
				const double Bound = FMath::Clamp(Dist,E.RestLength*.78,High);
				const FVector Move = D * (.78*(Dist-Bound)/(Dist*(.25+U+V)));
				Points[E.A] += Move * U;
				Points[E.B] -= Move * V;
			}
			for (int32 I = 0; I < Nodes.Num(); ++I)
				Points[I] += (Positions[Nodes[I].Vertex]-Points[I])*.035;
		}
		// Only share the correction across split corners. Their authored
		// positions can differ slightly even inside the same weld cell.
		for (int32 I = 0; I < Nodes.Num(); ++I)
			Points[I] -= Positions[Nodes[I].Vertex];
		for (const auto& Pair : Drape.Corners)
			if (Nodes[Pair.Y].Mobility > 0.) Positions[Pair.X] += Points[Pair.Y];
		return;
	}
	const auto& Pelvis = *Profile->Joint(TEXT("pelvis"));
	const FVector Waist = EvaluatedPose[Pelvis.Index].GetLocation();
	const FVector Initial = Pelvis.RestGlobal.GetLocation();
	const FQuat Body = EvaluatedPose[Pelvis.Index].GetRotation() * Pelvis.RestGlobal.GetRotation().Inverse();
	const FVector Side = Body.RotateVector(FVector::ForwardVector).GetSafeNormal2D();
	const double Upright = FMath::SmoothStep(.24,.92,Body.GetAxisZ().Z);
	TArray<FVector> P, Goal;
	P.Reserve(Nodes.Num());
	Goal.Reserve(Nodes.Num());
	double Peak = 0.;
	for (const auto& Point : Nodes)
	{
		const FVector Base = Rest[Point.Vertex]-Initial;
		const FVector Current = Positions[Point.Vertex];
		const FVector Offset = Current-Waist;
		Peak = FMath::Max(Peak, FVector::DistSquared(Offset,Body.RotateVector(Base)));
		const double Flare = Offset.Dot(Side);
		const double Spread = FMath::Max(0.,FMath::Abs(Flare) - FMath::Abs(Base.X) - 3.);
		const double Lift = FMath::Max(0.,Offset.Z - Base.Z - 3.);
		// A long hanging panel can fold at the knee. Keep the authored waist,
		// allowing the free edge to turn down under its own weight.
		const double Hang = FMath::Min(19.,Lift*(.11+.18*Upright));
		FVector Target = Current - Point.Mobility*(Hang*FVector::UpVector + .34*Spread*FMath::Sign(Flare)*Side);
		if (bGarmentFloor) Target.Z = FMath::Max(Target.Z,double(FloorHeightCm));
		P.Add(Target);
		Goal.Add(Target);
	}
	const double Alpha = Profile->DrapeStrength * FMath::SmoothStep(1.,15.,FMath::Sqrt(Peak));
	if (Alpha <= 0.) return;

	// The shin spans several of the low resolution skirt triangles. Test the
	// face interior as well as its corners to catch the boot through a large panel.
	TArray<FClothGuide,TInlineAllocator<40>> Guides;
	TArray<FClothGuide,TInlineAllocator<12>> Soles;
	for (const auto& L : Profile->Limbs)
	{
		if (L.IsArm()) continue;
		const auto& Thigh = *Profile->Joint(L.Upper);
		const auto& Shin = *Profile->Joint(L.Lower);
		const auto& Ankle = *Profile->Joint(L.End);
		const auto& Foot = EvaluatedPose[Ankle.Index];
		const FVector A = EvaluatedPose[Thigh.Index].GetLocation();
		const FVector B = EvaluatedPose[Shin.Index].GetLocation();
		const FVector C = Foot.GetLocation();
		const FQuat CalfTurn = EvaluatedPose[Shin.Index].GetRotation() * Shin.RestGlobal.GetRotation().Inverse();
		const FQuat BootTurn = Foot.GetRotation() * Ankle.RestGlobal.GetRotation().Inverse();
		for (int32 I = 1; I <= 5; ++I)
			Guides.Add({FMath::Lerp(A,B,I/5.),I == 5 ? 5.6 : 8.});
		for (int32 I = 1; I < 7; ++I)
		{
			const double T = I/7.;
			const double Round = FMath::Sin(T*UE_PI);
			Guides.Add({FMath::Lerp(B,C,T) + CalfTurn.RotateVector(FVector(0,-2.3*Round,0)), 4.7+1.35*Round});
		}
		Guides.Add({C+BootTurn.RotateVector(FVector(0,-1,-2)),4.9});
		Guides.Add({C+BootTurn.RotateVector(FVector(0,4,-3)),4.4});
		Guides.Add({C+BootTurn.RotateVector(FVector(0,9,-5)),4.3});
		Guides.Add({C+BootTurn.RotateVector(FVector(0,14,-5)),4.0});
		// The heel and sole extend below the ankle guides, especially as the
		// boot turns over in a deep bend. Sample their load along the foot.
		for (double Y : {-3.,1.,5.,9.,13.,16.})
			Soles.Add({C+BootTurn.RotateVector(FVector(0,Y,-5.)),4.15});
	}

	// Where the skinned cloth is close to a limb, tension must turn around
	// that limb. Pin the contact patch with a smooth falloff. Test interiors
	// as well as vertices so that large triangles cannot slip through a boot.
	TArray<double> Free;
	Free.Init(1.,Nodes.Num());
	TArray<FVector> Support;
	TArray<double> Weight;
	Support.Init(FVector::ZeroVector, Nodes.Num());
	Weight.Init(0., Nodes.Num());
	for (const auto& Face : Drape.Faces)
	{
		const FVector& A = Positions[Nodes[Face.X].Vertex];
		const FVector& B = Positions[Nodes[Face.Y].Vertex];
		const FVector& C = Positions[Nodes[Face.Z].Vertex];
		const FBox FaceBox(A.ComponentMin(B).ComponentMin(C), A.ComponentMax(B).ComponentMax(C));
		double Gap = 21.;
		for (const auto& Guide : Guides)
		{
			if (FaceBox.ComputeSquaredDistanceToPoint(Guide.Center) > FMath::Square(Guide.Radius+Gap)) continue;
			const FVector Hit = FMath::ClosestPointOnTriangleToPoint(Guide.Center,A,B,C);
			Gap = FMath::Min(Gap, FVector::Dist(Guide.Center,Hit)-Guide.Radius);
			if (Gap <= 1.) break;
		}
		const double Freedom = FMath::SmoothStep(1.,21.,Gap);
		for (int32 K = 0; K < 3; ++K) Free[Face[K]] = FMath::Min(Free[Face[K]], Freedom);
		for (const auto& Sole : Soles)
		{
			if (FaceBox.ComputeSquaredDistanceToPoint(Sole.Center) >= FMath::Square(Sole.Radius)) continue;
			const FVector D = FMath::ClosestPointOnTriangleToPoint(Sole.Center,A,B,C)-Sole.Center;
			const double Dist = D.Size();
			if (Dist >= Sole.Radius) continue;
			// A unit normal is unstable as a folded panel crosses the axis.
			// Taper the load to zero there and blend adjacent face responses.
			const double Depth = Sole.Radius-Dist;
			const FVector Load = D*(Depth/FMath::Max(2.75,Dist));
			for (int32 K = 0; K < 3; ++K)
			{
				Support[Face[K]] += Depth*Load;
				Weight[Face[K]] += Depth;
			}
		}
	}
	for (int32 I = 0; I < Nodes.Num(); ++I)
		Support[I] *= Nodes[I].Mobility / (.08+Weight[I]);
	// Solve independently from the current skinned mesh on every call. Inertia
	// stays in the swing node, so a scrub or reverse seek has no hidden history.
	constexpr int32 Iterations = 12;
	for (int32 Iteration = 0; Iteration < Iterations; ++Iteration)
	{
		for (int32 I = 0; I < Nodes.Num(); ++I)
			P[I] += (Goal[I]-P[I])*(.09 + .20*(1.-Nodes[I].Mobility));
		for (int32 I = 0; I < Drape.Edges.Num(); ++I)
		{
			const auto& E = Drape.Edges[Iteration%2 ? Drape.Edges.Num()-1-I : I];
			const double W1 = Nodes[E.A].Mobility, W2 = Nodes[E.B].Mobility;
			const FVector Delta = P[E.B]-P[E.A];
			const double Size = Delta.Size();
			if (Size < .001 || W1+W2 <= 0.) continue;
			const double Slack = FMath::Clamp(Size, E.RestLength*.81, E.RestLength*1.08);
			const FVector Move = Delta * (.65 * (Size-Slack)/(Size*(.3+W1+W2)));
			P[E.A] += Move*W1;
			P[E.B] -= Move*W2;
		}
		for (int32 I = 0; I < Nodes.Num(); ++I)
			P[I] = FMath::Lerp(Positions[Nodes[I].Vertex]+Support[I],P[I],.05 + .95*Free[I]);
		if (bGarmentFloor)
			for (FVector& V : P) V.Z = FMath::Max(V.Z, double(FloorHeightCm));
	}
	for (const auto& Pair : Drape.Corners)
		Positions[Pair.X] = FMath::Lerp(Positions[Pair.X],P[Pair.Y],Alpha);
}
