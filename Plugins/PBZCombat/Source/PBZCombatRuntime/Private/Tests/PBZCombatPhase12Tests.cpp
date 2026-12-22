#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "CombatTags.h"
#include "NativeGameplayTags.h"
#include "Attributes/CombatAttributeSet.h"
#include "Attributes/CombatDamageGameplayEffect.h"
#include "Input/CombatInputConfig.h"
#include "Input/CombatInputResolverComponent.h"
#include "Data/CombatAbilityDefinition.h"
#include "Combo/CombatComboConfig.h"
#include "Combo/CombatComboComponent.h"
#include "Abilities/CombatGameplayAbility.h"
#include "AbilitySystemComponent.h"
#include "Engine/DataTable.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"

namespace PBZCombatTestTags
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Node_AttackA, "CombatCombo.Node.Test.AttackA");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Node_AttackAA, "CombatCombo.Node.Test.AttackAA");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Node_AttackAB, "CombatCombo.Node.Test.AttackAB");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Node_AirAttackA, "CombatCombo.Node.Test.AirAttackA");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Node_Broken, "CombatCombo.Node.Test.BrokenTarget");

	UE_DEFINE_GAMEPLAY_TAG_STATIC(Ability_AttackA, "CombatCombo.Ability.Test.AttackA");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Ability_AttackAA, "CombatCombo.Ability.Test.AttackAA");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Ability_AttackAB, "CombatCombo.Ability.Test.AttackAB");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Ability_AirAttackA, "CombatCombo.Ability.Test.AirAttackA");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Ability_Dodge, "CombatCombo.Ability.Test.Dodge");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Ability_GuardBreak, "CombatCombo.Ability.Test.GuardBreak");
}

namespace
{
	struct FScopedTestWorld
	{
		UWorld* World = nullptr;

		FScopedTestWorld()
		{
			World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("PBZCombatTestWorld"));
			if (World)
			{
				World->InitializeActorsForPlay(FURL());
				World->BeginPlay();
			}
		}

		~FScopedTestWorld()
		{
			if (World)
			{
				World->DestroyWorld(false);
				World = nullptr;
			}
		}
	};

	UCombatAbilityDefinition* MakeTestAbilityDef(UObject* Outer, FGameplayTag AbilityTag, float Duration = 1.0f)
	{
		UCombatAbilityDefinition* Def = NewObject<UCombatAbilityDefinition>(Outer);
		Def->AbilityTag = AbilityTag;
		Def->AbilityClass = UCombatGameplayAbility::StaticClass();
		Def->DurationOverride = Duration;
		return Def;
	}
}

