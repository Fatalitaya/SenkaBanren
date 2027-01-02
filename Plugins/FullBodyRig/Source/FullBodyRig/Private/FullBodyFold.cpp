#include "FullBodyRigComponent.h"

void UFullBodyRigComponent::BuildFolds()
{
	using Z = EFullBodyZone;
	for (const FFullBodyLimb& L : Profile->Limbs)
	{
		if (L.FoldLimitMm <= 0) continue;
		const bool Left = FullBodyRig::Left(L.Part);
		const Z Upper = L.IsArm() ? (Left ? Z::UpperArmL : Z::UpperArmR) : (Left ? Z::ThighL : Z::ThighR);
		const Z Lower = L.IsArm() ? (Left ? Z::ForearmL : Z::ForearmR) : (Left ? Z::CalfL : Z::CalfR);
		const FVector A = Profile->Joint(L.Upper)->RestGlobal.GetLocation();
		const FVector B = Profile->Joint(L.Lower)->RestGlobal.GetLocation();
		const FVector C = Profile->Joint(L.End)->RestGlobal.GetLocation();
		const FVector Axis = ((A-B).GetSafeNormal()+(B-C).GetSafeNormal()).GetSafeNormal();
		FFoldMesh& Fold = Folds.AddDefaulted_GetRef();
		Fold.Part = L.Part;
		TArray<int32> Local;
		Local.Init(INDEX_NONE, Rest.Num());
		for (int32 V = 0; V < Rest.Num(); ++V)
		{
			if (Profile->Zones[V] != Upper && Profile->Zones[V] != Lower) continue;
			const double Along = Axis.Dot(Rest[V]-B);
			if (FMath::Abs(Along) > .43*L.Length) continue;
			Local[V] = Fold.Vertices.Add(V);
			Fold.Along.Add(float(Along));
		}
		for (int32 I = 0; I < Indices.Num(); I += 3)
		{
			const FIntVector Face(Local[Indices[I]], Local[Indices[I+1]], Local[Indices[I+2]]);
			if (Face.GetMin() >= 0) Fold.Triangles.Add(Face);
		}
	}
}

namespace FullBodyRig
{
	// Project both inner surfaces onto the angle bisector. Store the actual opposing
	// depths, including the boot and sleeve, instead of using a fixed angle trigger.
	struct FFoldField
	{
		// Subpixel coverage matters at the edge of a sleeve. An entire row can
		// otherwise gain or lose all pressure on a sub-degree change of flexion.
		static constexpr int32 Resolution = 3, Width = 32*Resolution+1, Height = 39*Resolution+1;
		static constexpr int32 Radius = 2*Resolution;
		struct FCell
		{
			double Upper = BIG_NUMBER, Lower = -BIG_NUMBER;
			double Overlap() const { return FMath::Max(0., Lower-Upper); }
		};
		TArray<FCell> Field;
		double Pressure[Height]{};
		FFoldField() { Field.SetNum(Height*Width); }

		void Add(const FVector& A, const FVector& B, const FVector& C, bool bUpper)
		{
			const FVector U = B-A, V = C-A;
			const double Determinant = U.X*V.Y - V.X*U.Y;
			if (FMath::Abs(Determinant) < 1.e-6) return;
			const int32 X0 = FMath::Max(0,FMath::CeilToInt32(FMath::Min3(A.X,B.X,C.X)));
			const int32 X1 = FMath::Min(Width-1,FMath::FloorToInt32(FMath::Max3(A.X,B.X,C.X)));
			const int32 Y0 = FMath::Max(0,FMath::CeilToInt32(FMath::Min3(A.Y,B.Y,C.Y)));
			const int32 Y1 = FMath::Min(Height-1,FMath::FloorToInt32(FMath::Max3(A.Y,B.Y,C.Y)));
			for (int32 Y = Y0; Y <= Y1; ++Y)
			for (int32 X = X0; X <= X1; ++X)
			{
				const double S = ((X-A.X)*V.Y-(Y-A.Y)*V.X)/Determinant;
				const double T = ((Y-A.Y)*U.X-(X-A.X)*U.Y)/Determinant;
				if (FMath::Min(S,T) < -1.e-6 || S+T > 1.000001) continue;
				const double Z = A.Z+U.Z*S+V.Z*T;
				FCell& Cell = Field[Y*Width+X];
				if (bUpper) Cell.Upper = FMath::Min(Z,Cell.Upper);
				else Cell.Lower = FMath::Max(Z,Cell.Lower);
			}
		}

		bool Resolve()
		{
			bool bTouches = false;
			for (int32 Y = 0; Y < Height; ++Y)
			{
				for (int32 X = 0; X < Width; ++X)
					Pressure[Y] = FMath::Max(Pressure[Y],Field[Y*Width+X].Overlap());
				bTouches |= Pressure[Y] > 0.;
			}
			return bTouches;
		}

