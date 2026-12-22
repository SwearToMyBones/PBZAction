// ============================================================================
// 文件说明：PBZPlayerHUD.cpp
// 作用：实现 APBZPlayerHUD::DrawHUD，查询穿越总协调器的可交互锚点并在屏幕对应位置绘制「E」提示框。
// ============================================================================

// 包含本类头文件（置于第一位）
#include "Core/PBZPlayerHUD.h"
#include "Core/PBZPlayerCharacter.h"
#include "Combo/CombatWeaponDefinition.h"
#include "EnhancedInputSubsystems.h"
#include "InputAction.h"
#include "Engine/LocalPlayer.h"
// 引入穿越总协调组件，用于调用 QueryInteraction 获取当前可交互的 3D 世界锚点
#include "Core/TraversalCoordinatorComponent.h"
// 引入 APawn 完整定义，用于通过 FindComponentByClass 查找玩家角色上的协调组件
#include "GameFramework/Pawn.h"
// 引入 UCanvas 完整定义，用于读取当前视口画布尺寸（Canvas->ClipY）
#include "Engine/Canvas.h"
// 引入全局引擎对象 GEngine，用于获取引擎内置小号字体 GEngine->GetSmallFont()
#include "Engine/Engine.h"
// 引入 APlayerController 完整定义，用于将 3D 世界坐标投影到 2D 屏幕像素坐标
#include "GameFramework/PlayerController.h"

// 每帧绘制 HUD：若角色附近存在可交互穿越点，则在投影位置绘制带浅色底框的「E」按键提示
void APBZPlayerHUD::DrawHUD()
{
    // 先调用父类 AHUD::DrawHUD 执行引擎默认 HUD 绘制（如调试信息等）
    Super::DrawHUD();
    // 获取拥有此 HUD 的本地玩家控制器指针
    auto *PC = GetOwningPlayerController();
    // 若控制器有效，获取其当前控制的玩家角色（Pawn）；否则为 nullptr
    APawn *Pawn = PC ? PC->GetPawn() : nullptr;
    // 1. 绘制右上角多武器装配槽位指示栏（支持 1-6 / Tab 热切换）
    if (Canvas)
    {
        if (const APBZPlayerCharacter* PlayerChar = Cast<APBZPlayerCharacter>(Pawn))
        {
            if (!PlayerChar->WeaponLoadout.IsEmpty())
            {
                UFont* HudFont = GEngine ? GEngine->GetSmallFont() : nullptr;
                if (HudFont)
                {
                    const float Scale = FMath::Clamp(Canvas->ClipY / 720.f, 0.85f, 1.4f);
                    const float PadX = 8.f * Scale;
                    const float PadY = 4.f * Scale;
                    const float Gap = 6.f * Scale;
                    float CursorX = Canvas->ClipX - 18.f * Scale;
                    const float TopY = 16.f * Scale;

                    for (int32 i = PlayerChar->WeaponLoadout.Num() - 1; i >= 0; --i)
                    {
                        const UCombatWeaponDefinition* WDef = PlayerChar->WeaponLoadout[i];
                        if (!WDef)
                        {
                            continue;
                        }
                        const bool bActive = (PlayerChar->ActiveWeaponDef == WDef);
                        const FString NameStr = !WDef->DisplayName.IsEmpty() ? WDef->DisplayName.ToString() : WDef->GetName();
                        FString Pill = NameStr;
                        if (PlayerChar->WeaponSlotActions.IsValidIndex(i) && PlayerChar->WeaponSlotActions[i])
                        {
                            if (auto* Subsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(PC->GetLocalPlayer()))
                            {
                                const auto MappedKeys = Subsystem->QueryKeysMappedToAction(PlayerChar->WeaponSlotActions[i]);
                                if (!MappedKeys.IsEmpty())
                                    Pill = FString::Printf(TEXT("[%s] %s"), *MappedKeys[0].GetDisplayName().ToString(), *NameStr);
                            }
                        }
                        float TW = 0.f, TH = 0.f;
                        GetTextSize(Pill, TW, TH, HudFont, Scale);
                        const float BoxW = TW + PadX * 2.f;
                        const float BoxH = TH + PadY * 2.f;
                        CursorX -= BoxW;

                        const FLinearColor BgCol = bActive
                            ? FLinearColor(WDef->ThemeColor.R * 0.28f, WDef->ThemeColor.G * 0.28f, WDef->ThemeColor.B * 0.28f, 0.90f)
                            : FLinearColor(0.06f, 0.08f, 0.11f, 0.72f);
                        const FLinearColor TxtCol = bActive ? WDef->ThemeColor : FLinearColor(0.75f, 0.78f, 0.84f, 0.88f);
                        DrawRect(BgCol, CursorX, TopY, BoxW, BoxH);
                        if (bActive)
                        {
                            DrawRect(WDef->ThemeColor, CursorX, TopY + BoxH - 2.f * Scale, BoxW, 2.f * Scale);
                        }
                        DrawText(Pill, TxtCol, CursorX + PadX, TopY + PadY, HudFont, Scale);
                        CursorX -= Gap;
                    }
                }
            }
        }
    }

    // 2. 在玩家角色上查找穿越总协调组件 UTraversalCoordinatorComponent
    auto *Coordinator = Pawn ? Pawn->FindComponentByClass<UTraversalCoordinatorComponent>() : nullptr;
    // 定义用于接收可交互目标 3D 世界坐标锚点的输出向量
    FVector Anchor;
    // 防御性检查：若 Canvas 未就绪、协调组件不存在、或当前没有可交互的穿越目标，直接结束绘制
    if (!Canvas || !Coordinator || Coordinator->QueryInteraction(Anchor) == ETraversalAction::None)
        return;
    // 定义用于接收投影结果的 2D 屏幕像素坐标（X 为横坐标，Y 为纵坐标）
    FVector2D Pixel;
    // 将 3D 世界坐标 Anchor 投影到 2D 视口像素空间（参数 true 表示按玩家视口局部坐标输出，兼容分屏）
    // 若目标位于摄像机背面导致投影失败，直接返回不绘制
    if (!PC->ProjectWorldLocationToScreen(Anchor, Pixel, true))
        return;
    // 获取 UE 引擎自带的小号字体用于渲染提示文字
    const auto* Player = Cast<APBZPlayerCharacter>(Pawn);
    auto* Input = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(PC->GetLocalPlayer());
    if (!Player || !Player->InteractAction || !Input)
        return;
    const auto Keys = Input->QueryKeysMappedToAction(Player->InteractAction);
    if (Keys.IsEmpty())
        return;
    const FString KeyLabel = Keys[0].GetDisplayName().ToString();
    UFont *Font = GEngine->GetSmallFont();
    // 按 720p 视口高度作为基准计算自适应缩放比例，并限制在 [0.85, 2.0] 区间内，确保不同分辨率下图标大小清晰适中
    const float Scale = FMath::Clamp(Canvas->ClipY / 720.f, .85f, 2.f);
    float Width, Height;
    GetTextSize(KeyLabel, Width, Height, Font, Scale);
    const float Left = Pixel.X - Width * .5f;
    // 绘制浅灰白色（RGB 均为 0.96）矩形背景底板：左右各留 3*Scale 像素内边距，上下各留 2*Scale 像素内边距
    DrawRect(FLinearColor(.96f, .96f, .96f), Left - 3 * Scale, Pixel.Y - 2 * Scale, Width + 6 * Scale,
             Height + 4 * Scale);
    DrawText(KeyLabel, FLinearColor::Black, Left, Pixel.Y, Font, Scale);
}

