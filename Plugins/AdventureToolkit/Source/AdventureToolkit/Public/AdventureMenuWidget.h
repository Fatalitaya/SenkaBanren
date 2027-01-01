#pragma once

#include "Blueprint/UserWidget.h"
#include "AdventureGameMode.h"
#include "AdventureMenuWidget.generated.h"

class UButton;
class UTextBlock;
class UImage;
class USlider;
class UVerticalBox;
class UHorizontalBox;
class UScrollBox;
class UBorder;
class UUniformGridPanel;
class USizeBox;

enum class EAdventureLayout : uint8 { Home, Command, Shortcut, Setting, Save, Route, History };

UCLASS(Abstract, Blueprintable)
class ADVENTURETOOLKIT_API UAdventureControlWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	/** Disable on a complete Designer layout to keep its widget hierarchy. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Adventure|Style")
	bool bUseTemplateLayout = true;

	UPROPERTY(BlueprintReadOnly, Category="Adventure|Widgets", meta=(BindWidget)) TObjectPtr<UButton> Select;
	UPROPERTY(BlueprintReadOnly, Category="Adventure|Widgets", meta=(BindWidget)) TObjectPtr<UTextBlock> Label;
	UPROPERTY(BlueprintReadOnly, Category="Adventure|Widgets", meta=(BindWidget)) TObjectPtr<UTextBlock> Detail;
	UPROPERTY(BlueprintReadOnly, Category="Adventure|Widgets", meta=(BindWidget)) TObjectPtr<UImage> Preview;
	UPROPERTY(BlueprintReadOnly, Category="Adventure|Widgets", meta=(BindWidget)) TObjectPtr<USlider> Volume;
	UPROPERTY(BlueprintReadOnly, Category="Adventure|Widgets", meta=(BindWidget)) TObjectPtr<UButton> Secondary;
	UPROPERTY(BlueprintReadOnly, Category="Adventure|Widgets", meta=(BindWidget)) TObjectPtr<UTextBlock> SecondaryLabel;

	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category="Adventure|Style")
	FSlateColor FocusedTextColor = FSlateColor(FLinearColor(.47f,.94f,1.f));

	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category="Adventure|Style")
	FLinearColor FocusedButtonTint = FLinearColor::White;

	/** Override in the child widget to animate or replace the default selection style. */
	UFUNCTION(BlueprintNativeEvent, Category="Adventure|Style")
	void StyleSelection(bool bSelected);

	virtual void NativeOnInitialized() override;
	void Arrange(EAdventureLayout Layout);
	void SetActive(bool bActive);
	void SetPreview(UTexture2D* Image);
	UPROPERTY(Transient) TObjectPtr<UBorder> ActiveMark;
	UPROPERTY(Transient) TObjectPtr<UBorder> FocusMark;
	UPROPERTY(Transient) TObjectPtr<USizeBox> PreviewBox;
	FSlateColor NormalTextColor;
	FLinearColor NormalButtonTint = FLinearColor::White;

	// Mouse click and keyboard confirmation send 0. Directional adjustments send -1 or +1.
	TFunction<void(int32)> Action;
	TFunction<void()> Extra;
	TFunction<void(float)> Adjust;
	TFunction<void()> FocusItem;
	UFUNCTION() void Click();
	UFUNCTION() void AltClick();
	UFUNCTION() void Changed(float Value);
};

