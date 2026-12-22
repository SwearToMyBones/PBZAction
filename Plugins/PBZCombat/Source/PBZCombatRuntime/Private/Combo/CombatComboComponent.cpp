#include "Combo/CombatComboComponent.h"
#include "Combo/CombatComboConfig.h"
#include "Abilities/CombatGameplayAbility.h"
#include "Data/CombatAbilityDefinition.h"
#include "CombatTags.h"
#include "PBZCombatRuntimeModule.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemInterface.h"
#include "Engine/World.h"

UCombatComboComponent::UCombatComboComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = true;
	CurrentComboTag = PBZCombatTags::Combo_Node_Entry;
}

void UCombatComboComponent::BeginPlay()
{
	Super::BeginPlay();

	if (ComboConfig)
	{
		if (ComboConfig->EntryComboTag.IsValid())
		{
			CurrentComboTag = ComboConfig->EntryComboTag;
		}
		if (UAbilitySystemComponent* ASC = ResolveASC())
		{
			InitializeWithASC(ASC);
		}
	}
}

void UCombatComboComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	CloseAllWindows();
	ClearNodeGrantedTags();
	UnbindReactionEvents();
	Super::EndPlay(EndPlayReason);
}

UAbilitySystemComponent* UCombatComboComponent::ResolveASC()
{
	if (AbilitySystem.IsValid())
	{
		return AbilitySystem.Get();
	}
	AActor* Owner = GetOwner();
	if (!Owner)
	{
		return nullptr;
	}
	if (IAbilitySystemInterface* ASI = Cast<IAbilitySystemInterface>(Owner))
	{
		AbilitySystem = ASI->GetAbilitySystemComponent();
	}
	if (!AbilitySystem.IsValid())
	{
		AbilitySystem = Owner->FindComponentByClass<UAbilitySystemComponent>();
	}
	return AbilitySystem.Get();
}

bool UCombatComboComponent::InitializeWithASC(UAbilitySystemComponent* InASC)
{
	if (!InASC)
	{
		return false;
	}

	UnbindReactionEvents();
	AbilitySystem = InASC;

	if (ComboConfig && ComboConfig->EntryComboTag.IsValid())
	{
		CurrentComboTag = ComboConfig->EntryComboTag;
	}
	else
	{
		CurrentComboTag = PBZCombatTags::Combo_Node_Entry;
	}

	GrantConfiguredAbilities();
	BindReactionEvents();
	return true;
}

bool UCombatComboComponent::SwitchComboConfig(UCombatComboConfig* NewConfig)
{
	if (!NewConfig || bSwitchingConfig || bIsTransitioning)
	{
		return false;
	}

	UAbilitySystemComponent* ASC = ResolveASC();
	if (ComboConfig == NewConfig && (!ASC || !GrantedAbilityHandles.IsEmpty()))
	{
		return true;
	}

	// 换配置也要清理旧能力，但没有后继招式接管旧 Montage。
	TGuardValue<bool> Switching(bSwitchingConfig, true);
	const FGameplayTag PrevNode = CurrentComboTag;
	bIsTransitioning = true;

	CloseAllWindows();
	ClearBufferedIntent();
	ClearNodeGrantedTags();

	if (ASC)
	{
		if (UCombatGameplayAbility* Running = ActiveAbility.Get())
		{
			if (Running->IsActive())
			{
				ASC->CancelAbilityHandle(Running->GetCurrentAbilitySpecHandle());
			}
		}
	}
	ActiveAbility.Reset();
	ActiveAbilityTag = FGameplayTag();

	UnbindReactionEvents();
	ComboConfig = NewConfig;
	bIsTransitioning = false;

	const FGameplayTag EntryTag = (ComboConfig && ComboConfig->EntryComboTag.IsValid())
		? ComboConfig->EntryComboTag : PBZCombatTags::Combo_Node_Entry;
	CurrentComboTag = EntryTag;

	if (ASC)
	{
		GrantConfiguredAbilities();
		BindReactionEvents();
	}

	ApplyNodeGrantedTags(CurrentComboTag);
	if (PrevNode != CurrentComboTag)
	{
		OnComboNodeChanged.Broadcast(PrevNode, CurrentComboTag);
	}
	OnComboConfigChanged.Broadcast(ComboConfig);
	return true;
}

