#include "SFullBodyPosePanel.h"

#include "Components/SkeletalMeshComponent.h"
#include "Editor.h"
#include "FullBodyPoseAsset.h"
#include "FullBodyRigAuthoring.h"
#include "FullBodyRigComponent.h"
#include "PropertyCustomizationHelpers.h"
#include "Styling/AppStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SSpinBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SExpandableArea.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSeparator.h"
#include "Widgets/Text/STextBlock.h"

namespace FullBodyPanel
{
	using Part = EFullBodyPart;
	using W = TSharedRef<SWidget>;
	const FLinearColor LeftTint(.16f, .70f, 1.f);
	const FLinearColor RightTint(1.f, .34f, .21f);
	const FLinearColor Accent(1.f, .72f, .28f);
	const FLinearColor Soft(.64f, .67f, .72f);

	const TCHAR* Name(Part P)
	{
		switch (P)
		{
			case Part::Body: return TEXT("躯干");
			case Part::Head: return TEXT("头颈");
			case Part::LeftArm: return TEXT("左臂");
			case Part::RightArm: return TEXT("右臂");
			case Part::LeftHand: return TEXT("左手");
			case Part::RightHand: return TEXT("右手");
			case Part::LeftLeg: return TEXT("左腿");
			case Part::RightLeg: return TEXT("右腿");
			default: return TEXT("全身");
		}
	}

	FLinearColor Tint(Part P) { return P < Part::LeftArm ? Accent : FullBodyRig::Left(P) ? LeftTint : RightTint; }

	W Label(const TCHAR* Title, FLinearColor Color = Soft)
	{
		return SNew(STextBlock).Text(FText::FromString(Title)).ColorAndOpacity(Color).AutoWrapText(true);
	}

	W Button(const TCHAR* Title, TFunction<void()> Action, const TCHAR* Tip = nullptr, bool bPrimary = false)
	{
		return SNew(SButton).Text(FText::FromString(Title)).HAlign(HAlign_Center)
			.ToolTipText(FText::FromString(Tip ? Tip : Title))
			.ButtonStyle(FAppStyle::Get(), bPrimary ? "PrimaryButton" : "Button")
			.ContentPadding(FMargin(4, 4))
			.OnClicked_Lambda([Action]() { Action(); return FReply::Handled(); });
	}

	W Check(const TCHAR* Title, TFunction<bool()> Get, TFunction<void(bool)> Set)
	{
		return SNew(SCheckBox)
			.IsChecked_Lambda([Get] { return Get() ? ECheckBoxState::Checked : ECheckBoxState::Unchecked; })
			.OnCheckStateChanged_Lambda([Set](ECheckBoxState State) { Set(State == ECheckBoxState::Checked); })
			[SNew(STextBlock).Text(FText::FromString(Title))];
	}

	W Row(std::initializer_list<W> Children)
	{
		auto Box = SNew(SHorizontalBox);
		for (auto& Item : Children) Box->AddSlot().FillWidth(1).VAlign(VAlign_Center).Padding(2,0)[Item];
		return Box;
	}

	W Stack(std::initializer_list<W> Children)
	{
		auto Box = SNew(SVerticalBox);
		for (auto& Item : Children) Box->AddSlot().AutoHeight().Padding(0,2)[Item];
		return Box;
	}

	W Heading(const TCHAR* Title)
	{
		return SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().Padding(2,9,8,2)
			[SNew(STextBlock).Text(FText::FromString(Title)).Font(FAppStyle::GetFontStyle("BoldFont"))]
			+ SHorizontalBox::Slot().VAlign(VAlign_Center).Padding(0,7,2,0)[SNew(SSeparator)];
	}
}

using namespace FullBodyPanel;

