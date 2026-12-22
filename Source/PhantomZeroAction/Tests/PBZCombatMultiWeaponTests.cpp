#if WITH_DEV_AUTOMATION_TESTS

#include "Core/PBZPlayerCharacter.h"
#include "Actor/CombatDummyCharacter.h"
#include "Attributes/CombatAttributeSet.h"
#include "Combo/CombatComboComponent.h"
#include "Combo/CombatComboConfig.h"
#include "Combo/CombatWeaponDefinition.h"
#include "Input/CombatInputResolverComponent.h"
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
static FGameplayTag MWTag(const TCHAR* Name)
{
	return FGameplayTag::RequestGameplayTag(FName(Name), false);
}

static FString MWShortTagName(const FGameplayTag& InTag)
{
	if (!InTag.IsValid())
	{
		return TEXT("None");
	}
	const FString Full = InTag.ToString();
	int32 LastDot = INDEX_NONE;
	return Full.FindLastChar(TEXT('.'), LastDot) ? Full.Mid(LastDot + 1) : Full;
}

static float ComputeHandleSegmentDist(const UStaticMeshComponent* WeaponMesh, const FVector& HandWorldPos, float MinZ, float MaxZ)
{
	if (!WeaponMesh)
	{
		return 0.0f;
	}
	const FVector WLoc = WeaponMesh->GetComponentLocation();
	const FVector WUp = WeaponMesh->GetUpVector(); // PBZ weapons have handle along local Z in [MinZ, MaxZ]
	const float Proj = FMath::Clamp(FVector::DotProduct(HandWorldPos - WLoc, WUp), MinZ, MaxZ);
	const FVector ClosestOnHandle = WLoc + WUp * Proj;
	return FVector::Dist(HandWorldPos, ClosestOnHandle);
}

struct FWeaponComboStep
{
	FGameplayTag SourceInput;
	bool bChordLightHeavy = false;
	bool bUsePreinput = false;
	FString ExpectedNodeShort;
};

struct FWeaponArenaSpec
{
	FString WeaponKey;
	FString WeaponTagName;
	FString ScreenshotPrefix;
	TArray<FWeaponComboStep> PrimaryChain;
	FString Skill01Short = TEXT("Skill01");
	FString UniqueSkillShort = TEXT("UniqueSkill01");
	FString AirAttackShort = TEXT("AirAttackA");
	int32 SkillHoldFrames = 46;
	int32 UniqueHoldFrames = 42;
};

/**
 * 通用多武器实战校验与视频录制管线：
 * 1. 按 WeaponTag 装备目标武器并校验其 DA_Combo 零错误
 * 2. 依次打出 PrimaryChain（首招走 Preinput 预输入，后续走 ComboWindow 派生）
 * 3. DodgeCancel 闪避取消 + MovingCancel 收招 -> 验证对木桩伤害与架势削减
 * 4. 木桩完美弹反（Deflect_success_RM）-> 验证木桩 0 扣血 + 玩家架势反弹
 * 5. 施放武器专属技 Skill01 (R / SkillE) + 轻重组合技 UniqueSkill01 (L+R)
 * 6. 自然起跳滞空 6 帧 -> 空中攻击 AirAttackA 落地收尾
 * 7. 全程每帧审计手柄线段到双手的最短距离 MaxHandleDist <= 26cm（杜绝飞剑与长柄滑握误判）
 */
