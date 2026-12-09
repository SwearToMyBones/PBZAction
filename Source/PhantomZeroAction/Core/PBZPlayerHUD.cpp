// ============================================================================
// 文件说明：PBZPlayerHUD.cpp
// 作用：实现 APBZPlayerHUD::DrawHUD，查询穿越总协调器的可交互锚点并在屏幕对应位置绘制「E」提示框。
// ============================================================================

// 包含本类头文件（置于第一位）
#include "Core/PBZPlayerHUD.h"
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
    // 在玩家角色上查找穿越总协调组件 UTraversalCoordinatorComponent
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
    UFont *Font = GEngine->GetSmallFont();
    // 按 720p 视口高度作为基准计算自适应缩放比例，并限制在 [0.85, 2.0] 区间内，确保不同分辨率下图标大小清晰适中
    const float Scale = FMath::Clamp(Canvas->ClipY / 720.f, .85f, 2.f);
    // 测量字符 "E" 在当前字体与缩放倍率下的像素宽高，用于精确居中与背景框排版
    float Width, Height;
    GetTextSize(TEXT("E"), Width, Height, Font, Scale);
    // 计算文字左上角 X 坐标，使字母 "E" 水平居中对齐到投影点 Pixel.X
    const float Left = Pixel.X - Width * .5f;
    // 绘制浅灰白色（RGB 均为 0.96）矩形背景底板：左右各留 3*Scale 像素内边距，上下各留 2*Scale 像素内边距
    DrawRect(FLinearColor(.96f, .96f, .96f), Left - 3 * Scale, Pixel.Y - 2 * Scale, Width + 6 * Scale,
             Height + 4 * Scale);
    // 在浅色底板上方用纯黑色绘制字母 "E"，形成高对比度按键提示
    DrawText(TEXT("E"), FLinearColor::Black, Left, Pixel.Y, Font, Scale);
}