void SFullBodyPosePanel::Construct(const FArguments&)
{
	auto Display = SNew(STextBlock).Font(FAppStyle::GetFontStyle("BoldFont"))
		.Text_Lambda([this] { return FText::FromString(Session.Status()); }).AutoWrapText(true);
	auto Start = Button(TEXT("开始摆姿"), [this] { Session.Start(Session.Active() ? Session.Mesh.Get() : Session.Selection(), bLayered); },
		TEXT("选中角色后开始。优先使用当前序列，未打开序列时创建新序列。"), true);
	auto Stop = Button(TEXT("退出预览"), [this] { Session.Stop(); }, TEXT("保留已插入的关键帧，恢复角色显示和动画设置。"));
	auto New = Button(TEXT("新建序列"), [this] {
		Session.Stop();
		Session.Message = Session.CreateSequence() ? TEXT("已新建空白序列。") : TEXT("创建失败，请检查内容目录。");
	});
	auto Mode = Check(TEXT("叠加到已有动画"), [this] { return bLayered; }, [this](bool Value) { bLayered = Value; });

	auto Top = Stack({Display, Row({Mode, New}), Row({Start, Stop})});
	auto Groups = Stack({
		Heading(TEXT("身体与部位")),
		Row({GroupButton(Part::All, TEXT("全身")), GroupButton(Part::Body, TEXT("躯干")), GroupButton(Part::Head, TEXT("头颈"))}),
		Row({GroupButton(Part::Body, TEXT("骨盆"), TEXT("pelvis")), GroupButton(Part::Body, TEXT("脊柱"), TEXT("spine_03")),
			GroupButton(Part::Body, TEXT("胸廓"), TEXT("spine_05")), GroupButton(Part::Head, TEXT("头部"), TEXT("head"))}),
		Row({GroupButton(Part::LeftArm, TEXT("左肩带"), TEXT("clavicle_l")), GroupButton(Part::RightArm, TEXT("右肩带"), TEXT("clavicle_r"))}),
		Label(TEXT("W 移动骨盆、末端或极点    E 旋转关节")),
		Heading(TEXT("四肢  ·  匹配切换")),
		Limbs(Part::LeftArm), Limbs(Part::RightArm), Limbs(Part::LeftLeg), Limbs(Part::RightLeg),
		Heading(TEXT("手势")), Hands(), Heading(TEXT("修形与预览")), Layers(),
		Heading(TEXT("姿势库")), Library()
	});
	auto Footer = Stack({
		SNew(SSeparator),
		SNew(STextBlock).ColorAndOpacity(Accent).Text_Lambda([this] {
			if (!Session.Active()) return FText::FromString(TEXT("选择角色 → 开始摆姿 → 拖动控制器"));
			return FText::FromString(FString::Printf(TEXT("当前部位   %s    /    %s"), Name(Session.Group),
				Session.Rig->IsAdditive() ? TEXT("叠加") : TEXT("静止")));
		}),
		SNew(SBox).IsEnabled_Lambda([this] { return Session.Active(); })[Row({
			Button(TEXT("插入当前帧"), [this] { Session.Insert(Session.Group); }, TEXT("只写入当前部位的通道。"), true),
			Button(TEXT("复位部位"), [this] { Session.Edit(TEXT("复位部位"), [this](UFullBodyControlRig& R) { R.ResetPart(Session.Group); }); }),
			Button(TEXT("撤销"), [this] { if (GEditor) GEditor->UndoTransaction(); })
		})],
		SNew(STextBlock).AutoWrapText(true).ColorAndOpacity(Soft).Text_Lambda([this] { return FText::FromString(Session.Message); })
	});
	ChildSlot.Padding(10,8)
	[
		SNew(SBox).MinDesiredWidth(305)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()[Top]
			+ SVerticalBox::Slot().FillHeight(1)
			[SNew(SScrollBox) + SScrollBox::Slot().Padding(0,0,4,8)
				[SNew(SBox).IsEnabled_Lambda([this] { return Session.Active(); })[Groups]]]
			+ SVerticalBox::Slot().AutoHeight()[Footer]
		]
	];
}

void SFullBodyPosePanel::Tick(const FGeometry&, double, float)
{
	Session.Check();
}

SFullBodyPosePanel::Widget SFullBodyPosePanel::GroupButton(Part Region, const TCHAR* Title, FName Joint)
{
	return SNew(SButton).HAlign(HAlign_Center).ContentPadding(FMargin(3,4))
		.ButtonColorAndOpacity_Lambda([this,Region,Joint] {
			return Joint.IsNone() && Session.Group == Region ? FSlateColor(Tint(Region) * .55f) : FSlateColor(FLinearColor::White);
		})
		.OnClicked_Lambda([this,Region,Joint] {
			Session.Select(Region, Joint.IsNone() ? NAME_None : FullBodyRig::FK(Joint));
			return FReply::Handled();
		})
		[SNew(STextBlock).Text(FText::FromString(Title)).ColorAndOpacity(Tint(Region))];
}