void UCombatComboComponent::GrantConfiguredAbilities()
{
	UAbilitySystemComponent* ASC = ResolveASC();
	if (!ASC || !ComboConfig || !ComboConfig->AbilityRegistry)
	{
		return;
	}

	// 清理旧句柄映射（允许重复初始化）
	for (const TPair<FGameplayTag, FGameplayAbilitySpecHandle>& Pair : GrantedAbilityHandles)
	{
		if (Pair.Value.IsValid())
		{
			ASC->ClearAbility(Pair.Value);
		}
	}
	GrantedAbilityHandles.Reset();

	for (const FCombatAbilityRegistryEntry& Entry : ComboConfig->AbilityRegistry->Entries)
	{
		if (!Entry.AbilityTag.IsValid() || !Entry.AbilityDefinition)
		{
			continue;
		}

		TSubclassOf<UCombatGameplayAbility> ClassToGrant = Entry.AbilityDefinition->AbilityClass;
		if (!ClassToGrant)
		{
			ClassToGrant = UCombatGameplayAbility::StaticClass();
		}

		FGameplayAbilitySpec Spec(ClassToGrant, 1, INDEX_NONE, Entry.AbilityDefinition.Get());
		Spec.GetDynamicSpecSourceTags().AddTag(Entry.AbilityTag);

		const FGameplayAbilitySpecHandle Handle = ASC->GiveAbility(Spec);
		if (Handle.IsValid())
		{
			GrantedAbilityHandles.Add(Entry.AbilityTag, Handle);
		}
	}
}

void UCombatComboComponent::BindReactionEvents()
{
	UAbilitySystemComponent* ASC = ResolveASC();
	if (!ASC || !ComboConfig)
	{
		return;
	}

	TSet<FGameplayTag> EventTagsToListen;
	for (const FCombatGlobalAbilityEntry& Entry : ComboConfig->GlobalAbilities)
	{
		if (Entry.TriggerEventTag.IsValid())
		{
			EventTagsToListen.Add(Entry.TriggerEventTag);
		}
	}

	if (ComboConfig->NodesTable && ComboConfig->NodesTable->GetRowStruct() == FCombatComboNodeRow::StaticStruct())
	{
		TArray<FCombatComboNodeRow*> Rows;
		ComboConfig->NodesTable->GetAllRows<FCombatComboNodeRow>(TEXT("BindReactionEvents"), Rows);
		for (const FCombatComboNodeRow* Row : Rows)
		{
			if (!Row)
			{
				continue;
			}
			for (const FCombatComboTransition& Tr : Row->Transitions)
			{
				if (Tr.TriggerEventTag.IsValid())
				{
					EventTagsToListen.Add(Tr.TriggerEventTag);
				}
			}
		}
	}

	for (const FGameplayTag& EventTag : EventTagsToListen)
	{
		FDelegateHandle Handle = ASC->GenericGameplayEventCallbacks.FindOrAdd(EventTag).AddUObject(
			this, &UCombatComboComponent::HandleASCGameplayEvent);
		BoundEventHandles.Add(EventTag, Handle);
	}
}

void UCombatComboComponent::UnbindReactionEvents()
{
	if (UAbilitySystemComponent* ASC = AbilitySystem.Get())
	{
		for (const TPair<FGameplayTag, FDelegateHandle>& Pair : BoundEventHandles)
		{
			if (FGameplayEventMulticastDelegate* Delegate = ASC->GenericGameplayEventCallbacks.Find(Pair.Key))
			{
				Delegate->Remove(Pair.Value);
			}
		}
	}
	BoundEventHandles.Reset();
}

void UCombatComboComponent::HandleASCGameplayEvent(const FGameplayEventData* Payload)
{
	if (Payload && Payload->EventTag.IsValid())
	{
		TryHandleGameplayEvent(Payload->EventTag);
	}
}

double UCombatComboComponent::GetCurrentTimeSeconds() const
{
	if (const UWorld* World = GetWorld())
	{
		return World->GetTimeSeconds();
	}
	return ManualClockSeconds;
}

void UCombatComboComponent::AdvanceManualClock(double DeltaSeconds)
{
	ManualClockSeconds += FMath::Max(0.0, DeltaSeconds);
	TryConsumeBufferedIntent();
}