UCLASS(Abstract, Blueprintable)
class ADVENTURETOOLKIT_API UAdventureMenuWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	virtual void NativeOnInitialized() override;
	void LayoutHome(bool bModal, const FString& Hint);
	void FitCards();
	int32 CardColumns = 1;

	/** Use the plugin layout with the bound widgets, or keep the complete Designer layout. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Adventure|Style")
	bool bUseTemplateLayout = true;

	UPROPERTY(Transient) TObjectPtr<UTextBlock> HomeHint;
	UPROPERTY(Transient) TObjectPtr<UScrollBox> HomeScroll;
	UPROPERTY(Transient) TObjectPtr<USizeBox> HomeWidth;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Adventure|Style")
	TSubclassOf<UAdventureControlWidget> ControlClass;

	/** Optional specializations for the toolbar, settings rows and save grid. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Adventure|Style")
	TSubclassOf<UAdventureControlWidget> QuickControlClass;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Adventure|Style")
	TSubclassOf<UAdventureControlWidget> RowClass;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Adventure|Style")
	TSubclassOf<UAdventureControlWidget> SaveCardClass;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Adventure|Style", meta=(ClampMin="1", ClampMax="6"))
	int32 SaveColumns = 2;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Adventure|Style")
	FText TitleOverride;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Adventure|Style")
	FText Subtitle;

	UFUNCTION(BlueprintImplementableEvent, Category="Adventure|Style")
	void OnScreenBuilt(EAdventureScreen PageType);

	UFUNCTION(BlueprintNativeEvent, Category="Adventure|Style")
	FText FormatLabel(const FText& Caption) const;

	/** Optional still background for menus without a 3D title scene. */
	UPROPERTY(BlueprintReadOnly, Category="Adventure|Widgets", meta=(BindWidgetOptional)) TObjectPtr<UImage> Poster;
	UPROPERTY(BlueprintReadOnly, Category="Adventure|Widgets", meta=(BindWidget)) TObjectPtr<UBorder> Shade;
	UPROPERTY(BlueprintReadOnly, Category="Adventure|Widgets", meta=(BindWidget)) TObjectPtr<UBorder> Home;
	UPROPERTY(BlueprintReadOnly, Category="Adventure|Widgets", meta=(BindWidget)) TObjectPtr<UTextBlock> Kicker;
	UPROPERTY(BlueprintReadOnly, Category="Adventure|Widgets", meta=(BindWidget)) TObjectPtr<UTextBlock> Title;
	UPROPERTY(BlueprintReadOnly, Category="Adventure|Widgets", meta=(BindWidget)) TObjectPtr<UVerticalBox> Options;
	UPROPERTY(BlueprintReadOnly, Category="Adventure|Widgets", meta=(BindWidget)) TObjectPtr<UHorizontalBox> QuickBar;
	UPROPERTY(BlueprintReadOnly, Category="Adventure|Widgets", meta=(BindWidget)) TObjectPtr<UBorder> Page;
	UPROPERTY(BlueprintReadOnly, Category="Adventure|Widgets", meta=(BindWidget)) TObjectPtr<UTextBlock> Heading;
	UPROPERTY(BlueprintReadOnly, Category="Adventure|Widgets", meta=(BindWidget)) TObjectPtr<UHorizontalBox> Tabs;
	UPROPERTY(BlueprintReadOnly, Category="Adventure|Widgets", meta=(BindWidget)) TObjectPtr<UScrollBox> Scroll;
	UPROPERTY(BlueprintReadOnly, Category="Adventure|Widgets", meta=(BindWidget)) TObjectPtr<UVerticalBox> Rows;
	UPROPERTY(BlueprintReadOnly, Category="Adventure|Widgets", meta=(BindWidget)) TObjectPtr<UUniformGridPanel> Cards;
	UPROPERTY(BlueprintReadOnly, Category="Adventure|Widgets", meta=(BindWidget)) TObjectPtr<UTextBlock> Notes;
	UPROPERTY(BlueprintReadOnly, Category="Adventure|Widgets", meta=(BindWidget)) TObjectPtr<UHorizontalBox> Footer;
	UPROPERTY(BlueprintReadOnly, Category="Adventure|Widgets", meta=(BindWidget)) TObjectPtr<UBorder> Banner;
	UPROPERTY(BlueprintReadOnly, Category="Adventure|Widgets", meta=(BindWidget)) TObjectPtr<UTextBlock> Message;
};