// ============================================================================
// 测试 1：阶段 1 输入意图仲裁（同帧优先级防穿透、按住抑制、组合键窗口）
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPBZCombatInputResolverTest,
	"PBZCombat.Phase1.InputResolverArbitration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPBZCombatInputResolverTest::RunTest(const FString& Parameters)
{
	UCombatInputConfig* Config = NewObject<UCombatInputConfig>(GetTransientPackage());

	// Light (Priority 100, non-repeating)
	FCombatInputIntentConfig LightRule;
	LightRule.SourceInputTag = PBZCombatTags::Input_Source_Light;
	LightRule.TriggerEvent = ECombatInputTriggerEvent::Started;
	LightRule.InputIntentTag = PBZCombatTags::Input_Intent_Light;
	LightRule.Priority = 100;
	LightRule.bAllowRepeatedWhileHeld = false;
	Config->InputIntentConfigs.Add(LightRule);

	// Heavy (Priority 110)
	FCombatInputIntentConfig HeavyRule;
	HeavyRule.SourceInputTag = PBZCombatTags::Input_Source_Heavy;
	HeavyRule.TriggerEvent = ECombatInputTriggerEvent::Started;
	HeavyRule.InputIntentTag = PBZCombatTags::Input_Intent_Heavy;
	HeavyRule.Priority = 110;
	HeavyRule.bAllowRepeatedWhileHeld = false;
	Config->InputIntentConfigs.Add(HeavyRule);

	// Dodge (Priority 150)
	FCombatInputIntentConfig DodgeRule;
	DodgeRule.SourceInputTag = PBZCombatTags::Input_Source_Dodge;
	DodgeRule.TriggerEvent = ECombatInputTriggerEvent::Started;
	DodgeRule.InputIntentTag = PBZCombatTags::Input_Intent_Dodge;
	DodgeRule.Priority = 150;
	DodgeRule.bAllowRepeatedWhileHeld = false;
	Config->InputIntentConfigs.Add(DodgeRule);

	// Chord Light + Heavy within 0.08s (Priority 250)
	FCombatInputCombinationConfig ChordRule;
	ChordRule.RequiredSourceTags = { PBZCombatTags::Input_Source_Light, PBZCombatTags::Input_Source_Heavy };
	ChordRule.MaxChordWindowSeconds = 0.08f;
	ChordRule.OutputIntentTag = PBZCombatTags::Input_Intent_LightHeavy;
	ChordRule.Priority = 250;
	Config->InputCombinationConfigs.Add(ChordRule);

	UCombatInputResolverComponent* Resolver = NewObject<UCombatInputResolverComponent>(GetTransientPackage());
	Resolver->InputConfig = Config;
	Resolver->bAutoForwardToComboComponent = false;

	// 1) 同帧同时按下 Light (100) 和 Dodge (150) -> 只输出最高优先级 Dodge
	Resolver->NotifySourceInput(PBZCombatTags::Input_Source_Light, ECombatInputTriggerEvent::Started);
	Resolver->NotifySourceInput(PBZCombatTags::Input_Source_Dodge, ECombatInputTriggerEvent::Started);
	const FGameplayTag Winner1 = Resolver->FlushPendingIntents();
	TestEqual(TEXT("Same-frame Light+Dodge should resolve to Dodge"), Winner1, FGameplayTag(PBZCombatTags::Input_Intent_Dodge));
	TestTrue(TEXT("Light should be tracked as held"), Resolver->IsSourceInputHeld(PBZCombatTags::Input_Source_Light));

	// 2) 未松开 Light 时再次触发 Started（非连发规则）应被抑制
	Resolver->NotifySourceInput(PBZCombatTags::Input_Source_Light, ECombatInputTriggerEvent::Started);
	TestFalse(TEXT("Held non-repeating Light should not re-fire"), Resolver->FlushPendingIntents().IsValid());

	// 释放 Light 与 Dodge
	Resolver->NotifySourceInput(PBZCombatTags::Input_Source_Light, ECombatInputTriggerEvent::Completed);
	Resolver->NotifySourceInput(PBZCombatTags::Input_Source_Dodge, ECombatInputTriggerEvent::Completed);
	TestFalse(TEXT("Light should no longer be held after Completed"), Resolver->IsSourceInputHeld(PBZCombatTags::Input_Source_Light));

	// 3) 组合键窗口内按下 Light + Heavy (间隔 0.04s <= 0.08s) -> 胜出 LightHeavy (250)
	Resolver->NotifySourceInput(PBZCombatTags::Input_Source_Light, ECombatInputTriggerEvent::Started);
	Resolver->AdvanceManualClock(0.04);
	Resolver->NotifySourceInput(PBZCombatTags::Input_Source_Heavy, ECombatInputTriggerEvent::Started);
	const FGameplayTag WinnerChord = Resolver->FlushPendingIntents();
	TestEqual(TEXT("Light+Heavy within 40ms should resolve to chord intent"), WinnerChord, FGameplayTag(PBZCombatTags::Input_Intent_LightHeavy));

	// 释放后测超时组合键 (间隔 0.15s > 0.08s) -> 仅输出单键 Heavy
	Resolver->NotifySourceInput(PBZCombatTags::Input_Source_Light, ECombatInputTriggerEvent::Completed);
	Resolver->NotifySourceInput(PBZCombatTags::Input_Source_Heavy, ECombatInputTriggerEvent::Completed);
	Resolver->AdvanceManualClock(0.10);
	Resolver->NotifySourceInput(PBZCombatTags::Input_Source_Light, ECombatInputTriggerEvent::Started);
	Resolver->FlushPendingIntents(); // 消费单键 Light
	Resolver->AdvanceManualClock(0.15);
	Resolver->NotifySourceInput(PBZCombatTags::Input_Source_Heavy, ECombatInputTriggerEvent::Started);
	const FGameplayTag WinnerLateHeavy = Resolver->FlushPendingIntents();
	TestEqual(TEXT("Heavy after expired chord window should resolve to Heavy"), WinnerLateHeavy, FGameplayTag(PBZCombatTags::Input_Intent_Heavy));

	return true;
}