bool UCombatComboComponent::DoesOwnerSatisfyTags(const FGameplayTagContainer& Required, const FGameplayTagContainer& Blocked) const
{
	const UAbilitySystemComponent* ASC = AbilitySystem.Get();
	if (!ASC)
	{
		return Required.IsEmpty();
	}

	FGameplayTagContainer OwnedTags;
	ASC->GetOwnedGameplayTags(OwnedTags);

	if (!Required.IsEmpty() && !OwnedTags.HasAll(Required))
	{
		return false;
	}
	if (!Blocked.IsEmpty() && OwnedTags.HasAny(Blocked))
	{
		return false;
	}
	return true;
}

bool UCombatComboComponent::TryHandleIntent(FGameplayTag IntentTag, bool bAllowBuffering)
{
	if (!IntentTag.IsValid() || !ComboConfig)
	{
		return false;
	}

	// 1. 先检查全局/反应技能（如闪避取消、格挡）
	if (TryExecuteGlobalAbility(IntentTag, FGameplayTag()))
	{
		ClearBufferedIntent();
		return true;
	}

	// 2. 检查当前连招节点的派生表
	if (TryExecuteNodeTransition(IntentTag, FGameplayTag()))
	{
		ClearBufferedIntent();
		return true;
	}

	// 3. 当前无立即生效的跳转：若预输入窗口（PreinputWindow）开放且允许缓存，则写入预输入缓存
	if (bAllowBuffering && ComboConfig->InputBufferSeconds > 0.0f &&
		ComboConfig->PreinputWindowTag.IsValid() && HasWindowTag(ComboConfig->PreinputWindowTag))
	{
		BufferedIntentTag = IntentTag;
		BufferedIntentExpireTime = GetCurrentTimeSeconds() + static_cast<double>(ComboConfig->InputBufferSeconds);
		return false;
	}

	return false;
}

bool UCombatComboComponent::TryHandleGameplayEvent(FGameplayTag EventTag)
{
	if (!EventTag.IsValid() || !ComboConfig)
	{
		return false;
	}

	// 事件（如 GuardBreak / GuardSuccess / HeavyHit）优先走全局反应技能
	if (TryExecuteGlobalAbility(FGameplayTag(), EventTag))
	{
		ClearBufferedIntent();
		return true;
	}

	if (TryExecuteNodeTransition(FGameplayTag(), EventTag))
	{
		ClearBufferedIntent();
		return true;
	}

	return false;
}

bool UCombatComboComponent::TryExecuteGlobalAbility(FGameplayTag IntentTag, FGameplayTag EventTag)
{
	if (!ComboConfig || ComboConfig->GlobalAbilities.IsEmpty())
	{
		return false;
	}

	const bool bInActiveCombat = IsExecutingCombatAbility();
	const FCombatGlobalAbilityEntry* BestEntry = nullptr;

	for (const FCombatGlobalAbilityEntry& Entry : ComboConfig->GlobalAbilities)
	{
		if (!Entry.AbilityTag.IsValid())
		{
			continue;
		}

		// 匹配触发源（Intent 或 Event）
		const bool bMatchesIntent = IntentTag.IsValid() && Entry.TriggerIntentTag == IntentTag;
		const bool bMatchesEvent = EventTag.IsValid() && Entry.TriggerEventTag == EventTag;
		if (!bMatchesIntent && !bMatchesEvent)
		{
			continue;
		}

		// 若当前正在出招，校验是否允许打断及所需打断窗口（例如闪避需要 DodgeCancel；破防留空则随时打断）
		if (bInActiveCombat)
		{
			if (!Entry.bCanInterruptCombo)
			{
				continue;
			}
			if (!Entry.InterruptRequiredWindowTags.IsEmpty() && !ActiveWindowTags.HasAll(Entry.InterruptRequiredWindowTags))
			{
				continue;
			}
		}

		// 校验宿主 ASC 状态标签
		if (!DoesOwnerSatisfyTags(Entry.RequiredOwnerTags, Entry.BlockedOwnerTags))
		{
			continue;
		}

		if (!BestEntry || Entry.Priority > BestEntry->Priority)
		{
			BestEntry = &Entry;
		}
	}

	if (!BestEntry)
	{
		return false;
	}

	const FGameplayTag TriggerTag = IntentTag.IsValid() ? IntentTag : EventTag;
	const FGameplayTag EntryTag = ComboConfig->EntryComboTag.IsValid()
		? ComboConfig->EntryComboTag : PBZCombatTags::Combo_Node_Entry;
	// 全局/反应技能独立于连招树：执行时将连招状态归位到 Entry（后续若有以全局技能为节点的派生也可在表中扩展）
	return ActivateRegisteredAbility(BestEntry->AbilityTag, EntryTag, TriggerTag);
}