		double Depth(const FVector& V, double Sign) const
		{
			const int32 X0 = FMath::FloorToInt32(V.X), Y0 = FMath::FloorToInt32(V.Y);
			double Sum = 0.;
			for (int32 Y = FMath::Max(0,Y0+1-Radius); Y <= FMath::Min(Y0+Radius,Height-1); ++Y)
			for (int32 X = FMath::Max(0,X0+1-Radius); X <= FMath::Min(X0+Radius,Width-1); ++X)
			{
				const auto& Cell = Field[Y*Width+X];
				const double D = Cell.Overlap();
				if (D <= 0.) continue;
				// Split travel at the common interface, with no positive clearance.
				const double Mid = FMath::Clamp(.5*(Cell.Upper+Cell.Lower),-.65,.65);
				const double Target = FMath::Clamp(Mid,Cell.Upper,Cell.Lower);
				const double W = (Radius-FMath::Abs(V.X-X)) * (Radius-FMath::Abs(V.Y-Y));
				Sum += W * FMath::Clamp((Target-V.Z)*Sign,0.,D);
			}
			return Sum/(Radius*Radius*Radius*Radius);
		}

		double Row(double Y) const
		{
			if (Y < 0 || Y >= Height-1) return 0.;
			const int32 I = FMath::FloorToInt32(Y);
			double Total = 0.;
			for (int32 J = FMath::Max(0,I+1-Radius); J <= FMath::Min(I+Radius,Height-1); ++J)
				Total += Pressure[J] * (Radius - FMath::Abs(Y-J));
			return Total/(Radius*Radius);
		}
	};
}

void UFullBodyRigComponent::SolveFolds()
{
	TRACE_CPUPROFILER_EVENT_SCOPE(FullBodyRig_FoldContact);
	using FullBodyRig::FFoldField;
	TArray<FVector> Local;
	for (const FFoldMesh& Fold : Folds)
	{
		const auto& L = *Profile->Limb(Fold.Part);
		auto Joint = [&](FName Bone) { return EvaluatedPose[Profile->Joint(Bone)->Index].GetLocation(); };
		const FVector Pivot = Joint(L.Lower);
		const FVector Up = (Joint(L.Upper)-Pivot).GetSafeNormal(), Down = (Joint(L.End)-Pivot).GetSafeNormal();
		const double Alignment = Up.Dot(Down);
		if (Alignment < -.58) continue;
		const FVector Rise = (Up+Down).GetSafeNormal();
		const FVector Normal = (Up-Down).GetSafeNormal();
		const FVector Across = Rise.Cross(Normal);
		if (Across.IsNearlyZero()) continue;
		const double Size = L.Length * .009 / FFoldField::Resolution;
		FFoldField Contact;
		Local.Reset(Fold.Vertices.Num());
		for (int32 V : Fold.Vertices)
		{
			const FVector D = Positions[V]-Pivot;
			Local.Emplace(Across.Dot(D)/Size + FFoldField::Width/2, Rise.Dot(D)/Size, Normal.Dot(D));
		}
		for (FIntVector Face : Fold.Triangles)
		{
			const double Side = Fold.Along[Face.X]+Fold.Along[Face.Y]+Fold.Along[Face.Z];
			Contact.Add(Local[Face.X],Local[Face.Y],Local[Face.Z],Side>0.);
		}
		if (!Contact.Resolve()) continue;
		const double Weight = FMath::SmoothStep(-.58,-.2,Alignment);
		const double Limit = L.FoldLimitMm * .1;
		for (int32 I = 0; I < Local.Num(); ++I)
		{
			const FVector P = Local[I];
			const double Row = Contact.Row(P.Y);
			if (Row <= 0.) continue;
			const double RiseDistance = P.Y / FFoldField::Resolution;
			const double Fade = FMath::SmoothStep(.5,4.,RiseDistance) * (1.-FMath::SmoothStep(31.,39.,RiseDistance)) * Weight;
			const double Sign = Fold.Along[I] > 0 ? 1. : -1.;
			const double Depth = FMath::Min(Limit, Contact.Depth(P,Sign));
			const double X = (P.X-FFoldField::Width/2)/FFoldField::Resolution;
			// Displaced tissue spreads along the sides of the crease. Leave the
			// outside of the kneecap/elbow and the full bone transforms untouched.
			const double Lateral = FMath::Clamp(X/6.,-1.,1.) * FMath::Min(Limit,Row*.5) * L.FoldSpread;
			Positions[Fold.Vertices[I]] += (Normal*(Depth*Sign) + Across*Lateral) * Fade;
		}
	}
}
