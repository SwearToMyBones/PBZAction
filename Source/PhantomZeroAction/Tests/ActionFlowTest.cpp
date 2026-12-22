#if WITH_DEV_AUTOMATION_TESTS
#include "Abilities/TraversalTags.h"
#include "AbilitySystemComponent.h"
#include "Animation/AnimInstance.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "CombatTags.h"
#include "Combo/CombatComboComponent.h"
#include "Combo/CombatWeaponDefinition.h"
#include "Presentation/WeaponPresentationComponent.h"
#include "Engine/StaticMesh.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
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
#include "Traversal/Wall/WallTraversalComponent.h"
#include "UnrealClient.h"

namespace
{
// Only setup moves the pawn. Every action, including switching during a strike, goes through Enhanced Input.
class FActionFlowRoute : public IAutomationLatentCommand
{
public:
    FActionFlowRoute(FAutomationTestBase* InTest, bool bWallRoute) : Test(InTest), bWall(bWallRoute) {}

    bool Update() override
    {
        auto* World = GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
        auto* PC = World ? World->GetFirstPlayerController() : nullptr;
        auto* Player = PC ? Cast<APBZPlayerCharacter>(PC->GetPawn()) : nullptr;
        if (!Test->TestNotNull(TEXT("Local character"), Player))
            return true;
        auto* ASC = Player->GetAbilitySystemComponent();
        auto* Climb = Player->LadderTraversal.Get();
        auto* Coord = Player->TraversalCoordinator.Get();
        auto* Movement = Player->GetCharacterMovement();
        const bool bTraversal = ASC->HasMatchingGameplayTag(TraversalTags::Active);
        const bool bCombat = ASC->HasMatchingGameplayTag(PBZCombatTags::State_Active);
        const double Now = World->GetTimeSeconds();
        const double Age = Now - Start;
        auto Tap = [PC](FKey Key) { TraversalTests::Tap(PC, Key); };
        auto Press = [PC](FKey Key, bool bHeld)
        {
            PC->InputKey(FInputKeyEventArgs::CreateSimulated(Key, bHeld ? IE_Pressed : IE_Released, bHeld ? 1.f : 0.f));
        };
        if (Phase && (Age > 5.0 || (bCombat && bTraversal)))
        {
            Test->AddError(FString::Printf(TEXT("Flow phase %d combat=%d traversal=%d at %s clip=%s"),
                Phase, bCombat, bTraversal, *Player->GetActorLocation().ToString(), *Climb->Action.ToString()));
            return true;
        }
        const FVector Hand = Player->GetMesh()->GetSocketLocation(TEXT("hand_r"));
        if ((Phase == 4 || Phase == 12) && !bCombat && !bTraversal && World->GetDeltaSeconds() > 0.f)
        {
            // Only measure the return to idle, not the attack itself or the initial teleport.
            PeakReturnSpeed = FMath::Max(PeakReturnSpeed,
                FVector::Dist(LastHand, Hand) / World->GetDeltaSeconds());
        }
        LastHand = Hand;
        if (bTraversal && !bHitTerrain)
        {
            for (const auto* Mesh : {Player->WeaponMesh.Get(), Player->LeftWeaponMesh.Get()})
            {
                if (!Mesh->GetStaticMesh())
                    continue;
                // Mesh local Z runs along the grip and blade. A centre line is a conservative regression
                // check for deep penetration, not a replacement for inspecting the rendered silhouettes.
                const FBox Box = Mesh->GetStaticMesh()->GetBoundingBox();
                const auto& Transform = Mesh->GetComponentTransform();
                FHitResult Hit;
                if (World->LineTraceSingleByChannel(Hit,
                    Transform.TransformPosition(FVector(0, 0, Box.Min.Z)),
                    Transform.TransformPosition(FVector(0, 0, Box.Max.Z)),
                    ECC_WorldStatic, FCollisionQueryParams(NAME_None, false, Player)))
                {
                    bHitTerrain = true;
                    Test->AddError(FString::Printf(TEXT("Weapon intersects %s at %s phase %d age %.3f"),
                        *GetNameSafe(Hit.GetActor()), *Hit.Location.ToCompactString(), Phase, Age));
                }
            }
        }
        if (Phase && Cam.IsValid())
        {
            const FVector Center = Player->GetActorLocation() + FVector(0,0,6);
            const FVector Eye = Center + Facing.RotateVector(FVector(-166,360,48));
            Cam->SetActorLocationAndRotation(Eye, (Center - Eye).Rotation());
            const FVector Blade = Player->WeaponMesh->GetComponentLocation();
            UE_LOG(LogTemp, Display, TEXT("FLOW %04d p=%d t=%.3f slot=%d c=%d tr=%d clip=%s hand=%s mesh=%s visible=%d/%d"),
                Frame, Phase, Age, Player->CurrentWeaponIndex, bCombat, bTraversal,
                *Climb->Action.ToString(), *Hand.ToCompactString(), *Blade.ToCompactString(),
                Player->WeaponMesh->IsVisible(), Player->LeftWeaponMesh->IsVisible());
            FScreenshotRequest::RequestScreenshot(FPaths::ConvertRelativePathToFull(
                CaptureDir / FString::Printf(TEXT("%04d.png"), Frame++)), false, false);
        }
        FVector Anchor;
        int32 NextPhase = Phase + 1;
        switch (Phase)
        {
        case 0:
        {
            Facing = FRotator(0,-90,0);
            FVector Spawn(1400,-1040,100);
            if (!bWall)
            {
                TActorIterator<ALadderActor> Ladder(World);
                if (!Ladder)
                {
                    Test->AddError(TEXT("Missing ladder"));
                    return true;
                }
                Facing = Ladder->GetActorRotation();
                Spawn = Ladder->Landing(false) + FVector::UpVector *
                    (Player->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() + 2);
            }
            Player->SetActorLocationAndRotation(Spawn, Facing, false, nullptr, ETeleportType::TeleportPhysics);
            Player->GetMesh()->VisibilityBasedAnimTickOption =
                EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
            Movement->StopMovementImmediately();
            PC->SetControlRotation(Facing);
            if (FParse::Param(FCommandLine::Get(), TEXT("ActionFlowCapture")))
            {
                CaptureDir = FPaths::ProjectSavedDir() / TEXT("ActionFlow") /
                    FDateTime::Now().ToString(TEXT("%Y%m%d-%H%M%S")) / (bWall ? TEXT("Wall") : TEXT("Ladder"));
                IFileManager::Get().MakeDirectory(*CaptureDir, true);
                Cam = World->SpawnActor<ACameraActor>();
                Cam->GetCameraComponent()->SetFieldOfView(58);
                PC->SetViewTarget(Cam.Get());
            }
            Tap(EKeys::Six);
            break;
        }
        case 1:
            if (Age < .45 || !Movement->IsMovingOnGround()) return false;
            Test->TestEqual(TEXT("Long blade equipped"), Player->CurrentWeaponIndex, 5);
            if (bWall)
            {
                Tap(EKeys::E);
                NextPhase = 5;
                break;
            }
            Tap(EKeys::LeftMouseButton);
            break;
        case 2:
            if (!bCombat) return false;
            Tap(EKeys::E);
            break;
        case 3:
            if (Age < .22) return false;
            Test->TestTrue(TEXT("Strike survived E"), bCombat && !bTraversal);
            Tap(EKeys::Five);
            break;
        case 4:
            if (Age < .21 || bCombat) return false;
            Test->TestEqual(TEXT("Swap during strike"), Player->CurrentWeaponIndex, 4);
            Test->TestTrue(TEXT("Ladder available after swap"), Coord->QueryInteraction(Anchor) == ETraversalAction::Ladder);
            Tap(EKeys::E);
            break;
        case 5:
            if (!bTraversal) return false;
            Test->TestTrue(TEXT("Correct interaction"), bWall ? Player->WallTraversal->Active() : Climb->State != ELadderState::Ground);
            Tap(EKeys::Tab);
            Tap(EKeys::LeftMouseButton);
            break;
        case 6:
            if (Age < .28) return false;
            Test->TestEqual(TEXT("Traversal keeps equipment"), Player->CurrentWeaponIndex, bWall ? 5 : 4);
            Test->TestFalse(TEXT("Blocked click stays blocked"), bCombat);
            if (!bCheckedCarry)
            {
                const auto* Weapon = Player->ActiveWeaponDef.Get();
                if (!Test->TestTrue(TEXT("Equipped weapon has carry socket"), Weapon && !Weapon->CarrySocket.IsNone()))
                    return true;
                Test->TestEqual(TEXT("Main hand free"), Player->WeaponMesh->GetAttachSocketName(), Weapon->CarrySocket);
                if (Weapon->LeftHandMesh)
                    Test->TestEqual(TEXT("Off hand free"), Player->LeftWeaponMesh->GetAttachSocketName(), Weapon->CarrySocket);
                bCheckedCarry = true;
            }
            if (bWall)
            {
                NextPhase = 9;
                break;
            }
            if (Climb->State != ELadderState::Holding) return false;
            Press(EKeys::W, true);
            break;
        case 7:
            if (Climb->State != ELadderState::Climbing) return false;
            Press(EKeys::W, false);
            break;
        case 8:
            if (Climb->State != ELadderState::Holding || Climb->Step < 1) return false;
            Press(EKeys::S, true);
            break;
        case 9:
            if (bTraversal || !Movement->IsMovingOnGround()) return false;
            if (!bWall) Press(EKeys::S, false);
            Test->TestFalse(TEXT("No buffered attack on release"), bCombat);
            // The first grounded frame can precede the draw contact. Never delay the attack input.
            if (Player->WeaponMesh->GetAttachSocketName() != TEXT("hand_r"))
            {
                Test->TestTrue(TEXT("Drawing from carry socket"), Player->WeaponPresentation->IsTransferring() &&
                    Player->WeaponMesh->GetAttachSocketName() == Player->ActiveWeaponDef->CarrySocket);
            }
            Tap(EKeys::RightMouseButton);
            break;
        case 10:
            if (!bCombat) return false;
            UE_LOG(LogTemp, Display, TEXT("FLOW_ATTACK carry=%d transition=%d grip=%s"),
                Player->WeaponPresentation->IsOnBack(), Player->WeaponPresentation->IsTransferring(),
                *Player->WeaponMesh->GetAttachSocketName().ToString());
            Test->TestFalse(TEXT("Attack takes over from draw"), Player->WeaponPresentation->IsTransferring());
            Test->TestEqual(TEXT("Weapon restored"), Player->WeaponMesh->GetAttachSocketName(), FName(TEXT("hand_r")));
            if (Player->LeftWeaponMesh->GetStaticMesh())
                Test->TestEqual(TEXT("Off hand restored"), Player->LeftWeaponMesh->GetAttachSocketName(), FName(TEXT("hand_l")));
            break;
        case 11:
            if (Age < .35) return false;
            Tap(EKeys::Tab);
            break;
        case 12:
            if (Age < .85) return false;
            Test->TestFalse(TEXT("Swap completed before checking idle"), Player->WeaponPresentation->IsTransferring());
            const auto* Main = Player->WeaponMesh.Get();
            if (Main->GetStaticMesh())
            {
                const FVector Tip = Main->GetComponentTransform().TransformPosition(
                    FVector(0, 0, Main->GetStaticMesh()->GetBoundingBox().Max.Z));
                const auto& Floor = Movement->CurrentFloor.HitResult;
                Test->TestTrue(TEXT("Idle weapon tip clears floor"),
                    FVector::DotProduct(Tip - Floor.ImpactPoint, Floor.ImpactNormal) > 0);
                // 30 Hz 对照中异常翻转会让手腕在一帧跳过约半米。保留高速正常收势的余量。
                Test->TestTrue(TEXT("No single-frame wrist reversal on switch"), PeakReturnSpeed < 1200.0);
                UE_LOG(LogTemp, Display, TEXT("FLOW_SUMMARY peakReturnCmPerSec=%.2f idleTip=%s feetZ=%.2f"),
                    PeakReturnSpeed, *Tip.ToCompactString(),
                    Player->GetActorLocation().Z - Player->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
            }
            Test->TestEqual(TEXT("Cycle after terrain"), Player->CurrentWeaponIndex, bWall ? 0 : 5);
            if (Cam.IsValid())
            {
                PC->SetViewTarget(Player);
                Cam->Destroy();
            }
            return true;
        }
        Start = Now;
        Phase = NextPhase;
        return false;
    }
private:
    FAutomationTestBase* Test;
    bool bWall;
    bool bCheckedCarry = false;
    bool bHitTerrain = false;
    FVector LastHand = FVector::ZeroVector;
    double PeakReturnSpeed = 0;
    FRotator Facing = FRotator::ZeroRotator;
    TWeakObjectPtr<ACameraActor> Cam;
    FString CaptureDir;
    int32 Phase = 0, Frame = 0;
    double Start = 0;
};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FActionFlowLadderTest, "PhantomZeroAction.Traversal.FlowLadder",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
bool FActionFlowLadderTest::RunTest(const FString& Parameters)
{
    ADD_LATENT_AUTOMATION_COMMAND(FActionFlowRoute(this, false));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FActionFlowWallTest, "PhantomZeroAction.Traversal.FlowWall",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)
bool FActionFlowWallTest::RunTest(const FString& Parameters)
{
    ADD_LATENT_AUTOMATION_COMMAND(FActionFlowRoute(this, true));
    return true;
}
#endif