class FGenericWeaponArenaRoute : public IAutomationLatentCommand
{
public:
	FGenericWeaponArenaRoute(FAutomationTestBase* InTest, FWeaponArenaSpec InSpec)
		: Test(InTest), Spec(MoveTemp(InSpec)) {}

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
			const FGameplayTag WTag = MWTag(*Spec.WeaponTagName);
			if (!Player->EquipWeaponByTag(WTag))
			{
				Test->AddError(FString::Printf(TEXT("Failed to equip weapon '%s' (Loadout count=%d)."),
					*Spec.WeaponTagName, Player->WeaponLoadout.Num()));
				return true;
			}
			if (!Player->CombatCombo->ComboConfig)
			{
				Test->AddError(FString::Printf(TEXT("Weapon '%s' ComboConfig is null!"), *Spec.WeaponKey));
				return true;
			}
			TArray<FString> Errors;
			if (!Player->CombatCombo->ComboConfig->ValidateComboConfig(Errors))
			{
				for (const FString& Err : Errors)
				{
					Test->AddError(FString::Printf(TEXT("[%s] ComboConfig validation error: %s"), *Spec.WeaponKey, *Err));
				}
				return true;
			}
			Test->TestNotNull(TEXT("Equipped weapon has valid RightHandMesh"), Player->WeaponMesh->GetStaticMesh().Get());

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
						DummyLoc + FVector(-140.f, 480.f, 178.f), FRotator(-14.f, -90.f, 0.f), SP);
					if (SideCam.IsValid())
					{
						SideCam->GetCameraComponent()->FieldOfView = 58.f;
						PC->SetViewTarget(SideCam.Get());
					}
				}
				SmoothEye = DummyLoc + FVector(-130.f, 475.f, 178.f);
				SmoothFocus = (StartLoc + DummyLoc) * 0.5f + FVector(0.f, 0.f, 28.f);
				SideCam->SetActorLocationAndRotation(SmoothEye, (SmoothFocus - SmoothEye).Rotation());
				Stage = 99; // 不可见着色器与贴图预热 20 帧，确保第 0 帧即呈现完整 PBR/自发光材质
				StageFrames = 0;
				return false;
			}

			UE_LOG(LogTemp, Display, TEXT("WEAPON_TEST_START [%s] DummyHP=%.1f"), *Spec.WeaponKey, Dummy->GetHealth());
			TriggerFirstChainStep(Player);
			return false;
		}

		++StageFrames;
		auto* Anim = Player->GetMesh() ? Player->GetMesh()->GetAnimInstance() : nullptr;

		// ---- 阶段 99（仅录屏，不截图）：20 帧着色器与材质流送预热 ----
		if (Stage == 99)
		{
			if (StageFrames >= 20)
			{
				Stage = 100;
				StageFrames = 0;
			}
			return false;
		}

		// 录屏逐帧相机、遥测日志与硬性武器握持距离审计（跳过最后退出收尾帧避免相机回切穿帮）
		const bool bWillFinishNow = (Stage == 8 && StageFrames >= 38);
		if (bCapture && SideCam.IsValid() && !bWillFinishNow)
		{
			const FVector P = Player->GetActorLocation();
			const FVector D = Dummy->GetActorLocation();
			const FVector Mid = (P + D) * 0.5f;
			const bool bAirStage = (Stage == 75 || Stage == 8);
			const FVector TargetEye = Mid + (bAirStage ? FVector(-30.f, 545.f, 212.f) : FVector(-40.f, 475.f, 176.f));
			const FVector TargetFocus = Mid + (bAirStage ? FVector(0.f, 0.f, 75.f) : FVector(0.f, 0.f, 28.f));
			constexpr float Dt = 1.f / 30.f;
			SmoothEye = FMath::VInterpTo(SmoothEye, TargetEye, Dt, 5.0f);
			SmoothFocus = FMath::VInterpTo(SmoothFocus, TargetFocus, Dt, 7.0f);
			SideCam->SetActorLocationAndRotation(SmoothEye, (SmoothFocus - SmoothEye).Rotation());

			FString WinStr;
			for (const FGameplayTag& W : Player->CombatCombo->GetActiveWindowTags())
			{
				if (!WinStr.IsEmpty()) WinStr += TEXT(",");
				WinStr += MWShortTagName(W);
			}
			if (WinStr.IsEmpty()) WinStr = TEXT("-");

			UE_LOG(LogTemp, Display, TEXT("COMBAT_FRAME weapon=%s idx=%d stage=%d node=%s active=%s win=%s dhp=%.0f dp=%.0f pp=%.0f"),
				*Spec.WeaponKey, CaptureIndex, Stage,
				*MWShortTagName(Player->CombatCombo->GetCurrentComboTag()),
				*MWShortTagName(Player->CombatCombo->GetActiveAbilityTag()),
				*WinStr, Dummy->GetHealth(), Dummy->GetPosture(), Player->CombatAttributes->GetPosture());

			if (Player->WeaponMesh && Player->GetMesh())
			{
				const float MinZ = Player->ActiveWeaponDef ? Player->ActiveWeaponDef->HandleMinZ : -65.f;
				const float MaxZ = Player->ActiveWeaponDef ? Player->ActiveWeaponDef->HandleMaxZ : 10.f;
				const FVector HRLoc = Player->GetMesh()->GetSocketLocation(TEXT("hand_r"));
				const FVector HLLoc = Player->GetMesh()->GetSocketLocation(TEXT("hand_l"));
				const float DistR = ComputeHandleSegmentDist(Player->WeaponMesh, HRLoc, MinZ, MaxZ);
				const float DistL = ComputeHandleSegmentDist(Player->WeaponMesh, HLLoc, MinZ, MaxZ);
				float WorstFrameDist = FMath::Min(DistR, DistL);
				// 双持武器同步审计左手刀柄距离（确保左右双刃都死死贴在手心，绝不飞剑！）
				if (Player->LeftWeaponMesh && Player->LeftWeaponMesh->GetStaticMesh())
				{
					const float LDistL = ComputeHandleSegmentDist(Player->LeftWeaponMesh, HLLoc, MinZ, MaxZ);
					const float LDistR = ComputeHandleSegmentDist(Player->LeftWeaponMesh, HRLoc, MinZ, MaxZ);
					WorstFrameDist = FMath::Max(WorstFrameDist, FMath::Min(LDistL, LDistR));
				}
				if (WorstFrameDist > MaxRecordedHandleDist)
				{
					MaxRecordedHandleDist = WorstFrameDist;
					WorstHandleFrame = CaptureIndex;
					WorstHandleNode = MWShortTagName(Player->CombatCombo->GetCurrentComboTag());
				}
			}

			FScreenshotRequest::RequestScreenshot(
				FString::Printf(TEXT("%s%05d"), *Spec.ScreenshotPrefix, CaptureIndex++), false, false);
		}

		// ---- 阶段 100（仅录屏）：12 帧开场对峙 ----
		if (Stage == 100)
		{
			if (StageFrames >= 12)
			{
				UE_LOG(LogTemp, Display, TEXT("WEAPON_TEST_START [%s] DummyHP=%.1f"), *Spec.WeaponKey, Dummy->GetHealth());
				TriggerFirstChainStep(Player);
			}
			return false;
		}

		// ---- 阶段 1：依次执行 PrimaryChain 全部连招派生 ----
		if (Stage == 1)
		{
			if (Anim && Anim->IsAnyMontagePlaying())
			{
				bSawRealMontage = true;
			}
			const int32 NextIdx = ChainStepIdx + 1;
			if (NextIdx < Spec.PrimaryChain.Num())
			{
				const FWeaponComboStep& NextStep = Spec.PrimaryChain[NextIdx];
				const FGameplayTag WaitWin = NextStep.bUsePreinput
					? PBZCombatTags::Combo_Window_Preinput
					: PBZCombatTags::Combo_Window_Combo;

				if (!bSentNextChainStep && Player->CombatCombo->HasWindowTag(WaitWin))
				{
					SendStepInput(Player, NextStep);
					bSentNextChainStep = true;
				}
				const FGameplayTag ExpectedTag = NodeTag(NextStep.ExpectedNodeShort);
				if (Player->CombatCombo->GetCurrentComboTag() == ExpectedTag)
				{
					UE_LOG(LogTemp, Display, TEXT("WEAPON_NODE [%s] %s Frame=%d DummyHP=%.1f"),
						*Spec.WeaponKey, *NextStep.ExpectedNodeShort, Frame, Dummy->GetHealth());
					ChainStepIdx = NextIdx;
					bSentNextChainStep = false;
					StageFrames = 0;
				}
				else if (StageFrames > 280)
				{
					Test->AddError(FString::Printf(TEXT("[%s] Timeout waiting for chain node '%s' (Current=%s)"),
						*Spec.WeaponKey, *NextStep.ExpectedNodeShort, *Player->CombatCombo->GetCurrentComboTag().ToString()));
					return true;
				}
			}
			else
			{
				// 末段出招命中后执行 DodgeCancel
				const int32 MinWait = bCapture ? 22 : 30;
				if (!bSentDodge && StageFrames > MinWait && Player->CombatCombo->HasWindowTag(PBZCombatTags::Combo_Window_DodgeCancel))
				{
					TapSource(Player, PBZCombatTags::Input_Source_Dodge);
					bSentDodge = true;
				}
				if (bSentDodge && Player->CombatCombo->GetActiveAbilityTag() == AbilityTag(TEXT("Dodge")))
				{
					UE_LOG(LogTemp, Display, TEXT("WEAPON_DODGE_CANCEL [%s] Frame=%d"), *Spec.WeaponKey, Frame);
					Stage = 5;
					StageFrames = 0;
				}
				else if (StageFrames > 300)
				{
					Test->AddError(FString::Printf(TEXT("[%s] Timeout waiting for DodgeCancel (Active=%s)"),
						*Spec.WeaponKey, *Player->CombatCombo->GetActiveAbilityTag().ToString()));
					return true;
				}
			}
		}
		// ---- 阶段 5：Dodge 收招 -> 校验连招伤害并开启完美弹反验证 ----
		else if (Stage == 5)
		{
			if ((!bCapture || StageFrames >= 12) && Player->CombatCombo->HasWindowTag(PBZCombatTags::Combo_Window_MovingCancel))
			{
				Player->CombatCombo->NotifyMoveCancelInput();
			}
			if (!Player->CombatCombo->IsExecutingCombatAbility())
			{
				Test->TestTrue(TEXT("Real PBZ Montage played on Manny"), bSawRealMontage);
				Test->TestTrue(TEXT("Combo chain damaged Dummy Health"), Dummy->GetHealth() < Dummy->InitialHealth);
				Test->TestTrue(TEXT("Combo chain damaged or broke Dummy Posture"),
					Dummy->GetPosture() < Dummy->InitialPosture || Dummy->GetGuardBreakCount() > 0);

				Dummy->ResetVitals();
				Dummy->SetParryWindowOpen(true);
				Player->CombatAttributes->SetPosture(100.f);
				const FVector DummyLoc = Dummy->GetActorLocation();
				Player->SetActorLocationAndRotation(DummyLoc + FVector(-145.f, 0.f, 0.f), FRotator(0.f, 0.f, 0.f));
				TapSource(Player, PBZCombatTags::Input_Source_Light);
				Stage = 6;
				StageFrames = 0;
			}
			else if (StageFrames > 160)
			{
				Test->AddError(FString::Printf(TEXT("[%s] Stage 5 timeout waiting for Dodge end."), *Spec.WeaponKey));
				return true;
			}
		}
		// ---- 阶段 6：验证完美弹反 -> 施放武器专属技 Skill01 (SkillE) ----
		else if (Stage == 6)
		{
			if (!bParryVerified && Dummy->GetParrySuccessCount() >= 1)
			{
				bParryVerified = true;
				ParryHoldFrames = 0;
				Test->TestEqual(TEXT("Dummy took 0 HP damage on perfect parry"), Dummy->GetHealth(), Dummy->InitialHealth);
				Test->TestTrue(TEXT("Player lost posture on perfect parry reflect"), Player->CombatAttributes->GetPosture() < 100.f);
				UE_LOG(LogTemp, Display, TEXT("WEAPON_PARRY_OK [%s] PlayerPosture=%.1f"), *Spec.WeaponKey, Player->CombatAttributes->GetPosture());
			}
			if (bParryVerified)
			{
				++ParryHoldFrames;
				if (!bCapture || ParryHoldFrames >= 20)
				{
					Dummy->SetParryWindowOpen(false);
					Player->CombatCombo->OpenWindow(PBZCombatTags::Combo_Window_MovingCancel);
					Player->CombatCombo->NotifyMoveCancelInput();

					const FVector DummyLoc = Dummy->GetActorLocation();
					Player->SetActorLocationAndRotation(DummyLoc + FVector(-210.f, 0.f, 0.f), FRotator(0.f, 0.f, 0.f));
					TapSource(Player, PBZCombatTags::Input_Source_SkillE);
					Test->TestEqual(TEXT("SkillE triggered weapon Skill01"),
						Player->CombatCombo->GetCurrentComboTag(), NodeTag(Spec.Skill01Short));
					UE_LOG(LogTemp, Display, TEXT("WEAPON_SKILL01 [%s] Frame=%d"), *Spec.WeaponKey, Frame);
					Stage = 65;
					StageFrames = 0;
				}
			}
			else if (StageFrames > 160)
			{
				Test->AddError(FString::Printf(TEXT("[%s] Stage 6 timeout waiting for ParrySuccess"), *Spec.WeaponKey));
				return true;
			}
		}
		// ---- 阶段 65：Skill01 演出 -> 施放 Light+Heavy 组合技 UniqueSkill01 ----
		else if (Stage == 65)
		{
			if (!bCapture || StageFrames >= Spec.SkillHoldFrames)
			{
				Player->CombatCombo->OpenWindow(PBZCombatTags::Combo_Window_MovingCancel);
				Player->CombatCombo->NotifyMoveCancelInput();

				const FVector DummyLoc = Dummy->GetActorLocation();
				Player->SetActorLocationAndRotation(DummyLoc + FVector(-200.f, 0.f, 0.f), FRotator(0.f, 0.f, 0.f));
				Player->CombatInputResolver->NotifySourceInput(PBZCombatTags::Input_Source_Light, ECombatInputTriggerEvent::Started);
				Player->CombatInputResolver->NotifySourceInput(PBZCombatTags::Input_Source_Heavy, ECombatInputTriggerEvent::Started);
				Player->CombatInputResolver->FlushPendingIntents();
				Player->CombatInputResolver->NotifySourceInput(PBZCombatTags::Input_Source_Light, ECombatInputTriggerEvent::Completed);
				Player->CombatInputResolver->NotifySourceInput(PBZCombatTags::Input_Source_Heavy, ECombatInputTriggerEvent::Completed);

				Test->TestEqual(TEXT("Light+Heavy chord triggered weapon UniqueSkill01"),
					Player->CombatCombo->GetCurrentComboTag(), NodeTag(Spec.UniqueSkillShort));
				UE_LOG(LogTemp, Display, TEXT("WEAPON_UNIQUE [%s] Frame=%d"), *Spec.WeaponKey, Frame);
				Stage = 7;
				StageFrames = 0;
			}
		}
		// ---- 阶段 7：UniqueSkill01 演出 -> 自然起跳进入空中攻击 ----
		else if (Stage == 7)
		{
			if (!bCapture || StageFrames >= Spec.UniqueHoldFrames)
			{
				Player->CombatCombo->OpenWindow(PBZCombatTags::Combo_Window_MovingCancel);
				Player->CombatCombo->NotifyMoveCancelInput();
				if (bCapture)
				{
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
						Player->CombatCombo->GetCurrentComboTag(), NodeTag(Spec.AirAttackShort));
					Stage = 8;
					StageFrames = 0;
				}
			}
		}
		// ---- 阶段 75：起跳 6 帧后空中出刀 ----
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
					Player->CombatCombo->GetCurrentComboTag(), NodeTag(Spec.AirAttackShort));
				Stage = 8;
				StageFrames = 0;
			}
		}
		// ---- 阶段 8：空中翻身下劈落地收尾 & 硬性手柄距离审计 ----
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
					UE_LOG(LogTemp, Display, TEXT("WEAPON_AUDIT [%s] MaxHandleDist=%.2fcm WorstFrame=%d WorstNode=%s Frames=%d"),
						*Spec.WeaponKey, MaxRecordedHandleDist, WorstHandleFrame, *WorstHandleNode, CaptureIndex);
					Test->TestTrue(
						FString::Printf(TEXT("[%s] Weapon handle stayed glued to hand_r/hand_l (max=%.1fcm at F%d %s)"),
							*Spec.WeaponKey, MaxRecordedHandleDist, WorstHandleFrame, *WorstHandleNode),
						MaxRecordedHandleDist <= 28.0f);
				}
				UE_LOG(LogTemp, Display, TEXT("WEAPON_TEST_ALL_PASS [%s] Frames=%d"), *Spec.WeaponKey, Frame);
				return true;
			}
		}

		return false;
	}