SFullBodyPosePanel::Widget SFullBodyPosePanel::Limbs(Part P)
{
	auto Match = SNew(SButton).HAlign(HAlign_Center).ContentPadding(FMargin(3,4))
		.ToolTipText(FText::FromString(TEXT("匹配当前姿势并切换，不插帧。")))
		.OnClicked_Lambda([this,P] { Session.Switch(P, false); return FReply::Handled(); })
		[SNew(STextBlock).Text_Lambda([this,P] {
			if (!Session.Active()) return FText::FromString(TEXT("FK → IK"));
			const auto* L = Session.Rig->Profile->Limb(P);
			return FText::FromString(L && Session.Rig->UsesIK(*L) ? TEXT("IK → FK") : TEXT("FK → IK"));
		})];
	auto Pole = Button(TEXT("极点"), [this,P] {
		if (!Session.Active()) return;
		const auto* L = Session.Rig->Profile->Limb(P);
		if (L && Session.Rig->UsesIK(*L)) Session.Select(P, L->Pole());
		else Session.Message = TEXT("请先切换到 IK，再移动极点。");
	}, TEXT("选择肘向或膝向控制器。"));
	auto Guard = Button(TEXT("插帧切换"), [this,P] { Session.Switch(P, true); }, TEXT("保留上一显示帧的值，在当前帧切换 IK / FK。"));
	// Costume layers can hide the thigh and shoulder controls in the front view.
	const bool bArm = P == Part::LeftArm || P == Part::RightArm;
	auto Pick = [this,P](const TCHAR* Title, int32 Index)
	{
		return SNew(SButton).HAlign(HAlign_Center).ContentPadding(FMargin(3,3))
			.IsEnabled_Lambda([this,P,Index] {
				if (!Session.Active()) return false;
				const auto* L = Session.Rig->Profile->Limb(P);
				return L && (Index >= 2 || !Session.Rig->UsesIK(*L));
			}).OnClicked_Lambda([this,P,Index] {
				if (!Session.Active()) return FReply::Handled();
				const auto* L = Session.Rig->Profile->Limb(P);
				if (!L) return FReply::Handled();
				const FName Joint = Index == 0 ? L->Upper : Index == 1 ? L->Lower : Index == 2 ? L->End :
					(FullBodyRig::Left(P) ? FName(TEXT("ball_l")) : FName(TEXT("ball_r")));
				Session.Select(P, Index == 2 && Session.Rig->UsesIK(*L) ? L->Goal() : FullBodyRig::FK(Joint));
				return FReply::Handled();
			})[SNew(STextBlock).ColorAndOpacity(Tint(P)).Text(FText::FromString(Title))];
	};
	auto Joints = SNew(SBox).Visibility_Lambda([this,P] {
		return Session.Active() && Session.Group == P ? EVisibility::Visible : EVisibility::Collapsed;
	})[bArm ? Row({Pick(TEXT("上臂"),0), Pick(TEXT("前臂"),1), Pick(TEXT("手腕"),2)}) :
		Row({Pick(TEXT("大腿"),0), Pick(TEXT("小腿"),1), Pick(TEXT("脚踝"),2), Pick(TEXT("脚趾"),3)})];
	auto Distance = SNew(STextBlock).AutoWrapText(true).ColorAndOpacity(Accent)
		.Visibility_Lambda([this,P] {
			return Session.Active() && Session.Rig->GetReach().Contains(P) ? EVisibility::Visible : EVisibility::Collapsed;
		})
		.Text_Lambda([this,P] {
			const auto* R = Session.Active() ? Session.Rig->GetReach().Find(P) : nullptr;
			return R ? FText::FromString(FString::Printf(TEXT("%s末端误差  %.2f mm  %s"), Name(P), R->ErrorMm,
				R->bPoleSingular ? TEXT("极点近共线，请侧移") : R->ErrorMm > .5 ? TEXT("超出范围，骨长已锁定") : TEXT(""))) : FText::GetEmpty();
		});
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()[Row({GroupButton(P, Name(P)), Match, Pole, Guard})]
		+ SVerticalBox::Slot().AutoHeight()[Joints]
		+ SVerticalBox::Slot().AutoHeight().Padding(3,0)[Distance];
}