bool UCombatComboComponent::TryExecuteNodeTransition(FGameplayTag IntentTag, FGameplayTag EventTag)
{
	if (!ComboConfig)
	{
		return false;
	}

	const FCombatComboNodeRow* CurrentRow = ComboConfig->FindNodeRow(CurrentComboTag);
	if (!CurrentRow)
	{
		return false;
	}

	const FCombatComboTransition* BestTransition = nullptr;

	for (const FCombatComboTransition& Tr : CurrentRow->Transitions)
	{
		if (!Tr.TargetComboTag.IsValid())
		{
			continue;
		}

		const bool bMatchesIntent = IntentTag.IsValid() && Tr.TriggerInputIntentTag == IntentTag;
		const bool bMatchesEvent = EventTag.IsValid() && Tr.TriggerEventTag == EventTag;
		if (!bMatchesIntent && !bMatchesEvent)
		{
			continue;
		}

		// 校验必需窗口是否全部开放
		if (!Tr.RequiredWindowTags.IsEmpty() && !ActiveWindowTags.HasAll(Tr.RequiredWindowTags))
		{
			continue;
		}

		// 校验宿主 ASC 状态标签（例如 Combat.State.InAir / !Combat.State.AirAttackUsed）
		if (!DoesOwnerSatisfyTags(Tr.RequiredSourceTags, Tr.BlockedSourceTags))
		{
			continue;
		}

		if (!BestTransition || Tr.TransitionPriority > BestTransition->TransitionPriority)
		{
			BestTransition = &Tr;
		}
	}

	if (!BestTransition)
	{
		return false;
	}

	const FCombatComboNodeRow* TargetRow = ComboConfig->FindNodeRow(BestTransition->TargetComboTag);
	if (!TargetRow || !TargetRow->AbilityTag.IsValid())
	{
		UE_LOG(LogPBZCombat, Warning, TEXT("Combo transition to '%s' failed: target row or AbilityTag missing."),
			*BestTransition->TargetComboTag.ToString());
		return false;
	}

	const FGameplayTag TriggerTag = IntentTag.IsValid() ? IntentTag : EventTag;
	return ActivateRegisteredAbility(TargetRow->AbilityTag, TargetRow->ComboTag, TriggerTag);
}

bool UCombatComboComponent::ActivateRegisteredAbility(FGameplayTag AbilityTag, FGameplayTag NewComboNodeTag, FGameplayTag TriggerTag)
{
	UAbilitySystemComponent* ASC = ResolveASC();
	if (!ASC || bSwitchingConfig || ASC->HasMatchingGameplayTag(PBZCombatTags::BlockActivation))
	{
		return false;
	}

	const FGameplayAbilitySpecHandle* SpecHandle = GrantedAbilityHandles.Find(AbilityTag);
	if (!SpecHandle || !SpecHandle->IsValid())
	{
		UE_LOG(LogPBZCombat, Warning, TEXT("ActivateRegisteredAbility: AbilityTag '%s' was not granted to ASC."),
			*AbilityTag.ToString());
		return false;
	}

	// 先校验目标技能本身的前置条件（如 Definition->RequiredOwnerTags / BlockedOwnerTags），防止无效取消当前技能
	if (ComboConfig && ComboConfig->AbilityRegistry)
	{
		if (const UCombatAbilityDefinition* TargetDef = ComboConfig->AbilityRegistry->FindDefinition(AbilityTag))
		{
			if (!DoesOwnerSatisfyTags(TargetDef->RequiredOwnerTags, TargetDef->BlockedOwnerTags))
			{
				return false;
			}
		}
	}

	const FGameplayTag OldNodeTag = CurrentComboTag;
	bIsTransitioning = true;

	// 关闭上一招打开的时间轴窗口并温和取消旧技能
	CloseAllWindows();
	if (UCombatGameplayAbility* PrevAbility = ActiveAbility.Get())
	{
		if (PrevAbility->IsActive())
		{
			ASC->CancelAbilityHandle(PrevAbility->GetCurrentAbilitySpecHandle());
		}
	}

	SetCurrentComboNode(NewComboNodeTag);
	ActiveAbilityTag = AbilityTag;

	const bool bActivated = ASC->TryActivateAbility(*SpecHandle);
	bIsTransitioning = false;

	if (!bActivated)
	{
		ActiveAbilityTag = FGameplayTag();
		const FGameplayTag EntryTag = (ComboConfig && ComboConfig->EntryComboTag.IsValid())
			? ComboConfig->EntryComboTag : PBZCombatTags::Combo_Node_Entry;
		SetCurrentComboNode(EntryTag);
		return false;
	}

	LastTransitionFromTag = OldNodeTag;
	LastTransitionToTag = NewComboNodeTag;
	LastTransitionTriggerTag = TriggerTag;
	LastTransitionTimeSeconds = GetCurrentTimeSeconds();
	OnTransitionFired.Broadcast(OldNodeTag, NewComboNodeTag, TriggerTag);
	return true;
}