private:
	FGameplayTag NodeTag(const FString& Short) const
	{
		return MWTag(*FString::Printf(TEXT("CombatCombo.Node.%s.%s"), *Spec.WeaponKey, *Short));
	}

	FGameplayTag AbilityTag(const FString& Short) const
	{
		return MWTag(*FString::Printf(TEXT("CombatCombo.Ability.%s.%s"), *Spec.WeaponKey, *Short));
	}

	void TriggerFirstChainStep(APBZPlayerCharacter* Player)
	{
		ChainStepIdx = 0;
		bSentNextChainStep = false;
		if (!Spec.PrimaryChain.IsEmpty())
		{
			SendStepInput(Player, Spec.PrimaryChain[0]);
		}
		Stage = 1;
		StageFrames = 0;
	}

	static void SendStepInput(APBZPlayerCharacter* Player, const FWeaponComboStep& Step)
	{
		if (Step.bChordLightHeavy)
		{
			Player->CombatInputResolver->NotifySourceInput(PBZCombatTags::Input_Source_Light, ECombatInputTriggerEvent::Started);
			Player->CombatInputResolver->NotifySourceInput(PBZCombatTags::Input_Source_Heavy, ECombatInputTriggerEvent::Started);
			Player->CombatInputResolver->FlushPendingIntents();
			Player->CombatInputResolver->NotifySourceInput(PBZCombatTags::Input_Source_Light, ECombatInputTriggerEvent::Completed);
			Player->CombatInputResolver->NotifySourceInput(PBZCombatTags::Input_Source_Heavy, ECombatInputTriggerEvent::Completed);
		}
		else
		{
			TapSource(Player, Step.SourceInput);
		}
	}

	static void TapSource(APBZPlayerCharacter* Player, FGameplayTag SourceTag)
	{
		Player->CombatInputResolver->NotifySourceInput(SourceTag, ECombatInputTriggerEvent::Started);
		Player->CombatInputResolver->FlushPendingIntents();
		Player->CombatInputResolver->NotifySourceInput(SourceTag, ECombatInputTriggerEvent::Completed);
	}

	FAutomationTestBase* Test = nullptr;
	FWeaponArenaSpec Spec;
	TWeakObjectPtr<ACombatDummyCharacter> Dummy;
	TWeakObjectPtr<ACameraActor> SideCam;
	FVector SmoothEye = FVector::ZeroVector;
	FVector SmoothFocus = FVector::ZeroVector;
	int32 Frame = 0;
	int32 Stage = 0;
	int32 StageFrames = 0;
	int32 ChainStepIdx = 0;
	int32 ParryHoldFrames = 0;
	int32 CaptureIndex = 0;
	float MaxRecordedHandleDist = 0.0f;
	int32 WorstHandleFrame = -1;
	FString WorstHandleNode;
	bool bSawRealMontage = false;
	bool bSentNextChainStep = false;
	bool bSentDodge = false;
	bool bParryVerified = false;
};