SFullBodyPosePanel::Widget SFullBodyPosePanel::Grip(bool bLeft, FName Finger)
{
	return SNew(SSpinBox<float>).MinValue(-1.f).MaxValue(1.f).MinSliderValue(0.f).MaxSliderValue(1.f)
		.Delta(.01f).MaxFractionalDigits(2)
		.ToolTipText(FText::FromString(TEXT("0 为展开，1 为握拳，输入 -1 取消覆盖。")))
		.Value_Lambda([this,bLeft,Finger] {
			return Session.Active() ? Session.Rig->GetControlValue(FullBodyRig::Grip(bLeft, Finger)).Get<float>() : -1.f;
		})
		.OnBeginSliderMovement_Lambda([this] { Session.BeginGrip(); })
		.OnValueChanged_Lambda([this,bLeft,Finger](float V) { Session.ChangeGrip(bLeft, Finger, V); })
		.OnValueCommitted_Lambda([this,bLeft,Finger](float V, ETextCommit::Type) { Session.ChangeGrip(bLeft, Finger, V); })
		.OnEndSliderMovement_Lambda([this](float) { Session.EndGrip(); });
}

SFullBodyPosePanel::Widget SFullBodyPosePanel::Hands()
{
	auto Side = [this](bool bLeft) -> Widget
	{
		const Part P = bLeft ? Part::LeftHand : Part::RightHand;
		auto Preset = [this,bLeft,P](const TCHAR* Title, float Value)
		{
			return Button(Title, [this,bLeft,P,Value] {
				Session.Select(P);
				Session.Edit(TEXT("套用手势"), [bLeft,Value](UFullBodyControlRig& Rig) { Rig.SetGrip(bLeft, Value); });
			});
		};
		return Row({GroupButton(P, Name(P)), Preset(TEXT("展开"), 0), Preset(TEXT("半握"), .5f),
			Preset(TEXT("握拳"), 1), Preset(TEXT("跟随"), -1)});
	};
	auto Details = SNew(SVerticalBox);
	const TCHAR* Names[] = { TEXT("拇指"), TEXT("食指"), TEXT("中指"), TEXT("无名指"), TEXT("小指") };
	for (int32 I = 0; I < FullBodyRig::Fingers().Num(); ++I)
	{
		const FName F = FullBodyRig::Fingers()[I];
		Details->AddSlot().AutoHeight().Padding(0,2)[Row({Grip(true,F), Label(Names[I]), Grip(false,F)})];
	}
	return Stack({
		Side(true), Side(false),
		Row({Label(TEXT("左手"), LeftTint), Label(TEXT("握紧度")), Label(TEXT("右手"), RightTint)}),
		Row({Grip(true, NAME_None), Label(TEXT("0 至 1")), Grip(false, NAME_None)}),
		SNew(SExpandableArea).InitiallyCollapsed(true).HeaderContent()[Label(TEXT("逐指微调    -1 跟随手势"))].BodyContent()[Details]
	});
}

SFullBodyPosePanel::Widget SFullBodyPosePanel::Layers()
{
	auto Layer = [this](const TCHAR* Title, bool UFullBodyRigComponent::* Flag)
	{
		return Check(Title, [this,Flag] { return Session.Active() && Session.Surface.Get()->*Flag; },
			[this,Flag](bool Value) {
				if (!Session.Active()) return;
				Session.Surface.Get()->*Flag = Value;
				Session.Refresh();
			});
	};
	auto Swing = Check(TEXT("次级运动"), [this] { return Session.Active() && !Session.Mesh->GetDisablePostProcessBlueprint(); },
		[this](bool Value) {
			if (!Session.Active()) return;
			Session.Mesh->SetDisablePostProcessBlueprint(!Value);
			Session.Refresh();
		});
	return Stack({
		Row({Layer(TEXT("辅助骨"), &UFullBodyRigComponent::bHelpers),
			Layer(TEXT("基础修形"), &UFullBodyRigComponent::bBaseCorrectives),
			Layer(TEXT("实时修形"), &UFullBodyRigComponent::bLiveCorrectives)}),
		Row({Layer(TEXT("自接触"), &UFullBodyRigComponent::bSelfContact), Swing,
			Layer(TEXT("地面接触"), &UFullBodyRigComponent::bGarmentFloor)}),
		Layer(TEXT("完整接触检查   ·   关闭时使用流畅编辑"), &UFullBodyRigComponent::bFullInspection)
	});
}

