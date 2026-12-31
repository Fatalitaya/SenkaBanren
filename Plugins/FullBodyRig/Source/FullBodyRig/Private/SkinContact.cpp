#include "SkinContact.h"

float FJointCorrective::Weight(const FVector& A, const FVector& B, const FVector& C) const
{
	const FVector Upper = (B - A).GetSafeNormal();
	const FVector Lower = (C - B).GetSafeNormal();
	if (Upper.IsZero() || Lower.IsZero() || StartDegrees >= FullDegrees)
	{
		return 0.f;
	}
	const float Angle = FMath::RadiansToDegrees(FMath::Acos(FVector::DotProduct(Upper, Lower)));
	return FMath::SmoothStep(StartDegrees, FullDegrees, Angle);
}

namespace FullBodyRig
{
	void FSkinSurface::UpdateNormals()
	{
		Normals.Init(FVector::ZeroVector, Positions.Num());
		for (int32 I = 0; I < Indices.Num(); I += 3)
		{
			const int32 A = Indices[I], B = Indices[I + 1], C = Indices[I + 2];
			const FVector Face = FVector::CrossProduct(Positions[C] - Positions[A], Positions[B] - Positions[A]);
			Normals[A] += Face;
			Normals[B] += Face;
			Normals[C] += Face;
		}
		for (FVector& Normal : Normals)
		{
			Normal.Normalize();
		}
	}

	void FSkinSurface::SolveSelfContact(TArray<FVector>& Offsets, double Radius) const
	{
		// Bin vertices rather than triangles. Each triangle queries only its expanded bounds.
		const double CellSize = FMath::Max(2.0 * Radius, 1.0);
		auto Cell = [CellSize](FVector P)
		{
			return FIntVector(FMath::FloorToInt32(P.X / CellSize), FMath::FloorToInt32(P.Y / CellSize),
				FMath::FloorToInt32(P.Z / CellSize));
		};
		TMultiMap<FIntVector, int32> Grid;
		Grid.Reserve(Positions.Num());
		for (int32 V = 0; V < Positions.Num(); ++V)
		{
			Grid.Add(Cell(Positions[V]), V);
		}

		for (int32 I = 0; I < Indices.Num(); I += 3)
		{
			const int32 A = Indices[I], B = Indices[I + 1], C = Indices[I + 2];
			const FVector& P = Positions[A];
			const FVector& Q = Positions[B];
			const FVector& R = Positions[C];
			const FVector N = FVector::CrossProduct(R - P, Q - P).GetSafeNormal();
			if (N.IsZero())
			{
				continue;
			}
			const FIntVector Min = Cell(P.ComponentMin(Q).ComponentMin(R) - FVector(Radius));
			const FIntVector Max = Cell(P.ComponentMax(Q).ComponentMax(R) + FVector(Radius));
			auto TestVertex = [&](int32 V)
			{
				if (V == A || V == B || V == C || FVector::DotProduct(Normals[V], N) >= -0.1)
				{
					return;
				}
				const double Depth = FVector::DotProduct(P - Positions[V], N);
				if (Depth <= 0 || Depth > Radius)
				{
					return;
				}
				const FVector Projected = Positions[V] + Depth * N;
				if (!FMath::ClosestPointOnTriangleToPoint(Projected, P, Q, R).Equals(Projected, 0.01))
				{
					return;
				}
				// Reject local folds and duplicated render vertices at UV seams.
				const FVector RestPoint = FMath::ClosestPointOnTriangleToPoint(Rest[V], Rest[A], Rest[B], Rest[C]);
				if (FVector::DistSquared(RestPoint, Rest[V]) < FMath::Square(Radius))
				{
					return;
				}
				// Both opposing surfaces are sampled. Share penetration between them.
				if (Offsets[V].SizeSquared() < FMath::Square(Depth * 0.5))
				{
					Offsets[V] = N * (Depth * 0.5);
				}
			};
			const FIntVector Span = Max - Min + FIntVector(1);
			if (double(Span.X) * Span.Y * Span.Z > Positions.Num())
			{
				for (int32 V = 0; V < Positions.Num(); ++V)
				{
					TestVertex(V);
				}
				continue;
			}
			for (int32 X = Min.X; X <= Max.X; ++X)
			for (int32 Y = Min.Y; Y <= Max.Y; ++Y)
			for (int32 Z = Min.Z; Z <= Max.Z; ++Z)
			{
				const FIntVector Key(X, Y, Z);
				for (auto It = Grid.CreateConstKeyIterator(Key); It; ++It)
				{
					TestVertex(It.Value());
				}
			}
		}
	}

	void FSkinSurface::Solve(TConstArrayView<FFullBodyContact> Probes, bool bSelfContact, double LimitCm)
	{
		UpdateNormals();
		if (LimitCm <= 0 || (!bSelfContact && Probes.IsEmpty()))
		{
			return;
		}

		TArray<FVector> Offsets;
		Offsets.Init(FVector::ZeroVector, Positions.Num());
		if (bSelfContact)
		{
			SolveSelfContact(Offsets, 2 * LimitCm);
		}
		for (const FFullBodyContact& Probe : Probes)
		{
			if (Probe.Radius <= 0)
			{
				continue;
			}
			const double LengthSq = Probe.HalfAxis.SizeSquared();
			for (int32 V = 0; V < Positions.Num(); ++V)
			{
				const FVector Relative = Positions[V] - Probe.Center;
				const double T = LengthSq > UE_SMALL_NUMBER ?
					FMath::Clamp(FVector::DotProduct(Relative, Probe.HalfAxis) / LengthSq, -1.0, 1.0) : 0;
				const FVector Radial = Relative - Probe.HalfAxis * T;
				const double Depth = Probe.Radius - Radial.Size();
				if (Depth > 0 && FMath::Square(Depth) > Offsets[V].SizeSquared())
				{
					Offsets[V] = Radial.GetSafeNormal(UE_SMALL_NUMBER, -Normals[V]) * Depth;
				}
			}
		}

		// Diffuse along mesh edges only. Hardness reduces travel, toughness spreads the load.
		TArray<FVector> NeighborSum;
		TArray<int32> NeighborCount;
		NeighborSum.Init(FVector::ZeroVector, Positions.Num());
		NeighborCount.Init(0, Positions.Num());
		for (int32 I = 0; I < Indices.Num(); I += 3)
		{
			for (int32 Corner = 0; Corner < 3; ++Corner)
			{
				const int32 A = Indices[I + Corner], B = Indices[I + (Corner + 1) % 3];
				NeighborSum[A] += Offsets[B];
				NeighborSum[B] += Offsets[A];
				++NeighborCount[A];
				++NeighborCount[B];
			}
		}
		for (int32 V = 0; V < Positions.Num(); ++V)
		{
			const FColor Mat = Materials.IsEmpty() ? FColor(0, 0, 255) : Materials[V];
			const double Cap = FMath::Min(LimitCm, 5.0 * Mat.B / 255.0);
			const FVector Mean = NeighborSum[V] / FMath::Max(1, NeighborCount[V]);
			const FVector Offset = FMath::Lerp(Offsets[V], Mean, 0.5 * Mat.G / 255.0);
			Positions[V] += (Offset * (1.0 - Mat.R / 255.0)).GetClampedToMaxSize(Cap);
		}
		UpdateNormals();
	}
}