void UCombatComboComponent::SetCurrentComboNode(FGameplayTag NewNodeTag)
{
	if (CurrentComboTag == NewNodeTag)
	{
		return;
	}
	const FGameplayTag PrevTag = CurrentComboTag;
	ClearNodeGrantedTags();
	CurrentComboTag = NewNodeTag;
	ApplyNodeGrantedTags(NewNodeTag);
	OnComboNodeChanged.Broadcast(PrevTag, NewNodeTag);
}

void UCombatComboComponent::ApplyNodeGrantedTags(FGameplayTag NewNodeTag)
{
	UAbilitySystemComponent* ASC = AbilitySystem.Get();
	if (!ASC || !ComboConfig)
	{
		return;
	}
	if (const FCombatComboNodeRow* Row = ComboConfig->FindNodeRow(NewNodeTag))
	{
		if (!Row->GrantedTags.IsEmpty())
		{
			ASC->AddLooseGameplayTags(Row->GrantedTags);
			ActiveNodeGrantedTags = Row->GrantedTags;
		}
	}
}

void UCombatComboComponent::ClearNodeGrantedTags()
{
	if (UAbilitySystemComponent* ASC = AbilitySystem.Get())
	{
		if (!ActiveNodeGrantedTags.IsEmpty())
		{
			ASC->RemoveLooseGameplayTags(ActiveNodeGrantedTags);
		}
	}
	ActiveNodeGrantedTags.Reset();
}

bool UCombatComboComponent::NotifyMoveCancelInput()
{
	if (!IsExecutingCombatAbility() || !HasWindowTag(PBZCombatTags::Combo_Window_MovingCancel))
	{
		return false;
	}

	if (UAbilitySystemComponent* ASC = ResolveASC())
	{
		if (UCombatGameplayAbility* Running = ActiveAbility.Get())
		{
			ClearBufferedIntent();
			ASC->CancelAbilityHandle(Running->GetCurrentAbilitySpecHandle());
			return true;
		}
	}
	return false;
}

bool UCombatComboComponent::NotifyJumpCancelInput()
{
	if (!IsExecutingCombatAbility())
	{
		return false;
	}
	if (!HasWindowTag(PBZCombatTags::Combo_Window_MovingCancel) && !HasWindowTag(PBZCombatTags::Combo_Window_DodgeCancel))
	{
		return false;
	}

	if (UAbilitySystemComponent* ASC = ResolveASC())
	{
		if (UCombatGameplayAbility* Running = ActiveAbility.Get())
		{
			ClearBufferedIntent();
			ASC->CancelAbilityHandle(Running->GetCurrentAbilitySpecHandle());
			return true;
		}
	}
	return false;
}