SFullBodyPosePanel::Widget SFullBodyPosePanel::Library()
{
	auto Picker = SNew(SObjectPropertyEntryBox)
		.AllowedClass(UFullBodyPoseAsset::StaticClass()).AllowClear(true).DisplayUseSelected(true)
		.DisplayBrowse(true).DisplayThumbnail(false)
		.ObjectPath_Lambda([this] { return LibraryPose.IsValid() ? LibraryPose->GetPathName() : FString(); })
		.OnObjectChanged_Lambda([this](const FAssetData& Asset) { LibraryPose.Reset(Cast<UFullBodyPoseAsset>(Asset.GetAsset())); });
	auto Info = SNew(STextBlock).ColorAndOpacity(Soft).AutoWrapText(true).Text_Lambda([this] {
		if (!LibraryPose.IsValid()) return FText::FromString(TEXT("从姿势库选择，或保存当前部位。"));
		const Part Target = bMirror ? FullBodyRig::MirrorPart(LibraryPose->Region) : LibraryPose->Region;
		return FText::FromString(FString::Printf(TEXT("%s   ·   %s  →  %s"),
			*LibraryPose->SourceCharacter.ToString(), Name(LibraryPose->Region), Name(Target)));
	});
	auto Mirror = Check(TEXT("镜像"), [this] { return bMirror; }, [this](bool bSet) { bMirror = bSet; });
	auto Blend = SNew(SSpinBox<float>).MinValue(0.f).MaxValue(1.f).Delta(.01f).MaxFractionalDigits(2)
		.Value_Lambda([this] { return Alpha; }).OnValueChanged_Lambda([this](float Value) { Alpha = Value; });
	return Stack({Picker, Info, Row({Mirror, Label(TEXT("混合权重")), Blend}),
		Row({Button(TEXT("保存当前部位"), [this] { SavePose(); }), Button(TEXT("应用姿势"), [this] { ApplyPose(); })})});
}

void SFullBodyPosePanel::SavePose()
{
	if (!Session.Active()) return;
	const FString Base = TEXT("Pose_") + Session.Rig->Profile->Character.ToString() + TEXT("_") +
		StaticEnum<Part>()->GetNameStringByValue(static_cast<int64>(Session.Group));
	LibraryPose.Reset(UFullBodyRigAuthoring::SavePose(Session.Rig.Get(), Session.Group, Base));
	Session.Message = LibraryPose.IsValid() ? TEXT("已保存到 Rig/Poses/") + LibraryPose->GetName() : TEXT("保存失败，请检查写入权限。");
}

void SFullBodyPosePanel::ApplyPose()
{
	if (!Session.Active() || !LibraryPose.IsValid() || Alpha <= 0)
	{
		Session.Message = TEXT("请选择姿势并设置大于零的混合权重。");
		return;
	}
	const Part Target = bMirror ? FullBodyRig::MirrorPart(LibraryPose->Region) : LibraryPose->Region;
	if (Target != Part::All && Session.Group != Part::All && Target != Session.Group)
	{
		Session.Message = FString::Printf(TEXT("请选择%s或全身再应用，其他部位保持不变。"), Name(Target));
		return;
	}
	bool bApplied = false;
	Session.Edit(TEXT("应用姿势"), [this,&bApplied](UFullBodyControlRig& Rig) {
		bApplied = LibraryPose->Apply(&Rig, Session.Group, bMirror, Alpha);
	});
	Session.Message = bApplied ? TEXT("已应用姿势，未插帧。") : TEXT("姿势不适用于所选部位。");
}