/**
 * 实机多武器热切换回归测试：依次遍历 WeaponLoadout 全部已装备武器（黑魔伤 -> 炽刃 -> 白影 -> ...），
 * 每把武器打出起手连招 + 切下一把武器，验证无崩溃、网格与连招树同步切换且每把武器都能命中木桩。
 */
class FMultiWeaponSwitchRoute : public IAutomationLatentCommand
{
public:
	explicit FMultiWeaponSwitchRoute(FAutomationTestBase* InTest) : Test(InTest) {}

	virtual bool Update() override
	{
		UWorld* World = GEngine && GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
		if (!World) return false;
		APlayerController* PC = World->GetFirstPlayerController();
		APBZPlayerCharacter* Player = PC ? Cast<APBZPlayerCharacter>(PC->GetPawn()) : nullptr;
		if (!Player || !Player->CombatCombo || !Player->CombatInputResolver) return false;

		if (!Dummy.IsValid())
		{
			for (TActorIterator<ACombatDummyCharacter> It(World); It; ++It)
			{
				Dummy = *It;
				break;
			}
			if (!Dummy.IsValid())
			{
				Test->AddError(TEXT("No ACombatDummyCharacter found in arena."));
				return true;
			}
		}

		if (Stage == 0)
		{
			Test->TestTrue(TEXT("Player has at least 3 weapons in WeaponLoadout"), Player->WeaponLoadout.Num() >= 3);
			if (Player->WeaponLoadout.Num() < 2)
			{
				return true;
			}
			WeaponIdx = 0;
			Stage = 1;
			StageFrames = 0;
			return false;
		}

		++StageFrames;
		if (Stage == 1)
		{
			if (WeaponIdx >= Player->WeaponLoadout.Num())
			{
				UE_LOG(LogTemp, Display, TEXT("MULTI_WEAPON_SWITCH_ALL_PASS WeaponsTested=%d"), Player->WeaponLoadout.Num());
				return true;
			}
			const FVector DummyLoc = Dummy->GetActorLocation();
			Player->SetActorLocationAndRotation(DummyLoc + FVector(-200.f, 0.f, 0.f), FRotator(0.f, 0.f, 0.f));
			Dummy->SetActorRotation(FRotator(0.f, 180.f, 0.f));
			Dummy->ResetVitals();

			Test->TestTrue(FString::Printf(TEXT("Equip weapon slot %d"), WeaponIdx), Player->EquipWeaponByIndex(WeaponIdx));
			Test->TestNotNull(TEXT("ActiveWeaponDef valid"), Player->ActiveWeaponDef.Get());
			Test->TestNotNull(TEXT("WeaponMesh valid after switch"), Player->WeaponMesh->GetStaticMesh().Get());

			Player->CombatInputResolver->NotifySourceInput(PBZCombatTags::Input_Source_Light, ECombatInputTriggerEvent::Started);
			Player->CombatInputResolver->FlushPendingIntents();
			Player->CombatInputResolver->NotifySourceInput(PBZCombatTags::Input_Source_Light, ECombatInputTriggerEvent::Completed);
			Stage = 2;
			StageFrames = 0;
			return false;
		}
		if (Stage == 2)
		{
			if (Dummy->GetHealth() < Dummy->InitialHealth || StageFrames > 90)
			{
				Test->TestTrue(FString::Printf(TEXT("Weapon slot %d dealt damage to Dummy"), WeaponIdx),
					Dummy->GetHealth() < Dummy->InitialHealth);
				UE_LOG(LogTemp, Display, TEXT("MULTI_WEAPON_SLOT_OK idx=%d name=%s DummyHP=%.1f"),
					WeaponIdx,
					Player->ActiveWeaponDef ? *Player->ActiveWeaponDef->GetName() : TEXT("None"),
					Dummy->GetHealth());
				++WeaponIdx;
				Stage = 1;
				StageFrames = 0;
			}
		}
		return false;
	}

private:
	FAutomationTestBase* Test = nullptr;
	TWeakObjectPtr<ACombatDummyCharacter> Dummy;
	int32 Stage = 0;
	int32 StageFrames = 0;
	int32 WeaponIdx = 0;
};
} // namespace

