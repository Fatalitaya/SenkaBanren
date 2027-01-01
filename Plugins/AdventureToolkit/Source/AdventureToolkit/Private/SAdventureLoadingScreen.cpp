#include "SAdventureLoadingScreen.h"

#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"

void SAdventureLoadingScreen::Construct(const FArguments&, const FText& ChapterTitle, const FText& LoadingText)
{
	const auto Measure = FSlateApplication::Get().GetRenderer()->GetFontMeasureService();
	auto Label = [&](const FText& Text, int32 Size)
	{
		const auto Font = FCoreStyle::GetDefaultFontStyle("Regular", Size);
		return FLabel{Text.ToString(), Font, FVector2f(Measure->Measure(Text, Font))};
	};
	Title = Label(ChapterTitle, 34);
	Status = Label(LoadingText, 24);
	StartTime = FPlatformTime::Seconds();
	ForceVolatile(true);
}

int32 SAdventureLoadingScreen::OnPaint(const FPaintArgs&, const FGeometry& Geometry, const FSlateRect&,
	FSlateWindowElementList& Elements, int32 Layer, const FWidgetStyle&, bool) const
{
	const FVector2f Size = Geometry.GetLocalSize();
	if (Size.X <= 0 || Size.Y <= 0) return Layer;
	const float Time = float(FPlatformTime::Seconds() - StartTime);
	const float Scale = Size.Y / 1000.f;
	const float Edge = Size.X / (2 * Scale);
	const auto Effects = ESlateDrawEffect::NoPixelSnapping;
	auto Color = [](uint32 RGB, float Opacity = 1.f)
	{
		return FLinearColor::FromSRGBColor(FColor(0xff000000 | RGB)).CopyWithNewOpacity(Opacity);
	};
	auto Position = [&](float X, float Y) { return FVector2f((Edge + X) * Scale, Y * Scale); };
	auto Box = [&](float X, float Y, float W, float H, const FSlateBrush& Brush, FLinearColor Tint)
	{
		const auto Rect = Geometry.ToPaintGeometry(FVector2f(W,H) * Scale, FSlateLayoutTransform(Position(X,Y)));
		FSlateDrawElement::MakeBox(Elements, Layer, Rect, &Brush, Effects, Tint);
	};
	auto Circle = [&](float X, float Y, float Radius, FLinearColor Tint)
	{
		Box(X - Radius, Y - Radius, Radius * 2, Radius * 2, Disc, Tint);
	};

	// Use height-relative units so the horizon stays level and the sun stays round on wide displays.
	FSlateDrawElement::MakeGradient(Elements, Layer++, Geometry.ToPaintGeometry(), {
		{FVector2f(0, 0), Color(0x080f21)}, {FVector2f(0, 290 * Scale), Color(0x28455d)},
		{FVector2f(0, 440 * Scale), Color(0xb57976)}, {FVector2f(0, 460 * Scale), Color(0xf9b088)},
		{FVector2f(0, 460 * Scale), Color(0x38536b)}, {FVector2f(0, 620 * Scale), Color(0x10273a)},
		{FVector2f(0, Size.Y), Color(0x050e1a)}}, Orient_Horizontal);
	for (int32 I = 1; I <= 110; ++I)
	{
		const float X = Edge * ((I * 997 % 239) / 119.f - 1);
		Circle(X, 20.f + (I * I * 17) % 329, 1.2f, Color(0xe0f8ff, .45f + .3f * FMath::Sin(Time + I)));
	}
	for (float Radius = 160; Radius > 64; Radius -= 4)
		Circle(0, 334, Radius, Color(0xffc696, .022f));
	Circle(0, 334, 64, Color(0xffdfaf));
	const FSlateRoundedBoxBrush Orbit(FLinearColor::Transparent, Color(0xffedd6, .42f), 1.2f * Scale);
	Box(-103, 231, 206, 206, Orbit, FLinearColor::Transparent);
	const float XLight = 103 * FMath::Sin(Time * 1.6f);
	const float YLight = 334 - 103 * FMath::Cos(Time * 1.6f);
	Circle(XLight, YLight, 12, Color(0xa8f4ff, .18f));
	Circle(XLight, YLight, 5, Color(0xe0fbff));

	for (int32 I = 1; I < 240; ++I)
	{
		const float Depth = (I * I * 23 % 251) / 251.f;
		const float X = Edge * FMath::Sin(I * 41.3f) + 11 * FMath::Sin(Time + I);
		Box(X, 462 + 215 * Depth * Depth, 7 + 35 * Depth, .8f + Depth, Pixel, Color(0xbde5ed, .16f * (1 - Depth)));
	}
	for (int32 I = 0; I < 100; ++I)
	{
		const float Phase = 3 * Time + I * 12.71f;
		const float X = (13 + I * .42f) * FMath::Sin(Phase * .4f);
		const float Length = 32 + 25 * FMath::Cos(Phase);
		Box(X - Length, 462 + I * 1.85f, 2 * Length, 1.5f, Pixel, Color(0xffd29e, .72f * (1 - I * .01f)));
	}
	// Keep the chapter, status and indeterminate indicator together, below the moving water.
	auto DrawLabel = [&](const FLabel& Label, float Y, float Height, FLinearColor Tint)
	{
		if (Label.Text.IsEmpty()) return;
		const float Fit = FMath::Min3(Scale, Size.X * .85f / FMath::Max(1.f, Label.Size.X),
			Height * Scale / FMath::Max(1.f, Label.Size.Y));
		const FSlateLayoutTransform Layout(Fit, Position(0, Y) - Label.Size * (Fit * .5f));
		FSlateDrawElement::MakeText(Elements, Layer, Geometry.ToPaintGeometry(Label.Size, Layout),
			Label.Text, Label.Font, ESlateDrawEffect::None, Tint);
	};
	const bool bBoth = !Title.Text.IsEmpty() && !Status.Text.IsEmpty();
	DrawLabel(Title, bBoth ? 746 : 795, 94, Color(0xf0f6fd));
	DrawLabel(Status, bBoth ? 833 : 795, 68, Color(0xb2eafe));
	for (int32 I = -1; I <= 1; ++I)
	{
		const float Pulse = .5f + .5f * FMath::Cos(Time * 5 - I * 1.3f);
		Circle(I * 20.f, bBoth ? 896 : 862, 3.f + Pulse * 1.6f, Color(0x91ebff, .35f + Pulse * .65f));
	}
	return Layer;
}