// ============================================================================
// 测试 2：阶段 1 生命/架势属性集与统一伤害结算 GE + 破防/死亡事件
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPBZCombatAttributeSetTest,
	"PBZCombat.Phase1.AttributeSetHealthAndPosture",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPBZCombatAttributeSetTest::RunTest(const FString& Parameters)
{
	FScopedTestWorld TestWorld;
	TestNotNull(TEXT("TestWorld created"), TestWorld.World);
	if (!TestWorld.World)
	{
		return false;
	}

	AActor* Dummy = TestWorld.World->SpawnActor<AActor>();
	UAbilitySystemComponent* ASC = NewObject<UAbilitySystemComponent>(Dummy);
	ASC->RegisterComponent();
	UCombatAttributeSet* Attrs = NewObject<UCombatAttributeSet>(Dummy);
	ASC->AddAttributeSetSubobject(Attrs);
	ASC->InitAbilityActorInfo(Dummy, Dummy);

	int32 GuardBreakEvents = 0;
	int32 DeathEvents = 0;
	ASC->GenericGameplayEventCallbacks.FindOrAdd(PBZCombatTags::Event_GuardBreak).AddLambda(
		[&](const FGameplayEventData*) { ++GuardBreakEvents; });
	ASC->GenericGameplayEventCallbacks.FindOrAdd(PBZCombatTags::Event_Death).AddLambda(
		[&](const FGameplayEventData*) { ++DeathEvents; });

	TestEqual(TEXT("Initial Health is 100"), Attrs->GetHealth(), 100.f);
	TestEqual(TEXT("Initial Posture is 100"), Attrs->GetPosture(), 100.f);

	// 第一击：25 生命伤害 + 40 架势伤害
	TestTrue(TEXT("Apply first hit GE"),
		UCombatDamageGameplayEffect::ApplyCombatDamage(ASC, ASC, 25.f, 40.f, Dummy));
	TestEqual(TEXT("Health reduced to 75"), Attrs->GetHealth(), 75.f);
	TestEqual(TEXT("Posture reduced to 60"), Attrs->GetPosture(), 60.f);
	TestEqual(TEXT("No GuardBreak yet"), GuardBreakEvents, 0);

	// 第二击：10 生命伤害 + 70 架势伤害 -> 架势归零触发破防
	TestTrue(TEXT("Apply posture-breaking hit GE"),
		UCombatDamageGameplayEffect::ApplyCombatDamage(ASC, ASC, 10.f, 70.f, Dummy));
	TestEqual(TEXT("Health reduced to 65"), Attrs->GetHealth(), 65.f);
	TestEqual(TEXT("Posture clamped to 0"), Attrs->GetPosture(), 0.f);
	TestEqual(TEXT("GuardBreak event fired exactly once"), GuardBreakEvents, 1);

	// 第三击：致命伤害 -> 生命归零触发死亡事件
	TestTrue(TEXT("Apply lethal hit GE"),
		UCombatDamageGameplayEffect::ApplyCombatDamage(ASC, ASC, 999.f, 0.f, Dummy));
	TestEqual(TEXT("Health clamped to 0"), Attrs->GetHealth(), 0.f);
	TestEqual(TEXT("Death event fired exactly once"), DeathEvents, 1);

	return true;
}