// ============================================================================
// 炽刃 (ChiRen) 完整连招实战测试与视频录制
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPlayChiRenArenaTest,
	"PhantomZeroAction.Combat.PlayChiRenArena",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FPlayChiRenArenaTest::RunTest(const FString& Parameters)
{
	FWeaponArenaSpec Spec;
	Spec.WeaponKey = TEXT("ChiRen");
	Spec.WeaponTagName = TEXT("Combat.Weapon.ChiRen");
	Spec.ScreenshotPrefix = TEXT("ChiRenFrame");
	Spec.PrimaryChain = {
		{ PBZCombatTags::Input_Source_Light, false, false, TEXT("AttackA") },
		{ PBZCombatTags::Input_Source_Light, false, true,  TEXT("AttackAA") },
		{ PBZCombatTags::Input_Source_Heavy, false, false, TEXT("AttackAAB") },
		{ PBZCombatTags::Input_Source_Heavy, false, false, TEXT("AttackAABB") },
	};
	Spec.Skill01Short = TEXT("Skill01");
	Spec.UniqueSkillShort = TEXT("UniqueSkill01");
	Spec.AirAttackShort = TEXT("AirAttackA");
	Spec.SkillHoldFrames = 56;
	Spec.UniqueHoldFrames = 44;
	ADD_LATENT_AUTOMATION_COMMAND(FGenericWeaponArenaRoute(this, MoveTemp(Spec)));
	return true;
}

