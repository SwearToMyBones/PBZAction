#if WITH_DEV_AUTOMATION_TESTS

#include "Core/PBZPlayerCharacter.h"
#include "Actor/CombatDummyCharacter.h"
#include "Attributes/CombatAttributeSet.h"
#include "Combo/CombatComboComponent.h"
#include "Combo/CombatComboConfig.h"
#include "Input/CombatInputResolverComponent.h"
#include "Abilities/CombatGameplayAbility.h"
#include "CombatTags.h"
#include "AbilitySystemComponent.h"
#include "Animation/AnimInstance.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Misc/AutomationTest.h"
#include "UnrealClient.h"

namespace
{
static FGameplayTag Tag(const TCHAR* Name)
{
	return FGameplayTag::RequestGameplayTag(FName(Name), false);
}

static FString ShortTagName(const FGameplayTag& InTag)
{
	if (!InTag.IsValid())
	{
		return TEXT("None");
	}
	const FString Full = InTag.ToString();
	int32 LastDot = INDEX_NONE;
	return Full.FindLastChar(TEXT('.'), LastDot) ? Full.Mid(LastDot + 1) : Full;
}

/**
 * 黑魔伤（HeiMoShang）完整原版重定向动作实战回归与录屏演示路由：
 * - 普通模式（无 -CaptureCombatVideo）：60 FPS 极速全链路校验
 * - 录屏模式（-CaptureCombatVideo，推荐 30 FPS 960x540）：
 *   完整呈现 5 幕实机演出：
 *   1) A -> (预输入) AA -> AAB -> AABB 复杂多分支派生 + MotionWarp 吸附 + 连续命中木桩
 *   2) DodgeCancel 闪避取消 + MovingCancel 收招
 *   3) 木桩完美弹反（Deflect_success_RM）反弹玩家架势
 *   4) Light+Heavy 组合键必杀 UniqueSkill01 + 击破木桩架势触发破防
 *   5) 跃起空中轻击 AirAttackA 着陆收尾
 */
class FHeiMoShangArenaRoute : public IAutomationLatentCommand
{
public:
	explicit FHeiMoShangArenaRoute(FAutomationTestBase* InTest) : Test(InTest) {}