void UCombatComboComponent::OpenWindow(FGameplayTag WindowTag)
{
	if (!WindowTag.IsValid())
	{
		return;
	}

	int32& Count = WindowTagRefCounts.FindOrAdd(WindowTag);
	++Count;
	if (Count == 1)
	{
		ActiveWindowTags.AddTag(WindowTag);
		if (UAbilitySystemComponent* ASC = AbilitySystem.Get())
		{
			ASC->AddLooseGameplayTag(WindowTag);
		}
		OnWindowChanged.Broadcast(WindowTag, true);

		// 关键手感优化：新窗口开放瞬间立刻尝试消费已缓存的预输入意图！
		TryConsumeBufferedIntent();
	}
}

void UCombatComboComponent::CloseWindow(FGameplayTag WindowTag)
{
	if (!WindowTag.IsValid())
	{
		return;
	}

	int32* CountPtr = WindowTagRefCounts.Find(WindowTag);
	if (!CountPtr || *CountPtr <= 0)
	{
		return;
	}

	--(*CountPtr);
	if (*CountPtr == 0)
	{
		WindowTagRefCounts.Remove(WindowTag);
		ActiveWindowTags.RemoveTag(WindowTag);
		if (UAbilitySystemComponent* ASC = AbilitySystem.Get())
		{
			ASC->RemoveLooseGameplayTag(WindowTag);
		}
		OnWindowChanged.Broadcast(WindowTag, false);
	}
}

void UCombatComboComponent::CloseAllWindows()
{
	if (WindowTagRefCounts.IsEmpty())
	{
		return;
	}

	TArray<FGameplayTag> OpenTags;
	WindowTagRefCounts.GetKeys(OpenTags);

	if (UAbilitySystemComponent* ASC = AbilitySystem.Get())
	{
		for (const FGameplayTag& Tag : OpenTags)
		{
			ASC->RemoveLooseGameplayTag(Tag);
		}
	}

	WindowTagRefCounts.Reset();
	ActiveWindowTags.Reset();

	for (const FGameplayTag& Tag : OpenTags)
	{
		OnWindowChanged.Broadcast(Tag, false);
	}
}

bool UCombatComboComponent::HasWindowTag(FGameplayTag WindowTag) const
{
	return WindowTag.IsValid() && ActiveWindowTags.HasTagExact(WindowTag);
}

FGameplayTag UCombatComboComponent::GetBufferedIntentTag() const
{
	if (!BufferedIntentTag.IsValid() || GetCurrentTimeSeconds() > BufferedIntentExpireTime)
	{
		return FGameplayTag();
	}
	return BufferedIntentTag;
}

void UCombatComboComponent::TryConsumeBufferedIntent()
{
	if (!BufferedIntentTag.IsValid())
	{
		return;
	}

	if (GetCurrentTimeSeconds() > BufferedIntentExpireTime)
	{
		ClearBufferedIntent();
		return;
	}

	const FGameplayTag PendingIntent = BufferedIntentTag;
	if (TryHandleIntent(PendingIntent, /*bAllowBuffering=*/false))
	{
		ClearBufferedIntent();
	}
}

void UCombatComboComponent::ClearBufferedIntent()
{
	BufferedIntentTag = FGameplayTag();
	BufferedIntentExpireTime = 0.0;
}

void UCombatComboComponent::NotifyAbilityActivated(UCombatGameplayAbility* Ability, const UCombatAbilityDefinition* Definition)
{
	ActiveAbility = Ability;
	if (Definition && Definition->AbilityTag.IsValid())
	{
		ActiveAbilityTag = Definition->AbilityTag;
	}
}

void UCombatComboComponent::NotifyAbilityEnded(UCombatGameplayAbility* Ability, bool bWasCancelled)
{
	if (ActiveAbility.Get() == Ability)
	{
		ActiveAbility.Reset();
	}

	// 如果是连招派生切换中主动取消旧招，则保留新目标节点，不重置为 Entry
	if (bIsTransitioning)
	{
		return;
	}

	CloseAllWindows();
	ClearBufferedIntent();
	ActiveAbilityTag = FGameplayTag();

	const FGameplayTag EntryTag = (ComboConfig && ComboConfig->EntryComboTag.IsValid())
		? ComboConfig->EntryComboTag : PBZCombatTags::Combo_Node_Entry;
	SetCurrentComboNode(EntryTag);
}

void UCombatComboComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	TryConsumeBufferedIntent();
}