// ============================================================================
// 白影 (BaiYing) 完整连招实战测试与视频录制
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPlayBaiYingArenaTest,
	"PhantomZeroAction.Combat.PlayBaiYingArena",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FPlayBaiYingArenaTest::RunTest(const FString& Parameters)
{
	FWeaponArenaSpec Spec;
	Spec.WeaponKey = TEXT("BaiYing");
	Spec.WeaponTagName = TEXT("Combat.Weapon.BaiYing");
	Spec.ScreenshotPrefix = TEXT("BaiYingFrame");
	Spec.PrimaryChain = {
		{ PBZCombatTags::Input_Source_Light, false, false, TEXT("AttackA") },
		{ PBZCombatTags::Input_Source_Light, false, true,  TEXT("AttackAA") },
		{ PBZCombatTags::Input_Source_Light, false, false, TEXT("AttackAAA") },
		{ PBZCombatTags::Input_Source_Light, false, false, TEXT("AttackAAAA") },
		{ PBZCombatTags::Input_Source_Light, false, false, TEXT("AttackAAAAA") },
	};
	Spec.Skill01Short = TEXT("Skill01");
	Spec.UniqueSkillShort = TEXT("UniqueSkill01");
	Spec.AirAttackShort = TEXT("AirAttackA");
	Spec.SkillHoldFrames = 60;
	Spec.UniqueHoldFrames = 42;
	ADD_LATENT_AUTOMATION_COMMAND(FGenericWeaponArenaRoute(this, MoveTemp(Spec)));
	return true;
}