	virtual bool Update() override
	{
		UWorld* World = GEngine && GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
		if (!World)
		{
			return false;
		}
		APlayerController* PC = World->GetFirstPlayerController();
		APBZPlayerCharacter* Player = PC ? Cast<APBZPlayerCharacter>(PC->GetPawn()) : nullptr;
		if (!Player || !Player->CombatCombo || !Player->CombatInputResolver)
		{
			return false;
		}

		if (!Dummy.IsValid())
		{
			for (TActorIterator<ACombatDummyCharacter> It(World); It; ++It)
			{
				Dummy = *It;
				break;
			}
			if (!Dummy.IsValid())
			{
				Test->AddError(TEXT("No ACombatDummyCharacter found in L_TraversalTest combat arena."));
				return true;
			}
		}

		const bool bCapture = FParse::Param(FCommandLine::Get(), TEXT("CaptureCombatVideo"));
		++Frame;

		if (Stage == 0)
		{
			Player->EquipWeaponByTag(Tag(TEXT("Combat.Weapon.HeiMoShang")));
			if (!Player->CombatCombo->ComboConfig)
			{
				Test->AddError(TEXT("Player->CombatCombo->ComboConfig is null! Run BuildHeiMoShangCombat.py first."));
				return true;
			}
			TArray<FString> Errors;
			if (!Player->CombatCombo->ComboConfig->ValidateComboConfig(Errors))
			{
				for (const FString& Err : Errors)
				{
					Test->AddError(FString::Printf(TEXT("ComboConfig validation error: %s"), *Err));
				}
				return true;
			}

			const FVector DummyLoc = Dummy->GetActorLocation();
			const FVector StartLoc = DummyLoc + FVector(-250.f, 0.f, 0.f);
			Player->SetActorLocationAndRotation(StartLoc, FRotator(0.f, 0.f, 0.f));
			Dummy->SetActorRotation(FRotator(0.f, 180.f, 0.f));
			Dummy->ResetVitals();
			Player->CombatAttributes->SetPosture(100.f);
			Player->GetCharacterMovement()->StopMovementImmediately();

			if (bCapture)
			{
				if (!SideCam.IsValid())
				{
					FActorSpawnParameters SP;
					SP.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
					SideCam = World->SpawnActor<ACameraActor>(ACameraActor::StaticClass(),
						DummyLoc + FVector(-140.f, 470.f, 175.f), FRotator(-14.f, -90.f, 0.f), SP);
					if (SideCam.IsValid())
					{
						SideCam->GetCameraComponent()->FieldOfView = 58.f;
						PC->SetViewTarget(SideCam.Get());
					}
				}
				SmoothEye = DummyLoc + FVector(-130.f, 465.f, 175.f);
				SmoothFocus = (StartLoc + DummyLoc) * 0.5f + FVector(0.f, 0.f, 28.f);
				Stage = 100; // 录屏热身 10 帧展示站姿对峙
				StageFrames = 0;
				return false;
			}

			UE_LOG(LogTemp, Display, TEXT("HEIMOSHANG_TEST_START DummyHP=%.1f DummyPosture=%.1f"),
				Dummy->GetHealth(), Dummy->GetPosture());

			TapSource(Player, PBZCombatTags::Input_Source_Light);
			Stage = 1;
			StageFrames = 0;
			return false;
		}

		++StageFrames;
		auto* Anim = Player->GetMesh() ? Player->GetMesh()->GetAnimInstance() : nullptr;

		// 录屏模式下平滑更新 3/4 跟拍相机并逐帧截图 + 打印 HUD 遥测
		if (bCapture && SideCam.IsValid())
		{
			const FVector P = Player->GetActorLocation();
			const FVector D = Dummy->GetActorLocation();
			const FVector Mid = (P + D) * 0.5f;
			const bool bAirStage = (Stage == 75 || Stage == 8);
			const FVector TargetEye = Mid + (bAirStage ? FVector(-30.f, 540.f, 210.f) : FVector(-40.f, 465.f, 172.f));
			const FVector TargetFocus = Mid + (bAirStage ? FVector(0.f, 0.f, 75.f) : FVector(0.f, 0.f, 28.f));
			constexpr float Dt = 1.f / 30.f;
			SmoothEye = FMath::VInterpTo(SmoothEye, TargetEye, Dt, 5.0f);
			SmoothFocus = FMath::VInterpTo(SmoothFocus, TargetFocus, Dt, 7.0f);
			SideCam->SetActorLocationAndRotation(SmoothEye, (SmoothFocus - SmoothEye).Rotation());

			FString WinStr;
			const FGameplayTagContainer ActiveWins = Player->CombatCombo->GetActiveWindowTags();
			for (const FGameplayTag& W : ActiveWins)
			{
				if (!WinStr.IsEmpty()) WinStr += TEXT(",");
				WinStr += ShortTagName(W);
			}
			if (WinStr.IsEmpty()) WinStr = TEXT("-");

			UE_LOG(LogTemp, Display, TEXT("COMBAT_FRAME idx=%d stage=%d node=%s active=%s win=%s dhp=%.0f dp=%.0f pp=%.0f"),
				CaptureIndex, Stage,
				*ShortTagName(Player->CombatCombo->GetCurrentComboTag()),
				*ShortTagName(Player->CombatCombo->GetActiveAbilityTag()),
				*WinStr, Dummy->GetHealth(), Dummy->GetPosture(), Player->CombatAttributes->GetPosture());

			// 硬性武器离手防飞校验：每帧实时检查剑柄到左右手掌的最小世界距离（只要不是纯抛刀招式，绝不能飞离手掌！）
			if (Player->WeaponMesh && Player->GetMesh())
			{
				const FVector WLoc = Player->WeaponMesh->GetComponentLocation();
				const FVector HRLoc = Player->GetMesh()->GetSocketLocation(TEXT("hand_r"));
				const FVector HLLoc = Player->GetMesh()->GetSocketLocation(TEXT("hand_l"));
				const float MinHandDist = FMath::Min(FVector::Dist(WLoc, HRLoc), FVector::Dist(WLoc, HLLoc));
				if (MinHandDist > MaxRecordedHandDist)
				{
					MaxRecordedHandDist = MinHandDist;
					WorstHandDistFrame = CaptureIndex;
					WorstHandDistNode = ShortTagName(Player->CombatCombo->GetCurrentComboTag());
				}
			}

			FScreenshotRequest::RequestScreenshot(
				FString::Printf(TEXT("CombatFrame%05d"), CaptureIndex++), false, false);
		}

		// ---- 阶段 100（仅录屏）：10 帧开场对峙 ----
		if (Stage == 100)
		{
			if (StageFrames >= 12)
			{
				UE_LOG(LogTemp, Display, TEXT("HEIMOSHANG_TEST_START DummyHP=%.1f DummyPosture=%.1f"),
					Dummy->GetHealth(), Dummy->GetPosture());
				TapSource(Player, PBZCombatTags::Input_Source_Light);
				Stage = 1;
				StageFrames = 0;
			}
			return false;
		}

		// ---- 阶段 1：AttackA -> 预输入窗口缓存 Light -> 自动派生成 AttackAA ----
		if (Stage == 1)
		{
			if (Anim && Anim->IsAnyMontagePlaying())
			{
				bSawRealMontage = true;
			}
			if (!bBufferedAA && Player->CombatCombo->HasWindowTag(PBZCombatTags::Combo_Window_Preinput))
			{
				TapSource(Player, PBZCombatTags::Input_Source_Light);
				bBufferedAA = true;
			}
			if (Player->CombatCombo->GetCurrentComboTag() == Tag(TEXT("CombatCombo.Node.HeiMoShang.AttackAA")))
			{
				UE_LOG(LogTemp, Display, TEXT("HEIMOSHANG_NODE AttackAA Frame=%d DummyHP=%.1f"), Frame, Dummy->GetHealth());
				Stage = 2;
				StageFrames = 0;
			}
			else if (StageFrames > 180)
			{
				Test->AddError(FString::Printf(TEXT("Stage 1 timeout waiting for AttackAA (Current=%s)"),
					*Player->CombatCombo->GetCurrentComboTag().ToString()));
				return true;
			}
		}
		// ---- 阶段 2：AttackAA -> ComboWindow 按 Heavy -> 派生 AttackAAB ----
		else if (Stage == 2)
		{
			if (!bSentAAB && Player->CombatCombo->HasWindowTag(PBZCombatTags::Combo_Window_Combo))
			{
				TapSource(Player, PBZCombatTags::Input_Source_Heavy);
				bSentAAB = true;
			}
			if (Player->CombatCombo->GetCurrentComboTag() == Tag(TEXT("CombatCombo.Node.HeiMoShang.AttackAAB")))
			{
				UE_LOG(LogTemp, Display, TEXT("HEIMOSHANG_NODE AttackAAB Frame=%d DummyHP=%.1f"), Frame, Dummy->GetHealth());
				Stage = 3;
				StageFrames = 0;
			}
			else if (StageFrames > 180)
			{
				Test->AddError(FString::Printf(TEXT("Stage 2 timeout waiting for AttackAAB (Current=%s)"),
					*Player->CombatCombo->GetCurrentComboTag().ToString()));
				return true;
			}
		}
		// ---- 阶段 3：AttackAAB -> ComboWindow 按 Heavy -> 派生 AttackAABB ----
		else if (Stage == 3)
		{
			if (!bSentAABB && Player->CombatCombo->HasWindowTag(PBZCombatTags::Combo_Window_Combo))
			{
				TapSource(Player, PBZCombatTags::Input_Source_Heavy);
				bSentAABB = true;
			}
			if (Player->CombatCombo->GetCurrentComboTag() == Tag(TEXT("CombatCombo.Node.HeiMoShang.AttackAABB")))
			{
				UE_LOG(LogTemp, Display, TEXT("HEIMOSHANG_NODE AttackAABB Frame=%d DummyHP=%.1f DummyPosture=%.1f"),
					Frame, Dummy->GetHealth(), Dummy->GetPosture());
				Stage = 4;
				StageFrames = 0;
			}
			else if (StageFrames > 260)
			{
				Test->AddError(FString::Printf(TEXT("Stage 3 timeout waiting for AttackAABB (Current=%s)"),
					*Player->CombatCombo->GetCurrentComboTag().ToString()));
				return true;
			}
		}
		// ---- 阶段 4：在 AttackAABB 命中后用 DodgeCancel 闪避取消 ----
		else if (Stage == 4)
		{
			const int32 MinWait = bCapture ? 24 : 35;
			if (!bSentDodge && StageFrames > MinWait && Player->CombatCombo->HasWindowTag(PBZCombatTags::Combo_Window_DodgeCancel))
			{
				TapSource(Player, PBZCombatTags::Input_Source_Dodge);
				bSentDodge = true;
			}
			if (bSentDodge && Player->CombatCombo->GetActiveAbilityTag() == Tag(TEXT("CombatCombo.Ability.HeiMoShang.Dodge")))
			{
				UE_LOG(LogTemp, Display, TEXT("HEIMOSHANG_DODGE_CANCEL Frame=%d"), Frame);
				Stage = 5;
				StageFrames = 0;
			}
			else if (StageFrames > 280)
			{
				Test->AddError(FString::Printf(TEXT("Stage 4 timeout waiting for DodgeCancel (Active=%s)"),
					*Player->CombatCombo->GetActiveAbilityTag().ToString()));
				return true;
			}
		}
		// ---- 阶段 5：Dodge 播完/MovingCancel 回 Entry -> 开启木桩完美弹反测试 ----
		else if (Stage == 5)
		{
			if ((!bCapture || StageFrames >= 14) && Player->CombatCombo->HasWindowTag(PBZCombatTags::Combo_Window_MovingCancel))
			{
				Player->CombatCombo->NotifyMoveCancelInput();
			}
			if (!Player->CombatCombo->IsExecutingCombatAbility())
			{
				Test->TestTrue(TEXT("Real PBZ HeiMoShang Montage played on Manny"), bSawRealMontage);
				Test->TestTrue(TEXT("Combo chain damaged Dummy Health"), Dummy->GetHealth() < Dummy->InitialHealth);
				Test->TestTrue(TEXT("Combo chain broke or significantly damaged Dummy Posture"),
					Dummy->GetPosture() < Dummy->InitialPosture || Dummy->GetGuardBreakCount() > 0);

				Dummy->ResetVitals();
				Dummy->SetParryWindowOpen(true);
				Player->CombatAttributes->SetPosture(100.f);
				const FVector DummyLoc = Dummy->GetActorLocation();
				Player->SetActorLocationAndRotation(DummyLoc + FVector(-140.f, 0.f, 0.f), FRotator(0.f, 0.f, 0.f));
				TapSource(Player, PBZCombatTags::Input_Source_Light);
				Stage = 6;
				StageFrames = 0;
			}
			else if (StageFrames > 160)
			{
				Test->AddError(TEXT("Stage 5 timeout waiting for Dodge to end."));
				return true;
			}
		}
		// ---- 阶段 6：验证完美弹反生效 -> 录屏停留展示弹反动作，然后放 Light+Heavy 组合键必杀 UniqueSkill01 ----
		else if (Stage == 6)
		{
			if (!bParryVerified && Dummy->GetParrySuccessCount() >= 1)
			{
				bParryVerified = true;
				ParryHoldFrames = 0;
				Test->TestEqual(TEXT("Dummy took 0 HP damage on perfect parry"), Dummy->GetHealth(), Dummy->InitialHealth);
				Test->TestTrue(TEXT("Player lost posture on perfect parry reflect"), Player->CombatAttributes->GetPosture() < 100.f);
				UE_LOG(LogTemp, Display, TEXT("HEIMOSHANG_PARRY_OK PlayerPosture=%.1f Frame=%d"),
					Player->CombatAttributes->GetPosture(), Frame);
			}

			if (bParryVerified)
			{
				++ParryHoldFrames;
				if (!bCapture || ParryHoldFrames >= 24)
				{
					Dummy->SetParryWindowOpen(false);
					Player->CombatCombo->OpenWindow(PBZCombatTags::Combo_Window_MovingCancel);
					Player->CombatCombo->NotifyMoveCancelInput();

					// 轻+重组合键 -> UniqueSkill01
					const FVector DummyLoc = Dummy->GetActorLocation();
					Player->SetActorLocationAndRotation(DummyLoc + FVector(-190.f, 0.f, 0.f), FRotator(0.f, 0.f, 0.f));
					Player->CombatInputResolver->NotifySourceInput(PBZCombatTags::Input_Source_Light, ECombatInputTriggerEvent::Started);
					Player->CombatInputResolver->NotifySourceInput(PBZCombatTags::Input_Source_Heavy, ECombatInputTriggerEvent::Started);
					Player->CombatInputResolver->FlushPendingIntents();
					Player->CombatInputResolver->NotifySourceInput(PBZCombatTags::Input_Source_Light, ECombatInputTriggerEvent::Completed);
					Player->CombatInputResolver->NotifySourceInput(PBZCombatTags::Input_Source_Heavy, ECombatInputTriggerEvent::Completed);

					Test->TestEqual(TEXT("Light+Heavy chord triggered UniqueSkill01"),
						Player->CombatCombo->GetCurrentComboTag(), Tag(TEXT("CombatCombo.Node.HeiMoShang.UniqueSkill01")));
					UE_LOG(LogTemp, Display, TEXT("HEIMOSHANG_UNIQUE_SKILL Frame=%d"), Frame);
					Stage = 7;
					StageFrames = 0;
				}
			}
			else if (StageFrames > 140)
			{
				Test->AddError(FString::Printf(TEXT("Stage 6 timeout waiting for Dummy ParrySuccess (ParryCount=%d, Active=%s)"),
					Dummy->GetParrySuccessCount(), *Player->CombatCombo->GetActiveAbilityTag().ToString()));
				return true;
			}
		}
		// ---- 阶段 7：UniqueSkill01 演出 -> 先自然起跳滞空（Stage 75），再在空中按轻击触发 AirAttackA ----
		else if (Stage == 7)
		{
			if (!bCapture || StageFrames >= 48)
			{
				Player->CombatCombo->OpenWindow(PBZCombatTags::Combo_Window_MovingCancel);
				Player->CombatCombo->NotifyMoveCancelInput();
				if (bCapture)
				{
					// 让角色先自然起跳升空 6 帧（约 0.2s），由 OnMovementModeChanged 自动挂上 State.InAir，再出空击！
					const FVector DummyLoc = Dummy->GetActorLocation();
					Player->SetActorLocationAndRotation(DummyLoc + FVector(-250.f, 0.f, 0.f), FRotator(0.f, 0.f, 0.f));
					Player->GetCharacterMovement()->StopMovementImmediately();
					if (Anim) { Anim->StopAllMontages(0.05f); }
					Player->LaunchCharacter(FVector(0.f, 0.f, 340.f), false, true);
					Stage = 75;
					StageFrames = 0;
				}
				else
				{
					Player->AbilitySystem->AddLooseGameplayTag(PBZCombatTags::State_InAir);
					TapSource(Player, PBZCombatTags::Input_Source_Light);
					Test->TestEqual(TEXT("InAir Light triggered AirAttackA"),
						Player->CombatCombo->GetCurrentComboTag(), Tag(TEXT("CombatCombo.Node.HeiMoShang.AirAttackA")));
					UE_LOG(LogTemp, Display, TEXT("HEIMOSHANG_AIR_ATTACK Frame=%d"), Frame);
					Stage = 8;
					StageFrames = 0;
				}
			}
		}
		// ---- 阶段 75（仅录屏）：自然起跳滞空 6 帧 -> 空中按轻击触发原版 Hun_Long_JumpAttackA ----
		else if (Stage == 75)
		{
			if (StageFrames >= 6)
			{
				if (!Player->AbilitySystem->HasMatchingGameplayTag(PBZCombatTags::State_InAir))
				{
					Player->AbilitySystem->AddLooseGameplayTag(PBZCombatTags::State_InAir);
				}
				TapSource(Player, PBZCombatTags::Input_Source_Light);
				Test->TestEqual(TEXT("InAir Light triggered AirAttackA"),
					Player->CombatCombo->GetCurrentComboTag(), Tag(TEXT("CombatCombo.Node.HeiMoShang.AirAttackA")));
				UE_LOG(LogTemp, Display, TEXT("HEIMOSHANG_AIR_ATTACK Frame=%d"), Frame);
				Stage = 8;
				StageFrames = 0;
			}
		}
		// ---- 阶段 8：AirAttackA 完整空中翻身下劈 + 5x 重力砸地收尾 ----
		else if (Stage == 8)
		{
			if (!bCapture || StageFrames >= 38)
			{
				Player->AbilitySystem->RemoveLooseGameplayTag(PBZCombatTags::State_InAir);
				if (SideCam.IsValid())
				{
					PC->SetViewTarget(Player);
					SideCam->Destroy();
				}
				if (bCapture)
				{
					UE_LOG(LogTemp, Display, TEXT("HEIMOSHANG_WEAPON_AUDIT MaxHandDist=%.2fcm WorstFrame=%d WorstNode=%s"),
						MaxRecordedHandDist, WorstHandDistFrame, *WorstHandDistNode);
					Test->TestTrue(
						FString::Printf(TEXT("Weapon stayed glued to hand_r or hand_l across all captured frames (max=%.1fcm at F%d %s)"),
							MaxRecordedHandDist, WorstHandDistFrame, *WorstHandDistNode),
						MaxRecordedHandDist <= 28.0f);
				}
				UE_LOG(LogTemp, Display, TEXT("HEIMOSHANG_TEST_ALL_PASS Frames=%d"), Frame);
				return true;
			}
		}

		return false;
	}

private:
	static void TapSource(APBZPlayerCharacter* Player, FGameplayTag SourceTag)
	{
		Player->CombatInputResolver->NotifySourceInput(SourceTag, ECombatInputTriggerEvent::Started);
		Player->CombatInputResolver->FlushPendingIntents();
		Player->CombatInputResolver->NotifySourceInput(SourceTag, ECombatInputTriggerEvent::Completed);
	}

	FAutomationTestBase* Test = nullptr;
	TWeakObjectPtr<ACombatDummyCharacter> Dummy;
	TWeakObjectPtr<ACameraActor> SideCam;
	FVector SmoothEye = FVector::ZeroVector;
	FVector SmoothFocus = FVector::ZeroVector;
	int32 Frame = 0;
	int32 Stage = 0;
	int32 StageFrames = 0;
	int32 ParryHoldFrames = 0;
	int32 CaptureIndex = 0;
	float MaxRecordedHandDist = 0.0f;
	int32 WorstHandDistFrame = -1;
	FString WorstHandDistNode;
	bool bSawRealMontage = false;
	bool bBufferedAA = false;
	bool bSentAAB = false;
	bool bSentAABB = false;
	bool bSentDodge = false;
	bool bParryVerified = false;
};
} // namespace

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPlayHeiMoShangArenaTest,
	"PhantomZeroAction.Combat.PlayHeiMoShangArena",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FPlayHeiMoShangArenaTest::RunTest(const FString& Parameters)
{
	ADD_LATENT_AUTOMATION_COMMAND(FHeiMoShangArenaRoute(this));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
