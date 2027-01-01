#pragma once

#include "Brushes/SlateColorBrush.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Widgets/SLeafWidget.h"

/** All text and font data is prepared on the game thread before MoviePlayer takes the widget. */
class SAdventureLoadingScreen final : public SLeafWidget
{
public:
	SLATE_BEGIN_ARGS(SAdventureLoadingScreen) {}
	SLATE_END_ARGS()

	void Construct(const FArguments&, const FText& ChapterTitle, const FText& LoadingText);
	virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D::ZeroVector; }
	virtual int32 OnPaint(const FPaintArgs& Args, const FGeometry& Geometry, const FSlateRect& CullingRect,
		FSlateWindowElementList& Elements, int32 Layer, const FWidgetStyle& Style, bool bParentEnabled) const override;

private:
	struct FLabel
	{
		FString Text;
		FSlateFontInfo Font;
		FVector2f Size;
	};

	FLabel Title, Status;
	double StartTime = 0;
	const FSlateColorBrush Pixel{FLinearColor::White};
	const FSlateRoundedBoxBrush Disc{FLinearColor::White};
};