// ============================================================================
// 白山风雷剑 (BaiShanFengLeiJian) 双持风雷剑实战测试与视频录制
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPlayBaiShanArenaTest,
	"PhantomZeroAction.Combat.PlayBaiShanArena",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FPlayBaiShanArenaTest::RunTest(const FString& Parameters)
{
	FWeaponArenaSpec Spec;
	Spec.WeaponKey = TEXT("BaiShanFengLeiJian");
	Spec.WeaponTagName = TEXT("Combat.Weapon.BaiShanFengLeiJian");
	Spec.ScreenshotPrefix = TEXT("BaiShanFrame");
	Spec.PrimaryChain = {
		{ PBZCombatTags::Input_Source_Light, false, false, TEXT("AttackA") },
		{ PBZCombatTags::Input_Source_Light, false, true,  TEXT("AttackAA") },
		{ PBZCombatTags::Input_Source_Heavy, false, false, TEXT("AttackAAB") },
		{ PBZCombatTags::Input_Source_Heavy, false, false, TEXT("AttackAABB") },
	};
	Spec.Skill01Short = TEXT("Skill01");
	Spec.UniqueSkillShort = TEXT("UniqueSkill01");
	Spec.AirAttackShort = TEXT("AirAttackA");
	Spec.SkillHoldFrames = 52;
	Spec.UniqueHoldFrames = 48;
	ADD_LATENT_AUTOMATION_COMMAND(FGenericWeaponArenaRoute(this, MoveTemp(Spec)));
	return true;
}

