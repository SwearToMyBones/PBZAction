#include "Monitor/SCombatMonitorPanel.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemInterface.h"
#include "Attributes/CombatAttributeSet.h"
#include "Combo/CombatComboComponent.h"
#include "Input/CombatInputResolverComponent.h"
#include "Editor.h"
#include "EngineUtils.h"
#include "Styling/AppStyle.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSeparator.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/Notifications/SProgressBar.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "PBZCombatMonitor"

const FName SCombatMonitorPanel::TabId(TEXT("PBZCombatMonitor"));

namespace
{
	UAbilitySystemComponent* ResolveActorASC(AActor* Actor)
	{
		if (!Actor) return nullptr;
		if (IAbilitySystemInterface* ASI = Cast<IAbilitySystemInterface>(Actor))
		{
			if (UAbilitySystemComponent* ASC = ASI->GetAbilitySystemComponent())
			{
				return ASC;
			}
		}
		return Actor->FindComponentByClass<UAbilitySystemComponent>();
	}
}

void SCombatMonitorPanel::Construct(const FArguments& InArgs)
{
	ChildSlot
	[
		SNew(SBorder)
		.Padding(8.0f)
		.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot().FillWidth(1.0f).VAlign(VAlign_Center)
				[
					SNew(STextBlock)
					.Font(FCoreStyle::GetDefaultFontStyle("Bold", 11))
					.Text(LOCTEXT("MonitorTitle", "PBZ Combat Monitor · GAS 战斗运行时实时监视器"))
				]
				+ SHorizontalBox::Slot().AutoWidth()
				[
					SNew(SButton)
					.Text(LOCTEXT("RefreshActorsBtn", "刷新角色列表"))
					.OnClicked_Lambda([this]() { RefreshMonitorSnapshot(); return FReply::Handled(); })
				]
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6)
			[
				SAssignNew(ActorButtonsHost, SVerticalBox)
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 6) [ SNew(SSeparator) ]
			+ SVerticalBox::Slot().FillHeight(1.0f)
			[
				SNew(SScrollBox)
				+ SScrollBox::Slot()
				[
					SAssignNew(SnapshotBodyHost, SVerticalBox)
				]
			]
		]
	];

	RefreshMonitorSnapshot();
}

void SCombatMonitorPanel::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
	RefreshAccumulator += InDeltaTime;
	if (RefreshAccumulator >= 0.1f)
	{
		RefreshAccumulator = 0.0f;
		RefreshMonitorSnapshot();
	}
}

void SCombatMonitorPanel::GatherCombatActors(TArray<TWeakObjectPtr<AActor>>& OutActors) const
{
	OutActors.Reset();
	if (!GEditor || !GEditor->PlayWorld)
	{
		return;
	}
	for (TActorIterator<AActor> It(GEditor->PlayWorld); It; ++It)
	{
		AActor* A = *It;
		if (!IsValid(A)) continue;
		if (A->FindComponentByClass<UCombatComboComponent>() || A->FindComponentByClass<UCombatInputResolverComponent>())
		{
			OutActors.Add(A);
		}
	}
}

void SCombatMonitorPanel::SelectActorByIndex(int32 Index)
{
	if (CachedActors.IsValidIndex(Index))
	{
		SelectedActor = CachedActors[Index];
		TransitionLog.Reset();
		LastLoggedTransitionTime = -100.0;
		RefreshMonitorSnapshot();
	}
}

