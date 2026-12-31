#include "Modules/ModuleManager.h"

#include "AdventurePlayerComponent.h"
#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"
#include "DetailWidgetRow.h"
#include "IDetailCustomization.h"
#include "PropertyEditorModule.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "AdventureToolkitEditor"

namespace
{
	class FAdventureChapterDetails : public IDetailCustomization
	{
	public:
		virtual void CustomizeDetails(IDetailLayoutBuilder& Builder) override
		{
			TArray<TWeakObjectPtr<UObject>> Objects;
			Builder.GetObjectsBeingCustomized(Objects);
			if (Objects.Num() != 1)
			{
				return;
			}
			Script = Cast<UAdventureChapter>(Objects[0].Get());
			Player.Reset(NewObject<UAdventurePlayerComponent>(GetTransientPackage(), NAME_None, RF_Transient));

			const FText Title = LOCTEXT("Preview", "Chapter Preview");
			Builder.EditCategory(TEXT("Preview"), Title, ECategoryPriority::Important)
				.AddCustomRow(Title).WholeRowContent()
				[
					SNew(SVerticalBox)
					+ SVerticalBox::Slot().AutoHeight()
					[
						SNew(SButton)
						.Text(LOCTEXT("Start", "Preview from Entry"))
						.OnClicked(this, &FAdventureChapterDetails::Start)
					]
					+ SVerticalBox::Slot().AutoHeight()
					[
						SAssignNew(Preview, SVerticalBox)
					]
				];
		}

	private:
		TWeakObjectPtr<UAdventureChapter> Script;
		TStrongObjectPtr<UAdventurePlayerComponent> Player;
		TSharedPtr<SVerticalBox> Preview;

		void AddText(const FText& Text)
		{
			Preview->AddSlot().AutoHeight().Padding(2)
			[
				SNew(STextBlock).Text(Text).AutoWrapText(true)
			];
		}

		FReply Start()
		{
			Preview->ClearChildren();
			if (Script.IsValid() && Player->StartChapter(Script.Get()))
			{
				ShowBeat();
			}
			else if (Script.IsValid())
			{
				TArray<FText> Errors;
				Script->ValidateChapter(Errors);
				for (const FText& Error : Errors)
				{
					AddText(Error);
				}
			}
			return FReply::Handled();
		}

		FReply Step(int32 Index)
		{
			Preview->ClearChildren();
			if (Index == INDEX_NONE ? Player->Advance() : Player->Choose(Index))
			{
				ShowBeat();
			}
			else
			{
				AddText(LOCTEXT("Changed", "The chapter changed. Restart the preview."));
			}
			return FReply::Handled();
		}

		void ShowBeat()
		{
			FAdventureBeat Beat;
			if (!Player->GetCurrentBeat(Beat))
			{
				AddText(LOCTEXT("End", "End of chapter"));
				return;
			}
			AddText(FText::FromName(Player->CurrentBeat));
			if (!Beat.Shot.IsNull())
			{
				AddText(FText::FromString(Beat.Shot.ToSoftObjectPath().GetAssetName()));
			}
			if (Beat.Cue != EAdventureCue::None)
			{
				AddText(FText::Format(LOCTEXT("Frame", "Shot frame {0}"), Beat.SequenceFrame));
			}
			if (!Beat.SpeakerName().IsEmpty())
			{
				AddText(Beat.SpeakerName());
			}
			if (!Beat.Emotion.IsNone())
			{
				AddText(FText::FromName(Beat.Emotion));
			}
			AddText(Beat.Line);
			if (Beat.Choices.IsEmpty())
			{
				AddButton(LOCTEXT("Next", "Continue"), INDEX_NONE);
			}
			for (int32 Index = 0; Index < Beat.Choices.Num(); ++Index)
			{
				AddButton(Beat.Choices[Index].Label, Index);
			}
		}

		void AddButton(const FText& Text, int32 Index)
		{
			Preview->AddSlot().AutoHeight().Padding(2)
			[
				SNew(SButton).Text(Text).OnClicked(this, &FAdventureChapterDetails::Step, Index)
			];
		}
	};
}

class FAdventureToolkitEditorModule : public IModuleInterface
{
	virtual void StartupModule() override
	{
		FPropertyEditorModule& Editor = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
		Editor.RegisterCustomClassLayout(UAdventureChapter::StaticClass()->GetFName(),
			FOnGetDetailCustomizationInstance::CreateLambda([] { return MakeShared<FAdventureChapterDetails>(); }));
	}

	virtual void ShutdownModule() override
	{
		if (FPropertyEditorModule* Editor = FModuleManager::GetModulePtr<FPropertyEditorModule>("PropertyEditor"))
		{
			Editor->UnregisterCustomClassLayout(UAdventureChapter::StaticClass()->GetFName());
		}
	}
};

IMPLEMENT_MODULE(FAdventureToolkitEditorModule, AdventureToolkitEditor)

#undef LOCTEXT_NAMESPACE
