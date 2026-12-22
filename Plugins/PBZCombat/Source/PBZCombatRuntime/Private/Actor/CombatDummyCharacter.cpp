#include "Actor/CombatDummyCharacter.h"
#include "Attributes/CombatAttributeSet.h"
#include "Combo/CombatComboComponent.h"
#include "Combo/CombatComboConfig.h"
#include "CombatTags.h"
#include "AbilitySystemComponent.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/CharacterMovementComponent.h"

ACombatDummyCharacter::ACombatDummyCharacter()
{
	PrimaryActorTick.bCanEverTick = true;
	Tags.AddUnique(TEXT("CombatTarget"));

	GetCapsuleComponent()->InitCapsuleSize(42.f, 96.f);
	GetCharacterMovement()->bOrientRotationToMovement = false;

	AbilitySystem = CreateDefaultSubobject<UAbilitySystemComponent>(TEXT("AbilitySystem"));
	CombatAttributes = CreateDefaultSubobject<UCombatAttributeSet>(TEXT("CombatAttributes"));
	ComboComponent = CreateDefaultSubobject<UCombatComboComponent>(TEXT("ComboComponent"));
}

void ACombatDummyCharacter::PostInitializeComponents()
{
	Super::PostInitializeComponents();
	if (AbilitySystem)
	{
		AbilitySystem->InitAbilityActorInfo(this, this);
	}
}

void ACombatDummyCharacter::BeginPlay()
{
	Super::BeginPlay();

	if (AbilitySystem)
	{
		AbilitySystem->InitAbilityActorInfo(this, this);
		AbilitySystem->GenericGameplayEventCallbacks.FindOrAdd(PBZCombatTags::Event_GuardSuccess).AddUObject(
			this, &ACombatDummyCharacter::HandleParrySuccessEvent);
	}

	if (CombatAttributes)
	{
		CombatAttributes->OnHealthChanged.AddDynamic(this, &ACombatDummyCharacter::HandleHealthChanged);
		CombatAttributes->OnPostureBroken.AddDynamic(this, &ACombatDummyCharacter::HandlePostureBroken);
		ResetVitals();
	}

	if (ComboComponent)
	{
		if (ReactionComboConfig && !ComboComponent->ComboConfig)
		{
			ComboComponent->ComboConfig = ReactionComboConfig;
		}
		ComboComponent->InitializeWithASC(AbilitySystem);
	}
}

void ACombatDummyCharacter::ResetVitals()
{
	if (CombatAttributes)
	{
		CombatAttributes->SetMaxHealth(InitialHealth);
		CombatAttributes->SetHealth(InitialHealth);
		CombatAttributes->SetMaxPosture(InitialPosture);
		CombatAttributes->SetPosture(InitialPosture);
	}
	ReceivedHitCount = 0;
	GuardBreakCount = 0;
	ParrySuccessCount = 0;
	SetGuarding(false);
	SetParryWindowOpen(false);
}

void ACombatDummyCharacter::SetGuarding(bool bEnableGuard)
{
	if (bIsGuarding == bEnableGuard || !AbilitySystem)
	{
		return;
	}
	bIsGuarding = bEnableGuard;
	if (bEnableGuard)
	{
		AbilitySystem->AddLooseGameplayTag(PBZCombatTags::State_Guarding);
	}
	else
	{
		AbilitySystem->RemoveLooseGameplayTag(PBZCombatTags::State_Guarding);
	}
}

void ACombatDummyCharacter::SetParryWindowOpen(bool bEnableParry)
{
	if (bIsParryOpen == bEnableParry || !AbilitySystem)
	{
		return;
	}
	bIsParryOpen = bEnableParry;
	if (bEnableParry)
	{
		AbilitySystem->AddLooseGameplayTag(PBZCombatTags::Combo_Window_Parry);
	}
	else
	{
		AbilitySystem->RemoveLooseGameplayTag(PBZCombatTags::Combo_Window_Parry);
	}
}

float ACombatDummyCharacter::GetHealth() const
{
	return CombatAttributes ? CombatAttributes->GetHealth() : 0.0f;
}

float ACombatDummyCharacter::GetPosture() const
{
	return CombatAttributes ? CombatAttributes->GetPosture() : 0.0f;
}

void ACombatDummyCharacter::HandleHealthChanged(float OldVal, float NewVal, float MaxVal, AActor* InstigatorActor)
{
	if (NewVal < OldVal)
	{
		++ReceivedHitCount;
	}
}

void ACombatDummyCharacter::HandlePostureBroken(AActor* InstigatorActor)
{
	++GuardBreakCount;
	SetGuarding(false);
}

void ACombatDummyCharacter::HandleParrySuccessEvent(const FGameplayEventData* Payload)
{
	++ParrySuccessCount;
}
