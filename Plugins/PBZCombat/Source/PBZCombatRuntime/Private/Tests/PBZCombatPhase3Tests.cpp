#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "CombatTags.h"
#include "NativeGameplayTags.h"
#include "Abilities/CombatGameplayAbility.h"
#include "Abilities/AbilityTask_CombatTimeline.h"
#include "Actor/CombatDummyCharacter.h"
#include "Attributes/CombatAttributeSet.h"
#include "Combo/CombatComboComponent.h"
#include "Combo/CombatComboConfig.h"
#include "Data/CombatAbilityDefinition.h"
#include "Input/CombatInputConfig.h"
#include "Input/CombatInputResolverComponent.h"
#include "Tasks/CombatTimelineTasks.h"
#include "AbilitySystemComponent.h"
#include "Engine/DataTable.h"
#include "Engine/Engine.h"
#include "Engine/World.h"

namespace PBZCombatPhase3TestTags
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Node_Slash1, "CombatCombo.Node.P3Test.Slash1");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Node_ChargeSlash, "CombatCombo.Node.P3Test.ChargeSlash");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Ability_Slash1, "CombatCombo.Ability.P3Test.Slash1");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Ability_ChargeSlash, "CombatCombo.Ability.P3Test.ChargeSlash");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Ability_DummyBreak, "CombatCombo.Ability.P3Test.DummyBreak");
}

namespace
{
	struct FScopedP3World
	{
		UWorld* World = nullptr;
		FScopedP3World()
		{
			World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("PBZCombatP3World"));
			if (World && GEngine)
			{
				FWorldContext& WorldContext = GEngine->CreateNewWorldContext(EWorldType::Game);
				WorldContext.SetCurrentWorld(World);
				World->InitializeActorsForPlay(FURL());
				World->BeginPlay();
			}
		}
		~FScopedP3World()
		{
			if (World)
			{
				if (GEngine)
				{
					GEngine->DestroyWorldContext(World);
				}
				World->DestroyWorld(false);
				World = nullptr;
			}
		}
	};
}