void SCombatMonitorPanel::RefreshMonitorSnapshot()
{
	if (!ActorButtonsHost.IsValid() || !SnapshotBodyHost.IsValid())
	{
		return;
	}

	GatherCombatActors(CachedActors);
	if (!SelectedActor.IsValid() && CachedActors.Num() > 0)
	{
		SelectedActor = CachedActors[0];
	}

	ActorButtonsHost->ClearChildren();
	SnapshotBodyHost->ClearChildren();

	const FSlateFontInfo BoldFont = FCoreStyle::GetDefaultFontStyle("Bold", 9);
	const FSlateFontInfo SmallFont = FCoreStyle::GetDefaultFontStyle("Regular", 9);

	if (CachedActors.IsEmpty())
	{
		SnapshotBodyHost->AddSlot().AutoHeight().Padding(4.0f)
		[
			SNew(SBorder)
			.Padding(10.0f)
			.BorderImage(FAppStyle::GetBrush("WhiteBrush"))
			.BorderBackgroundColor(FLinearColor(0.11f, 0.12f, 0.15f, 1.0f))
			[
				SNew(STextBlock)
				.Font(SmallFont)
				.AutoWrapText(true)
				.Text(LOCTEXT("MonitorIdle", "当前未处于 PIE 运行状态。\n点击运行游戏（PIE）后，本面板将自动发现场景内全部挂载 PBZCombat 的角色（主角、训练木桩、敌人），实时显示生命/架势条、输入仲裁意图、连招状态机、开放窗口、ASC GameplayTags 与连招跳转历史。"))
			]
		];
		return;
	}

	// 角色切换按钮行
	TSharedRef<SWrapBox> PickerWrap = SNew(SWrapBox).UseAllottedSize(true);
	for (int32 i = 0; i < CachedActors.Num(); ++i)
	{
		AActor* A = CachedActors[i].Get();
		const bool bSel = (A == SelectedActor.Get());
		PickerWrap->AddSlot().Padding(2.0f)
		[
			SNew(SButton)
			.ButtonColorAndOpacity(bSel ? FLinearColor(0.20f, 0.56f, 0.80f, 1.0f) : FLinearColor(0.20f, 0.22f, 0.26f, 1.0f))
			.OnClicked_Lambda([this, i]() { SelectActorByIndex(i); return FReply::Handled(); })
			[
				SNew(STextBlock)
				.Font(BoldFont)
				.ColorAndOpacity(FLinearColor::White)
				.Text(FText::FromString(GetNameSafe(A)))
			]
		];
	}
	ActorButtonsHost->AddSlot().AutoHeight() [ PickerWrap ];

	AActor* Target = SelectedActor.Get();
	if (!Target)
	{
		return;
	}

	UAbilitySystemComponent* ASC = ResolveActorASC(Target);
	const UCombatAttributeSet* Attrs = ASC ? ASC->GetSet<UCombatAttributeSet>() : nullptr;
	const UCombatInputResolverComponent* InputComp = Target->FindComponentByClass<UCombatInputResolverComponent>();
	const UCombatComboComponent* ComboComp = Target->FindComponentByClass<UCombatComboComponent>();

	// 1. 生命与架势进度条
	if (Attrs)
	{
		const float HP = Attrs->GetHealth();
		const float MaxHP = FMath::Max(1.0f, Attrs->GetMaxHealth());
		const float Pos = Attrs->GetPosture();
		const float MaxPos = FMath::Max(1.0f, Attrs->GetMaxPosture());

		SnapshotBodyHost->AddSlot().AutoHeight().Padding(0, 2)
		[
			SNew(STextBlock).Font(BoldFont).Text(FText::FromString(FString::Printf(TEXT("生命 Health: %.1f / %.1f"), HP, MaxHP)))
		];
		SnapshotBodyHost->AddSlot().AutoHeight().Padding(0, 2, 0, 6)
		[
			SNew(SBox).HeightOverride(12.0f)
			[
				SNew(SProgressBar).Percent(HP / MaxHP).FillColorAndOpacity(FLinearColor(0.88f, 0.26f, 0.26f, 1.0f))
			]
		];
		SnapshotBodyHost->AddSlot().AutoHeight().Padding(0, 2)
		[
			SNew(STextBlock).Font(BoldFont).Text(FText::FromString(FString::Printf(TEXT("架势 Posture: %.1f / %.1f"), Pos, MaxPos)))
		];
		SnapshotBodyHost->AddSlot().AutoHeight().Padding(0, 2, 0, 8)
		[
			SNew(SBox).HeightOverride(12.0f)
			[
				SNew(SProgressBar).Percent(Pos / MaxPos).FillColorAndOpacity(FLinearColor(0.95f, 0.74f, 0.22f, 1.0f))
			]
		];
	}

	// 2. 第 1 层 Input Resolver + 第 2 层 Combo 状态机
	if (InputComp)
	{
		SnapshotBodyHost->AddSlot().AutoHeight().Padding(0, 2)
		[
			SNew(STextBlock).Font(SmallFont).ColorAndOpacity(FLinearColor(0.68f, 0.88f, 1.0f, 1.0f))
			.Text(FText::FromString(TEXT("最近仲裁意图 (Intent): ") + InputComp->GetLastResolvedIntent().ToString()))
		];
	}

	if (ComboComp)
	{
		SnapshotBodyHost->AddSlot().AutoHeight().Padding(0, 2)
		[
			SNew(STextBlock).Font(BoldFont).ColorAndOpacity(FLinearColor(0.36f, 0.94f, 0.68f, 1.0f))
			.Text(FText::FromString(TEXT("当前连招节点: ") + ComboComp->GetCurrentComboTag().ToString()))
		];
		SnapshotBodyHost->AddSlot().AutoHeight().Padding(0, 2)
		[
			SNew(STextBlock).Font(SmallFont)
			.Text(FText::FromString(TEXT("当前激活技能: ") + ComboComp->GetActiveAbilityTag().ToString()))
		];
		SnapshotBodyHost->AddSlot().AutoHeight().Padding(0, 2)
		[
			SNew(STextBlock).Font(SmallFont).ColorAndOpacity(FLinearColor(0.96f, 0.84f, 0.44f, 1.0f))
			.Text(FText::FromString(TEXT("预输入缓冲: ") + (ComboComp->GetBufferedIntentTag().IsValid() ? ComboComp->GetBufferedIntentTag().ToString() : TEXT("无"))))
		];
		SnapshotBodyHost->AddSlot().AutoHeight().Padding(0, 2, 0, 6)
		[
			SNew(STextBlock).Font(SmallFont).AutoWrapText(true).ColorAndOpacity(FLinearColor(0.55f, 0.92f, 0.86f, 1.0f))
			.Text(FText::FromString(TEXT("当前开放窗口: ") + (ComboComp->GetActiveWindowTags().IsEmpty() ? TEXT("无") : ComboComp->GetActiveWindowTags().ToStringSimple())))
		];

		// 记录跳转历史
		const double TrTime = ComboComp->GetLastTransitionTimeSeconds();
		if (TrTime > LastLoggedTransitionTime + 0.001 && ComboComp->GetLastTransitionToTag().IsValid())
		{
			LastLoggedTransitionTime = TrTime;
			TransitionLog.Insert(FString::Printf(TEXT("[%.2fs] %s  --(%s)-->  %s"),
				TrTime,
				*ComboComp->GetLastTransitionFromTag().ToString(),
				*ComboComp->GetLastTransitionTriggerTag().ToString(),
				*ComboComp->GetLastTransitionToTag().ToString()), 0);
			if (TransitionLog.Num() > 16)
			{
				TransitionLog.SetNum(16);
			}
		}
	}

	// 3. ASC 全部激活 GameplayTags
	if (ASC)
	{
		FGameplayTagContainer OwnedTags;
		ASC->GetOwnedGameplayTags(OwnedTags);
		SnapshotBodyHost->AddSlot().AutoHeight().Padding(0, 4) [ SNew(SSeparator) ];
		SnapshotBodyHost->AddSlot().AutoHeight().Padding(0, 2)
		[
			SNew(STextBlock).Font(BoldFont).Text(FText::FromString(FString::Printf(TEXT("ASC 实时标签 (%d):"), OwnedTags.Num())))
		];
		SnapshotBodyHost->AddSlot().AutoHeight().Padding(4, 2)
		[
			SNew(STextBlock).Font(SmallFont).AutoWrapText(true).ColorAndOpacity(FLinearColor(0.80f, 0.84f, 0.90f, 1.0f))
			.Text(FText::FromString(OwnedTags.IsEmpty() ? TEXT("<空>") : OwnedTags.ToStringSimple()))
		];
	}

	// 4. 最近连招跳转历史
	if (!TransitionLog.IsEmpty())
	{
		SnapshotBodyHost->AddSlot().AutoHeight().Padding(0, 4) [ SNew(SSeparator) ];
		SnapshotBodyHost->AddSlot().AutoHeight().Padding(0, 2)
		[
			SNew(STextBlock).Font(BoldFont).Text(LOCTEXT("TrHistLbl", "最近连招跳转流水:"))
		];
		for (const FString& Line : TransitionLog)
		{
			SnapshotBodyHost->AddSlot().AutoHeight().Padding(4, 1)
			[
				SNew(STextBlock).Font(SmallFont).ColorAndOpacity(FLinearColor(0.95f, 0.88f, 0.68f, 1.0f)).Text(FText::FromString(Line))
			];
		}
	}
}

#undef LOCTEXT_NAMESPACE
