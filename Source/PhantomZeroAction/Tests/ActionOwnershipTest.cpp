#if WITH_DEV_AUTOMATION_TESTS

#include "Abilities/TraversalGameplayAbility.h"
#include "Abilities/TraversalTags.h"
#include "AbilitySystemComponent.h"
#include "Animation/AnimInstance.h"
#include "CombatTags.h"
#include "Combo/CombatComboComponent.h"
#include "Combo/CombatWeaponDefinition.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Core/PBZPlayerCharacter.h"
#include "Core/TraversalCoordinatorComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Misc/AutomationTest.h"
#include "Tests/TraversalTestInput.h"
#include "Traversal/Ladder/LadderActor.h"
#include "Traversal/Ladder/LadderTraversalComponent.h"

namespace
{
class FActionOwnershipProbe : public IAutomationLatentCommand
{
public:
    explicit FActionOwnershipProbe(FAutomationTestBase* InTest) : Test(InTest) {}

    bool Update() override
    {
        UWorld* World = GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
        auto* PC = World ? World->GetFirstPlayerController() : nullptr;
        auto* Player = PC ? Cast<APBZPlayerCharacter>(PC->GetPawn()) : nullptr;
        if (!Player || Player->WeaponLoadout.Num() < 2 || !Player->GetMesh()->GetAnimInstance())
        {
            Test->AddError(TEXT("Expected player with two weapons and an animation instance"));
            return true;
        }
        auto* ASC = Player->GetAbilitySystemComponent();
        auto* Combo = Player->CombatCombo.Get();
        auto* Anim = Player->GetMesh()->GetAnimInstance();
        auto* Ladder = Player->LadderTraversal.Get();
        auto* Coordinator = Player->TraversalCoordinator.Get();
        const double Now = World->GetTimeSeconds();
        if (Phase && Now > Deadline)
        {
            Test->AddError(FString::Printf(TEXT("Timeout in ownership phase %d"), Phase));
            return true;
        }
        if (Now < WaitUntil)
            return false;

        FVector Anchor;
        switch (Phase)
        {
        case 0:
        {
            TActorIterator<ALadderActor> Target(World);
            if (!Target)
            {
                Test->AddError(TEXT("Training ladder missing"));
                return true;
            }
            Deadline = Now + 12;
            Player->SetActorLocation(Target->Landing(false) +
                FVector::UpVector * (Player->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 2));
            Player->GetCharacterMovement()->StopMovementImmediately();
            ASC->AddLooseGameplayTag(PBZCombatTags::State_AirAttackUsed);
            Player->GetCharacterMovement()->SetMovementMode(MOVE_Falling);
            TraversalTests::Tap(PC, EKeys::Two);
            WaitUntil = Now + 0.2;
            break;
        }
        case 1:
        {
            if (!Player->GetCharacterMovement()->IsMovingOnGround())
                return false;
            Test->TestEqual(TEXT("Landing respects other tag owners"), ASC->GetTagCount(PBZCombatTags::State_AirAttackUsed), 1);
            ASC->RemoveLooseGameplayTag(PBZCombatTags::State_AirAttackUsed);
            Test->TestEqual(TEXT("Enhanced Input selects slot two"), Player->CurrentWeaponIndex, 1);
            ASC->AddLooseGameplayTag(PBZCombatTags::BlockActivation);
            Test->TestFalse(TEXT("External combat block"), Combo->TryHandleIntent(PBZCombatTags::Input_Intent_Light));
            ASC->RemoveLooseGameplayTag(PBZCombatTags::BlockActivation);
            Test->TestTrue(TEXT("Ladder prompt before attack"), Coordinator->QueryInteraction(Anchor) == ETraversalAction::Ladder);
            if (!Test->TestTrue(TEXT("Start real light attack"), Combo->TryHandleIntent(PBZCombatTags::Input_Intent_Light)))
                return true;
            Test->TestTrue(TEXT("Combat active"), ASC->HasMatchingGameplayTag(PBZCombatTags::State_Active));
            Test->TestTrue(TEXT("Attack hides prompt"), Coordinator->QueryInteraction(Anchor) == ETraversalAction::None);
            Test->TestFalse(TEXT("Direct ladder request blocked"), Ladder->TryInteract());
            int32 Blocked = 0;
            for (const FGameplayAbilitySpec& Spec : ASC->GetActivatableAbilities())
                if (Spec.Ability && Spec.Ability->IsA<UTraversalGameplayAbility>() &&
                    !Spec.Ability->DoesAbilitySatisfyTagRequirements(*ASC))
                    ++Blocked;
            Test->TestEqual(TEXT("All traversal GAs reject combat, including automatic entries"), Blocked, 8);

            auto* Attack = Anim->GetCurrentActiveMontage();
            Test->TestNotNull(TEXT("Attack montage started"), Attack);
            Test->TestTrue(TEXT("Combat hot swap supported"), Player->EquipWeaponByIndex(0));
            Test->TestFalse(TEXT("Old ability released"), ASC->HasMatchingGameplayTag(PBZCombatTags::State_Active));
            Test->TestFalse(TEXT("Old montage blending out"), Attack && Anim->Montage_IsPlaying(Attack));
            WaitUntil = Now + 0.35;
            break;
        }
        case 2:
            if (!Test->TestTrue(TEXT("Can now enter ladder"), Coordinator->TryInteract()))
                return true;
            break;
        case 3:
        {
            if (Ladder->State != ELadderState::Holding)
                return false;
            Test->TestTrue(TEXT("Ladder grants combat lock"), ASC->HasMatchingGameplayTag(PBZCombatTags::BlockActivation));
            Test->TestFalse(TEXT("No attacks on ladder"), Combo->TryHandleIntent(PBZCombatTags::Input_Intent_Light));
            Test->TestFalse(TEXT("No direct definition swap"), Player->EquipWeaponDefinition(Player->WeaponLoadout[1]));
            Test->TestFalse(TEXT("No tag swap"), Player->EquipWeaponByTag(Player->WeaponLoadout[1]->WeaponTag));
            Test->TestFalse(TEXT("No slot swap"), Player->EquipWeaponByIndex(1));
            Test->TestFalse(TEXT("No cycle"), Player->CycleNextWeapon());
            TraversalTests::Tap(PC, EKeys::Tab);
            WaitUntil = Now + 0.25;
            break;
        }
        case 4:
            Test->TestEqual(TEXT("Tab blocked during traversal"), Player->CurrentWeaponIndex, 0);
            Test->TestTrue(TEXT("No montage interruption"), Ladder->State == ELadderState::Holding && Anim->IsAnyMontagePlaying());
            Test->TestTrue(TEXT("Combo still belongs to equipped weapon"),
                Combo->ComboConfig == Player->WeaponLoadout[0]->ComboConfig);
            ASC->AddLooseGameplayTag(TraversalTags::BlockWeaponSwitch);
            ASC->CancelAllAbilities();
            Test->TestEqual(TEXT("External switch lock survives"), ASC->GetTagCount(TraversalTags::BlockWeaponSwitch), 1);
            Test->TestFalse(TEXT("Explicit lock blocks swap"), Player->CycleNextWeapon());
            ASC->RemoveLooseGameplayTag(TraversalTags::BlockWeaponSwitch);
            Test->TestFalse(TEXT("Combat lock released"), ASC->HasMatchingGameplayTag(PBZCombatTags::BlockActivation));
            TraversalTests::Tap(PC, EKeys::Tab);
            WaitUntil = Now + 0.25;
            break;
        case 5:
            Test->TestEqual(TEXT("Tab works after release"), Player->CurrentWeaponIndex, 1);
            return true;
        }
        ++Phase;
        return false;
    }

private:
    FAutomationTestBase* Test;
    int32 Phase = 0;
    double Deadline = 0;
    double WaitUntil = 0;
};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FActionOwnershipTest, "PhantomZeroAction.Traversal.ActionOwnership",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

bool FActionOwnershipTest::RunTest(const FString& Parameters)
{
    ADD_LATENT_AUTOMATION_COMMAND(FActionOwnershipProbe(this));
    return true;
}
#endif