// ============================================================================
// 测试：阶段 3 多轨时间轴执行器 + MotionWarp + MeleeHitbox + 格挡/完美弹反/破防 + HitStop + 蓄力
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPBZCombatTimelineAndParryTest,
	"PBZCombat.Phase3.TimelineTasksAndParrySettlement",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPBZCombatTimelineAndParryTest::RunTest(const FString& Parameters)
{
	FScopedP3World TestWorld;
	TestNotNull(TEXT("World created"), TestWorld.World);
	if (!TestWorld.World)
	{
		return false;
	}

	// 1. 生成攻击者与测试木桩（相距 260 cm，测试 MotionWarp 自动吸附进近战判定距离！）
	FActorSpawnParameters SpawnParams;
	SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	ACombatDummyCharacter* Attacker = TestWorld.World->SpawnActor<ACombatDummyCharacter>(
		ACombatDummyCharacter::StaticClass(), FVector(0.f, 0.f, 100.f), FRotator::ZeroRotator, SpawnParams);
	ACombatDummyCharacter* Dummy = TestWorld.World->SpawnActor<ACombatDummyCharacter>(
		ACombatDummyCharacter::StaticClass(), FVector(260.f, 0.f, 100.f), FRotator(0.f, 180.f, 0.f), SpawnParams);

	TestNotNull(TEXT("Attacker spawned"), Attacker);
	TestNotNull(TEXT("Dummy spawned"), Dummy);
	if (!Attacker || !Dummy)
	{
		return false;
	}
	// 攻击者移除 CombatTarget 标签避免自己吸附自己；并显式触发 BeginPlay 初始化属性与事件绑定
	Attacker->Tags.Remove(TEXT("CombatTarget"));
	Attacker->DispatchBeginPlay();
	Dummy->DispatchBeginPlay();
	Dummy->ResetVitals();
	Attacker->ResetVitals();

	UCombatInputResolverComponent* AttackerInput = NewObject<UCombatInputResolverComponent>(Attacker);
	AttackerInput->RegisterComponent();

	// 构建技能 1：Slash1（0.05..0.20 MotionWarp 吸附，0.20..0.35 MeleeHitbox 扣 30 HP / 55 Posture，0.25..0.32 HitStop）
	UCombatAbilityDefinition* SlashDef = NewObject<UCombatAbilityDefinition>(Attacker);
	SlashDef->AbilityTag = PBZCombatPhase3TestTags::Ability_Slash1;
	SlashDef->AbilityClass = UCombatGameplayAbility::StaticClass();
	SlashDef->DurationOverride = 0.60f;

	FCombatTimelineWindow PreWin;
	PreWin.WindowName = TEXT("Preinput");
	PreWin.WindowTag = PBZCombatTags::Combo_Window_Preinput;
	PreWin.StartTime = 0.15f;
	PreWin.EndTime = 0.35f;
	SlashDef->Windows.Add(PreWin);

	FCombatTimelineWindow ComboWin;
	ComboWin.WindowName = TEXT("Combo");
	ComboWin.WindowTag = PBZCombatTags::Combo_Window_Combo;
	ComboWin.StartTime = 0.35f;
	ComboWin.EndTime = 0.55f;
	SlashDef->Windows.Add(ComboWin);

	UCombatTask_MotionWarp* WarpTask = NewObject<UCombatTask_MotionWarp>(SlashDef);
	WarpTask->StartTime = 0.05f;
	WarpTask->EndTime = 0.20f;
	WarpTask->DesiredStopDistance = 120.0f;
	WarpTask->MaxWarpTranslation = 200.0f;
	SlashDef->Tasks.Add(WarpTask);

	UCombatTask_MeleeHitbox* HitTask = NewObject<UCombatTask_MeleeHitbox>(SlashDef);
	HitTask->StartTime = 0.20f;
	HitTask->EndTime = 0.35f;
	HitTask->HitRadius = 55.0f;
	HitTask->ForwardOffset = 40.0f;
	HitTask->ReachLength = 150.0f;
	HitTask->HealthDamage = 30.0f;
	HitTask->PostureDamage = 55.0f;
	HitTask->ParryReflectPostureDamage = 35.0f;
	SlashDef->Tasks.Add(HitTask);

	UCombatTask_HitStop* HitStopTask = NewObject<UCombatTask_HitStop>(SlashDef);
	HitStopTask->StartTime = 0.28f;
	HitStopTask->EndTime = 0.36f;
	HitStopTask->TimeDilation = 0.15f;
	HitStopTask->bOnlyWhenHitConfirmed = true;
	SlashDef->Tasks.Add(HitStopTask);

	// 构建技能 2：蓄力攻击 ChargeSlash（按住 Heavy 蓄力最长 0.4s，松手释放）
	UCombatAbilityDefinition* ChargeDef = NewObject<UCombatAbilityDefinition>(Attacker);
	ChargeDef->AbilityTag = PBZCombatPhase3TestTags::Ability_ChargeSlash;
	ChargeDef->AbilityClass = UCombatGameplayAbility::StaticClass();
	ChargeDef->DurationOverride = 0.30f;
	ChargeDef->bEnableCharge = true;
	ChargeDef->ChargeSourceInputTag = PBZCombatTags::Input_Source_Heavy;
	ChargeDef->MaxChargeSeconds = 0.40f;
	ChargeDef->bAutoReleaseOnMaxCharge = true;

	// 注册表 & 连招表
	UCombatAbilityRegistry* Reg = NewObject<UCombatAbilityRegistry>(Attacker);
	Reg->Entries.Add({ PBZCombatPhase3TestTags::Ability_Slash1, SlashDef });
	Reg->Entries.Add({ PBZCombatPhase3TestTags::Ability_ChargeSlash, ChargeDef });

	UDataTable* DT = NewObject<UDataTable>(Attacker);
	DT->RowStruct = FCombatComboNodeRow::StaticStruct();
	{
		FCombatComboNodeRow EntryRow;
		EntryRow.ComboTag = PBZCombatTags::Combo_Node_Entry;
		FCombatComboTransition T1;
		T1.TriggerInputIntentTag = PBZCombatTags::Input_Intent_Light;
		T1.TargetComboTag = PBZCombatPhase3TestTags::Node_Slash1;
		EntryRow.Transitions.Add(T1);

		FCombatComboTransition T2;
		T2.TriggerInputIntentTag = PBZCombatTags::Input_Intent_Heavy;
		T2.TargetComboTag = PBZCombatPhase3TestTags::Node_ChargeSlash;
		EntryRow.Transitions.Add(T2);
		DT->AddRow(TEXT("Entry"), EntryRow);

		FCombatComboNodeRow S1;
		S1.ComboTag = PBZCombatPhase3TestTags::Node_Slash1;
		S1.AbilityTag = PBZCombatPhase3TestTags::Ability_Slash1;
		DT->AddRow(TEXT("Slash1"), S1);

		FCombatComboNodeRow CS;
		CS.ComboTag = PBZCombatPhase3TestTags::Node_ChargeSlash;
		CS.AbilityTag = PBZCombatPhase3TestTags::Ability_ChargeSlash;
		DT->AddRow(TEXT("ChargeSlash"), CS);
	}

	UCombatComboConfig* Cfg = NewObject<UCombatComboConfig>(Attacker);
	Cfg->NodesTable = DT;
	Cfg->AbilityRegistry = Reg;
	Attacker->ComboComponent->ComboConfig = Cfg;
	Attacker->ComboComponent->InitializeWithASC(Attacker->AbilitySystem);

	auto StepOneFrame = [&](float Dt = 0.02f)
	{
		TestWorld.World->Tick(LEVELTICK_All, Dt);
		// 确保 UGameplayTasksComponent / UAbilityTask_CombatTimeline 在无 GameInstance 临时 World 中稳定步进
		if (Attacker->AbilitySystem)
		{
			Attacker->AbilitySystem->TickComponent(Dt, LEVELTICK_All, nullptr);
		}
		if (Attacker->ComboComponent)
		{
			Attacker->ComboComponent->TickComponent(Dt, LEVELTICK_All, nullptr);
		}
	};

	auto StepWorld = [&](int32 Steps, float Dt = 0.02f)
	{
		for (int32 i = 0; i < Steps; ++i)
		{
			StepOneFrame(Dt);
		}
	};

	// ---- 测试 A：正常出招 -> MotionWarp 贴近木桩 -> MeleeHitbox 命中扣血/架势 -> 自动结束恢复 ----
	const double DistBefore = FVector::Dist2D(Attacker->GetActorLocation(), Dummy->GetActorLocation());
	TestTrue(TEXT("Trigger Slash1"), Attacker->ComboComponent->TryHandleIntent(PBZCombatTags::Input_Intent_Light));

	bool bSawPreinputWindow = false;
	bool bSawComboWindow = false;
	bool bSawHitStop = false;
	for (int32 Step = 0; Step < 40; ++Step)
	{
		StepOneFrame(0.02f);
		if (Attacker->ComboComponent->HasWindowTag(PBZCombatTags::Combo_Window_Preinput))
			bSawPreinputWindow = true;
		if (Attacker->ComboComponent->HasWindowTag(PBZCombatTags::Combo_Window_Combo))
			bSawComboWindow = true;
		if (Attacker->CustomTimeDilation < 0.5f)
			bSawHitStop = true;
		if (!Attacker->ComboComponent->IsExecutingCombatAbility())
			break;
	}

	const double DistAfter = FVector::Dist2D(Attacker->GetActorLocation(), Dummy->GetActorLocation());
	TestTrue(TEXT("MotionWarp closed distance significantly"), DistAfter < DistBefore - 60.0);
	TestTrue(TEXT("Timeline automatically opened PreinputWindow"), bSawPreinputWindow);
	TestTrue(TEXT("Timeline automatically opened ComboWindow"), bSawComboWindow);
	TestTrue(TEXT("HitStop applied upon confirmed hit"), bSawHitStop);
	TestTrue(TEXT("TimeDilation restored cleanly to 1.0 after ability end"), FMath::IsNearlyEqual(Attacker->CustomTimeDilation, 1.0f, 0.01f));
	TestEqual(TEXT("Dummy Health reduced by 30 (200 -> 170)"), Dummy->GetHealth(), 170.f);
	TestEqual(TEXT("Dummy Posture reduced by 55 (100 -> 45)"), Dummy->GetPosture(), 45.f);
	TestFalse(TEXT("Ability auto-completed cleanly"), Attacker->ComboComponent->IsExecutingCombatAbility());

	// ---- 测试 B：木桩普通格挡 -> 0 扣血但扣架势 -> 架势清零触发破防 ----
	Dummy->SetGuarding(true);
	TestTrue(TEXT("Trigger Slash1 vs Guarding Dummy"), Attacker->ComboComponent->TryHandleIntent(PBZCombatTags::Input_Intent_Light));
	StepWorld(40, 0.02f);
	TestEqual(TEXT("Guarding blocked Health damage (still 170)"), Dummy->GetHealth(), 170.f);
	TestEqual(TEXT("Guarding absorbed 55 posture damage (45 -> 0)"), Dummy->GetPosture(), 0.f);
	TestEqual(TEXT("Dummy GuardBreak count incremented to 1"), Dummy->GetGuardBreakCount(), 1);

	// ---- 测试 C：木桩开启完美弹反窗 -> 木桩零伤 + ParrySuccess + 反弹 35 架势伤害给攻击者 ----
	Dummy->ResetVitals();
	Dummy->SetParryWindowOpen(true);
	const float AttackerPostureBefore = Attacker->GetPosture();
	TestTrue(TEXT("Trigger Slash1 vs Parrying Dummy"), Attacker->ComboComponent->TryHandleIntent(PBZCombatTags::Input_Intent_Light));
	StepWorld(40, 0.02f);
	TestEqual(TEXT("Parry prevented Dummy health damage"), Dummy->GetHealth(), 200.f);
	TestEqual(TEXT("Dummy recorded ParrySuccess"), Dummy->GetParrySuccessCount(), 1);
	TestEqual(TEXT("Attacker took 35 reflected posture damage"), Attacker->GetPosture(), AttackerPostureBefore - 35.f);

	// ---- 测试 D：蓄力技能循环 -> 按住 Heavy 保持蓄力，松手后释放完成 ----
	AttackerInput->NotifySourceInput(PBZCombatTags::Input_Source_Heavy, ECombatInputTriggerEvent::Started);
	TestTrue(TEXT("Start ChargeSlash"), Attacker->ComboComponent->TryHandleIntent(PBZCombatTags::Input_Intent_Heavy));
	StepWorld(10, 0.02f); // 0.20s < 0.40s max charge
	TestTrue(TEXT("Still active and charging while Heavy held"), Attacker->ComboComponent->IsExecutingCombatAbility());
	AttackerInput->NotifySourceInput(PBZCombatTags::Input_Source_Heavy, ECombatInputTriggerEvent::Completed);
	StepWorld(25, 0.02f); // 释放并播完 0.30s
	TestFalse(TEXT("ChargeSlash completed cleanly after release"), Attacker->ComboComponent->IsExecutingCombatAbility());

	return true;
}