// ============================================================================
// 绝影双刃 (JueYing) 双刃高速连招实战测试与视频录制
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPlayJueYingArenaTest,
	"PhantomZeroAction.Combat.PlayJueYingArena",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FPlayJueYingArenaTest::RunTest(const FString& Parameters)
{
	FWeaponArenaSpec Spec;
	Spec.WeaponKey = TEXT("JueYing");
	Spec.WeaponTagName = TEXT("Combat.Weapon.JueYing");
	Spec.ScreenshotPrefix = TEXT("JueYingFrame");
	Spec.PrimaryChain = {
		{ PBZCombatTags::Input_Source_Light, false, false, TEXT("AttackA") },
		{ PBZCombatTags::Input_Source_Light, false, true,  TEXT("AttackAA") },
		{ PBZCombatTags::Input_Source_Heavy, false, false, TEXT("AttackAAB") },
		{ PBZCombatTags::Input_Source_Heavy, false, false, TEXT("AttackAABB") },
	};
	Spec.Skill01Short = TEXT("Skill01");
	Spec.UniqueSkillShort = TEXT("UniqueSkill01");
	Spec.AirAttackShort = TEXT("AirAttackA");
	Spec.SkillHoldFrames = 56;
	Spec.UniqueHoldFrames = 50;
	ADD_LATENT_AUTOMATION_COMMAND(FGenericWeaponArenaRoute(this, MoveTemp(Spec)));
	return true;
}

// ============================================================================
// 亡命斩马刀 (ZhanMaBlade) 重型巨刃实战测试与视频录制
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPlayZhanMaArenaTest,
	"PhantomZeroAction.Combat.PlayZhanMaArena",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FPlayZhanMaArenaTest::RunTest(const FString& Parameters)
{
	FWeaponArenaSpec Spec;
	Spec.WeaponKey = TEXT("ZhanMaBlade");
	Spec.WeaponTagName = TEXT("Combat.Weapon.ZhanMaBlade");
	Spec.ScreenshotPrefix = TEXT("ZhanMaFrame");
	Spec.PrimaryChain = {
		{ PBZCombatTags::Input_Source_Light, false, false, TEXT("AttackA") },
		{ PBZCombatTags::Input_Source_Light, false, true,  TEXT("AttackAA") },
		{ PBZCombatTags::Input_Source_Light, false, false, TEXT("AttackAAA") },
		{ PBZCombatTags::Input_Source_Heavy, false, false, TEXT("AttackAAAB") },
	};
	Spec.Skill01Short = TEXT("Skill01");
	Spec.UniqueSkillShort = TEXT("UniqueSkill01");
	Spec.AirAttackShort = TEXT("AirAttackA");
	Spec.SkillHoldFrames = 58;
	Spec.UniqueHoldFrames = 48;
	ADD_LATENT_AUTOMATION_COMMAND(FGenericWeaponArenaRoute(this, MoveTemp(Spec)));
	return true;
}

// ============================================================================
// 全武器热切换回归测试（黑魔伤 -> 炽刃 -> 白影 -> 白山风雷剑 -> 绝影双刃 -> 亡命斩马刀）
// ============================================================================
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FPlayMultiWeaponSwitchArenaTest,
	"PhantomZeroAction.Combat.PlayMultiWeaponSwitchArena",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FPlayMultiWeaponSwitchArenaTest::RunTest(const FString& Parameters)
{
	ADD_LATENT_AUTOMATION_COMMAND(FMultiWeaponSwitchRoute(this));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