// ============================================================================
// 测试 3：阶段 2 连招状态机、预输入缓冲、窗口门控、空中分支、闪避/移动取消与破防反应
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPBZCombatComboStateMachineTest,
	"PBZCombat.Phase2.ComboStateMachineAndBuffer",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPBZCombatComboStateMachineTest::RunTest(const FString& Parameters)
{
	FScopedTestWorld TestWorld;
	TestNotNull(TEXT("TestWorld created"), TestWorld.World);
	if (!TestWorld.World)
	{
		return false;
	}

	AActor* Fighter = TestWorld.World->SpawnActor<AActor>();
	UAbilitySystemComponent* ASC = NewObject<UAbilitySystemComponent>(Fighter);
	ASC->RegisterComponent();
	UCombatAttributeSet* Attrs = NewObject<UCombatAttributeSet>(Fighter);
	ASC->AddAttributeSetSubobject(Attrs);
	ASC->InitAbilityActorInfo(Fighter, Fighter);

	// 构建输入配置
	UCombatInputConfig* InputCfg = NewObject<UCombatInputConfig>(Fighter);
	auto AddIntentRule = [&](FGameplayTag Src, FGameplayTag Intent, int32 Prio)
	{
		FCombatInputIntentConfig R;
		R.SourceInputTag = Src;
		R.TriggerEvent = ECombatInputTriggerEvent::Started;
		R.InputIntentTag = Intent;
		R.Priority = Prio;
		InputCfg->InputIntentConfigs.Add(R);
	};
	AddIntentRule(PBZCombatTags::Input_Source_Light, PBZCombatTags::Input_Intent_Light, 100);
	AddIntentRule(PBZCombatTags::Input_Source_Heavy, PBZCombatTags::Input_Intent_Heavy, 110);
	AddIntentRule(PBZCombatTags::Input_Source_Dodge, PBZCombatTags::Input_Intent_Dodge, 150);

	UCombatInputResolverComponent* InputResolver = NewObject<UCombatInputResolverComponent>(Fighter);
	InputResolver->InputConfig = InputCfg;
	InputResolver->RegisterComponent();

	// 构建技能注册表 DA_AbilityRegistry
	UCombatAbilityRegistry* Registry = NewObject<UCombatAbilityRegistry>(Fighter);
	auto RegisterAbility = [&](FGameplayTag Tag) -> UCombatAbilityDefinition*
	{
		UCombatAbilityDefinition* Def = MakeTestAbilityDef(Registry, Tag, 1.0f);
		FCombatAbilityRegistryEntry E;
		E.AbilityTag = Tag;
		E.AbilityDefinition = Def;
		Registry->Entries.Add(E);
		return Def;
	};
	RegisterAbility(PBZCombatTestTags::Ability_AttackA);
	RegisterAbility(PBZCombatTestTags::Ability_AttackAA);
	RegisterAbility(PBZCombatTestTags::Ability_AttackAB);
	RegisterAbility(PBZCombatTestTags::Ability_AirAttackA);
	RegisterAbility(PBZCombatTestTags::Ability_Dodge);
	RegisterAbility(PBZCombatTestTags::Ability_GuardBreak);

	// 构建连招状态表 DT_ComboDefinitions
	UDataTable* NodesDT = NewObject<UDataTable>(Fighter);
	NodesDT->RowStruct = FCombatComboNodeRow::StaticStruct();

	// Row 1: Entry -> Light (ground -> AttackA prio 100; in-air without AirAttackUsed -> AirAttackA prio 200)
	{
		FCombatComboNodeRow EntryRow;
		EntryRow.ComboTag = PBZCombatTags::Combo_Node_Entry;

		FCombatComboTransition ToGroundA;
		ToGroundA.TriggerInputIntentTag = PBZCombatTags::Input_Intent_Light;
		ToGroundA.TargetComboTag = PBZCombatTestTags::Node_AttackA;
		ToGroundA.TransitionPriority = 100;
		EntryRow.Transitions.Add(ToGroundA);

		FCombatComboTransition ToAirA;
		ToAirA.TriggerInputIntentTag = PBZCombatTags::Input_Intent_Light;
		ToAirA.TargetComboTag = PBZCombatTestTags::Node_AirAttackA;
		ToAirA.RequiredSourceTags.AddTag(PBZCombatTags::State_InAir);
		ToAirA.BlockedSourceTags.AddTag(PBZCombatTags::State_AirAttackUsed);
		ToAirA.TransitionPriority = 200;
		EntryRow.Transitions.Add(ToAirA);

		NodesDT->AddRow(TEXT("Entry"), EntryRow);
	}

	// Row 2: AttackA -> (ComboWindow + Light) -> AttackAA
	{
		FCombatComboNodeRow RowA;
		RowA.ComboTag = PBZCombatTestTags::Node_AttackA;
		RowA.AbilityTag = PBZCombatTestTags::Ability_AttackA;

		FCombatComboTransition ToAA;
		ToAA.TriggerInputIntentTag = PBZCombatTags::Input_Intent_Light;
		ToAA.TargetComboTag = PBZCombatTestTags::Node_AttackAA;
		ToAA.RequiredWindowTags.AddTag(PBZCombatTags::Combo_Window_Combo);
		RowA.Transitions.Add(ToAA);

		NodesDT->AddRow(TEXT("Attack_A"), RowA);
	}

	// Row 3: AttackAA -> (ComboWindow + Heavy) -> AttackAB
	{
		FCombatComboNodeRow RowAA;
		RowAA.ComboTag = PBZCombatTestTags::Node_AttackAA;
		RowAA.AbilityTag = PBZCombatTestTags::Ability_AttackAA;

		FCombatComboTransition ToAB;
		ToAB.TriggerInputIntentTag = PBZCombatTags::Input_Intent_Heavy;
		ToAB.TargetComboTag = PBZCombatTestTags::Node_AttackAB;
		ToAB.RequiredWindowTags.AddTag(PBZCombatTags::Combo_Window_Combo);
		RowAA.Transitions.Add(ToAB);

		NodesDT->AddRow(TEXT("Attack_AA"), RowAA);
	}

	// Row 4: AttackAB (终结技)
	{
		FCombatComboNodeRow RowAB;
		RowAB.ComboTag = PBZCombatTestTags::Node_AttackAB;
		RowAB.AbilityTag = PBZCombatTestTags::Ability_AttackAB;
		NodesDT->AddRow(TEXT("Attack_AB"), RowAB);
	}

	// Row 5: AirAttackA (空中攻击)
	{
		FCombatComboNodeRow RowAirA;
		RowAirA.ComboTag = PBZCombatTestTags::Node_AirAttackA;
		RowAirA.AbilityTag = PBZCombatTestTags::Ability_AirAttackA;
		NodesDT->AddRow(TEXT("AirAttack_A"), RowAirA);
	}

	// 构建连招总配置 DA_Combo_Default + 全局/反应技能栏
	UCombatComboConfig* ComboCfg = NewObject<UCombatComboConfig>(Fighter);
	ComboCfg->NodesTable = NodesDT;
	ComboCfg->AbilityRegistry = Registry;
	ComboCfg->EntryComboTag = PBZCombatTags::Combo_Node_Entry;
	ComboCfg->PreinputWindowTag = PBZCombatTags::Combo_Window_Preinput;
	ComboCfg->InputBufferSeconds = 0.3f;

	// 全局主动技能：Dodge（空闲可随时放；出招中需 DodgeCancelWindow 才能打断）
	{
		FCombatGlobalAbilityEntry DodgeEntry;
		DodgeEntry.DisplayName = FText::FromString(TEXT("闪避"));
		DodgeEntry.Kind = ECombatGlobalAbilityKind::Active;
		DodgeEntry.AbilityTag = PBZCombatTestTags::Ability_Dodge;
		DodgeEntry.TriggerIntentTag = PBZCombatTags::Input_Intent_Dodge;
		DodgeEntry.bCanInterruptCombo = true;
		DodgeEntry.InterruptRequiredWindowTags.AddTag(PBZCombatTags::Combo_Window_DodgeCancel);
		DodgeEntry.Priority = 200;
		ComboCfg->GlobalAbilities.Add(DodgeEntry);
	}

	// 全局反应技能：GuardBreak（由 Combat.Event.GuardBreak 触发，无需窗口任意帧打断！）
	{
		FCombatGlobalAbilityEntry BreakEntry;
		BreakEntry.DisplayName = FText::FromString(TEXT("破防"));
		BreakEntry.Kind = ECombatGlobalAbilityKind::Reaction;
		BreakEntry.AbilityTag = PBZCombatTestTags::Ability_GuardBreak;
		BreakEntry.TriggerEventTag = PBZCombatTags::Event_GuardBreak;
		BreakEntry.bCanInterruptCombo = true;
		BreakEntry.Priority = 300;
		ComboCfg->GlobalAbilities.Add(BreakEntry);
	}

	// 验证配置校验器（正常情况应 0 错误）
	TArray<FString> ValidationErrors;
	TestTrue(TEXT("Valid ComboConfig should pass validation"), ComboCfg->ValidateComboConfig(ValidationErrors));
	TestEqual(TEXT("Validation error count should be 0"), ValidationErrors.Num(), 0);

	// 挂载并初始化 ComboComponent
	UCombatComboComponent* Combo = NewObject<UCombatComboComponent>(Fighter);
	Combo->ComboConfig = ComboCfg;
	Combo->RegisterComponent();
	TestTrue(TEXT("InitializeWithASC succeeds"), Combo->InitializeWithASC(ASC));
	TestEqual(TEXT("Initial node is Entry"), Combo->GetCurrentComboTag(), FGameplayTag(PBZCombatTags::Combo_Node_Entry));

	// 1) 端到端输入流：InputResolver(Light) -> ComboComponent -> 激活 AttackA
	InputResolver->NotifySourceInput(PBZCombatTags::Input_Source_Light, ECombatInputTriggerEvent::Started);
	InputResolver->FlushPendingIntents();
	InputResolver->NotifySourceInput(PBZCombatTags::Input_Source_Light, ECombatInputTriggerEvent::Completed);
	TestEqual(TEXT("First Light enters AttackA"), Combo->GetCurrentComboTag(), FGameplayTag(PBZCombatTestTags::Node_AttackA));
	TestEqual(TEXT("Active ability is AttackA"), Combo->GetActiveAbilityTag(), FGameplayTag(PBZCombatTestTags::Ability_AttackA));
	TestTrue(TEXT("ASC owns Combat.State.Active"), ASC->HasMatchingGameplayTag(PBZCombatTags::State_Active));

	// 2) 未开任何窗口时按 Light -> 不得提前跳到 AttackAA，且不写入缓存
	InputResolver->NotifySourceInput(PBZCombatTags::Input_Source_Light, ECombatInputTriggerEvent::Started);
	InputResolver->FlushPendingIntents();
	InputResolver->NotifySourceInput(PBZCombatTags::Input_Source_Light, ECombatInputTriggerEvent::Completed);
	TestEqual(TEXT("Still in AttackA when ComboWindow closed"), Combo->GetCurrentComboTag(), FGameplayTag(PBZCombatTestTags::Node_AttackA));
	TestFalse(TEXT("Buffer empty when PreinputWindow closed"), Combo->GetBufferedIntentTag().IsValid());

	// 3) 开启 PreinputWindow -> 按 Light 存入缓存 -> 开启 ComboWindow 瞬间自动消费跳到 AttackAA！
	Combo->OpenWindow(PBZCombatTags::Combo_Window_Preinput);
	InputResolver->NotifySourceInput(PBZCombatTags::Input_Source_Light, ECombatInputTriggerEvent::Started);
	InputResolver->FlushPendingIntents();
	InputResolver->NotifySourceInput(PBZCombatTags::Input_Source_Light, ECombatInputTriggerEvent::Completed);
	TestEqual(TEXT("Light buffered during PreinputWindow"), Combo->GetBufferedIntentTag(), FGameplayTag(PBZCombatTags::Input_Intent_Light));
	TestEqual(TEXT("Still in AttackA before ComboWindow opens"), Combo->GetCurrentComboTag(), FGameplayTag(PBZCombatTestTags::Node_AttackA));

	Combo->OpenWindow(PBZCombatTags::Combo_Window_Combo);
	TestEqual(TEXT("Buffered Light auto-fired into AttackAA on ComboWindow open"), Combo->GetCurrentComboTag(), FGameplayTag(PBZCombatTestTags::Node_AttackAA));
	TestFalse(TEXT("Buffer cleared after consumption"), Combo->GetBufferedIntentTag().IsValid());

	// 4) AttackAA 中开 ComboWindow 并按 Heavy -> 派生至 AttackAB
	Combo->OpenWindow(PBZCombatTags::Combo_Window_Combo);
	InputResolver->NotifySourceInput(PBZCombatTags::Input_Source_Heavy, ECombatInputTriggerEvent::Started);
	InputResolver->FlushPendingIntents();
	InputResolver->NotifySourceInput(PBZCombatTags::Input_Source_Heavy, ECombatInputTriggerEvent::Completed);
	TestEqual(TEXT("Heavy in AttackAA transitions to AttackAB"), Combo->GetCurrentComboTag(), FGameplayTag(PBZCombatTestTags::Node_AttackAB));

	// 5) 全局闪避取消：未开 DodgeCancelWindow 时拦截；开启后立即打断 AttackAB 切入 Dodge
	InputResolver->NotifySourceInput(PBZCombatTags::Input_Source_Dodge, ECombatInputTriggerEvent::Started);
	InputResolver->FlushPendingIntents();
	InputResolver->NotifySourceInput(PBZCombatTags::Input_Source_Dodge, ECombatInputTriggerEvent::Completed);
	TestEqual(TEXT("Dodge blocked before DodgeCancelWindow"), Combo->GetActiveAbilityTag(), FGameplayTag(PBZCombatTestTags::Ability_AttackAB));

	Combo->OpenWindow(PBZCombatTags::Combo_Window_DodgeCancel);
	InputResolver->NotifySourceInput(PBZCombatTags::Input_Source_Dodge, ECombatInputTriggerEvent::Started);
	InputResolver->FlushPendingIntents();
	InputResolver->NotifySourceInput(PBZCombatTags::Input_Source_Dodge, ECombatInputTriggerEvent::Completed);
	TestEqual(TEXT("Dodge cancels AttackAB when DodgeCancelWindow open"), Combo->GetActiveAbilityTag(), FGameplayTag(PBZCombatTestTags::Ability_Dodge));

	// 6) 移动取消：开 MovingCancelWindow -> NotifyMoveCancelInput 立即收招回 Entry
	Combo->OpenWindow(PBZCombatTags::Combo_Window_MovingCancel);
	TestTrue(TEXT("Move cancel succeeds during MovingCancelWindow"), Combo->NotifyMoveCancelInput());
	TestFalse(TEXT("No active combat ability after MoveCancel"), Combo->IsExecutingCombatAbility());
	TestEqual(TEXT("Combo node reset to Entry after MoveCancel"), Combo->GetCurrentComboTag(), FGameplayTag(PBZCombatTags::Combo_Node_Entry));

	// 7) 空中条件分支：给 ASC 挂上 Combat.State.InAir -> 按 Light 走高优先级 AirAttackA
	ASC->AddLooseGameplayTag(PBZCombatTags::State_InAir);
	TestTrue(TEXT("Air Light enters AirAttackA"), Combo->TryHandleIntent(PBZCombatTags::Input_Intent_Light));
	TestEqual(TEXT("Current node is AirAttackA"), Combo->GetCurrentComboTag(), FGameplayTag(PBZCombatTestTags::Node_AirAttackA));

	// 取消回 Entry 并模拟 AirAttackUsed，再清除 InAir 回到地面
	Combo->OpenWindow(PBZCombatTags::Combo_Window_MovingCancel);
	Combo->NotifyMoveCancelInput();
	ASC->AddLooseGameplayTag(PBZCombatTags::State_AirAttackUsed);
	TestTrue(TEXT("AirAttackUsed blocks AirAttackA and falls back to ground transition or respects tags"),
		Combo->TryHandleIntent(PBZCombatTags::Input_Intent_Light));
	TestEqual(TEXT("Fell back to AttackA when AirAttackUsed blocked AirAttackA"),
		Combo->GetCurrentComboTag(), FGameplayTag(PBZCombatTestTags::Node_AttackA));
	ASC->RemoveLooseGameplayTag(PBZCombatTags::State_InAir);
	ASC->RemoveLooseGameplayTag(PBZCombatTags::State_AirAttackUsed);

	// 8) 全链路联动：AttackA 出招中受到 120 点架势伤害 -> 架势归零触发 Event.GuardBreak -> 强制打断 AttackA 进入 GuardBreak 反应！
	TestEqual(TEXT("Currently attacking with AttackA"), Combo->GetActiveAbilityTag(), FGameplayTag(PBZCombatTestTags::Ability_AttackA));
	UCombatDamageGameplayEffect::ApplyCombatDamage(ASC, ASC, 5.f, 120.f, Fighter);
	TestEqual(TEXT("Posture depleted to 0"), Attrs->GetPosture(), 0.f);
	TestEqual(TEXT("GuardBreak reaction interrupted AttackA automatically"),
		Combo->GetActiveAbilityTag(), FGameplayTag(PBZCombatTestTags::Ability_GuardBreak));

	// 9) 断链校验测试：塞入一条指向不存在节点的跳转边，验证 ValidateComboConfig 精确报错
	if (FCombatComboNodeRow* RowA = NodesDT->FindRow<FCombatComboNodeRow>(TEXT("Attack_A"), TEXT("BreakTest")))
	{
		FCombatComboTransition BrokenTr;
		BrokenTr.TriggerInputIntentTag = PBZCombatTags::Input_Intent_Heavy;
		BrokenTr.TargetComboTag = PBZCombatTestTags::Node_Broken;
		RowA->Transitions.Add(BrokenTr);
	}
	ValidationErrors.Reset();
	TestFalse(TEXT("Broken transition must fail ValidateComboConfig"), ComboCfg->ValidateComboConfig(ValidationErrors));
	TestTrue(TEXT("Validation should report at least 1 error"), ValidationErrors.Num() >= 1);

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