// ============================================================================
// 测试：多武器运行期热切换（SwitchComboConfig）无技能/窗口/事件泄漏
// ============================================================================
namespace PBZMultiWeaponTestTags
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Node_W1_A, "CombatCombo.Node.MWTest.W1A");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Node_W2_A, "CombatCombo.Node.MWTest.W2A");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Ability_W1_A, "CombatCombo.Ability.MWTest.W1A");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Ability_W2_A, "CombatCombo.Ability.MWTest.W2A");
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPBZCombatMultiWeaponHotSwapTest,
	"PBZCombat.Phase3.MultiWeaponHotSwap",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPBZCombatMultiWeaponHotSwapTest::RunTest(const FString& Parameters)
{
	FScopedP3World TestWorld;
	if (!TestWorld.World)
	{
		return false;
	}

	FActorSpawnParameters SP;
	SP.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ACombatDummyCharacter* Fighter = TestWorld.World->SpawnActor<ACombatDummyCharacter>(
		ACombatDummyCharacter::StaticClass(), FVector(0.f, 0.f, 100.f), FRotator::ZeroRotator, SP);
	if (!Fighter)
	{
		return false;
	}
	Fighter->DispatchBeginPlay();

	auto MakeWeaponConfig = [&](FGameplayTag NodeTag, FGameplayTag AbilityTag) -> UCombatComboConfig*
	{
		UCombatAbilityDefinition* Def = NewObject<UCombatAbilityDefinition>(Fighter);
		Def->AbilityTag = AbilityTag;
		Def->AbilityClass = UCombatGameplayAbility::StaticClass();
		Def->DurationOverride = 0.80f;

		FCombatTimelineWindow Win;
		Win.WindowName = TEXT("Combo");
		Win.WindowTag = PBZCombatTags::Combo_Window_Combo;
		Win.StartTime = 0.05f;
		Win.EndTime = 0.60f;
		Def->Windows.Add(Win);

		UCombatAbilityRegistry* Reg = NewObject<UCombatAbilityRegistry>(Fighter);
		Reg->Entries.Add({ AbilityTag, Def });

		UDataTable* DT = NewObject<UDataTable>(Fighter);
		DT->RowStruct = FCombatComboNodeRow::StaticStruct();
		FCombatComboNodeRow EntryRow;
		EntryRow.ComboTag = PBZCombatTags::Combo_Node_Entry;
		FCombatComboTransition Tr;
		Tr.TriggerInputIntentTag = PBZCombatTags::Input_Intent_Light;
		Tr.TargetComboTag = NodeTag;
		EntryRow.Transitions.Add(Tr);
		DT->AddRow(TEXT("Entry"), EntryRow);

		FCombatComboNodeRow AtkRow;
		AtkRow.ComboTag = NodeTag;
		AtkRow.AbilityTag = AbilityTag;
		DT->AddRow(TEXT("Attack"), AtkRow);

		UCombatComboConfig* Cfg = NewObject<UCombatComboConfig>(Fighter);
		Cfg->NodesTable = DT;
		Cfg->AbilityRegistry = Reg;
		return Cfg;
	};

	UCombatComboConfig* CfgW1 = MakeWeaponConfig(PBZMultiWeaponTestTags::Node_W1_A, PBZMultiWeaponTestTags::Ability_W1_A);
	UCombatComboConfig* CfgW2 = MakeWeaponConfig(PBZMultiWeaponTestTags::Node_W2_A, PBZMultiWeaponTestTags::Ability_W2_A);

	Fighter->ComboComponent->ComboConfig = CfgW1;
	Fighter->ComboComponent->InitializeWithASC(Fighter->AbilitySystem);

	// 1. 武器 1 出招并开启 Combo 窗口
	TestTrue(TEXT("Weapon 1 Light triggered"), Fighter->ComboComponent->TryHandleIntent(PBZCombatTags::Input_Intent_Light));
	TestEqual(TEXT("On Weapon 1 node"), Fighter->ComboComponent->GetCurrentComboTag(), PBZMultiWeaponTestTags::Node_W1_A.GetTag());
	for (int32 i = 0; i < 6; ++i)
	{
		TestWorld.World->Tick(LEVELTICK_All, 0.02f);
		Fighter->AbilitySystem->TickComponent(0.02f, LEVELTICK_All, nullptr);
		Fighter->ComboComponent->TickComponent(0.02f, LEVELTICK_All, nullptr);
	}
	TestTrue(TEXT("Weapon 1 opened Combo window"), Fighter->ComboComponent->HasWindowTag(PBZCombatTags::Combo_Window_Combo));

	// 2. 出招中途热切换到武器 2：必须中断旧招、清空旧窗口、归位 Entry、且立刻可以打出武器 2 连招
	TestTrue(TEXT("SwitchComboConfig to Weapon 2 succeeded"), Fighter->ComboComponent->SwitchComboConfig(CfgW2));
	TestFalse(TEXT("No active ability left after swap"), Fighter->ComboComponent->IsExecutingCombatAbility());
	TestFalse(TEXT("No leaked Combo window after swap"), Fighter->ComboComponent->HasWindowTag(PBZCombatTags::Combo_Window_Combo));
	TestEqual(TEXT("Reset to Entry after swap"), Fighter->ComboComponent->GetCurrentComboTag(), PBZCombatTags::Combo_Node_Entry.GetTag());

	TestTrue(TEXT("Weapon 2 Light triggered immediately after swap"), Fighter->ComboComponent->TryHandleIntent(PBZCombatTags::Input_Intent_Light));
	TestEqual(TEXT("On Weapon 2 node"), Fighter->ComboComponent->GetCurrentComboTag(), PBZMultiWeaponTestTags::Node_W2_A.GetTag());

	// 3. 切回武器 1 同样干净
	TestTrue(TEXT("SwitchComboConfig back to Weapon 1"), Fighter->ComboComponent->SwitchComboConfig(CfgW1));
	TestTrue(TEXT("Weapon 1 Light works again"), Fighter->ComboComponent->TryHandleIntent(PBZCombatTags::Input_Intent_Light));
	TestEqual(TEXT("Back on Weapon 1 node"), Fighter->ComboComponent->GetCurrentComboTag(), PBZMultiWeaponTestTags::Node_W1_A.GetTag());

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
