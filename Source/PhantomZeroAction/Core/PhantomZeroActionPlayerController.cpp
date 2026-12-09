// Copyright Epic Games, Inc. All Rights Reserved.
// ============================================================================
// 文件说明：PhantomZeroActionPlayerController.cpp
// 作用：实现玩家控制器的生命周期初始化（创建触控 UI）、增强输入映射注册以及触控模式检测。
// ============================================================================

// 引入自身头文件（必须作为 .cpp 的第一个 #include）
#include "Core/PhantomZeroActionPlayerController.h"
// 引入 UE5 增强输入本地玩家子系统（UEnhancedInputLocalPlayerSubsystem），用于动态添加/移除 IMC
#include "EnhancedInputSubsystems.h"
// 引入 ULocalPlayer，用于获取本地玩家对应的各个 Subsystem（子系统）
#include "Engine/LocalPlayer.h"
// 引入 UInputMappingContext 完整定义（输入映射上下文，记录按键与 InputAction 的绑定关系）
#include "InputMappingContext.h"
// 引入 UUserWidget 与 CreateWidget 模板函数，用于动态创建并显示 UMG 界面
#include "Blueprint/UserWidget.h"
// 引入主模块头文件，以使用项目日志分类 LogPhantomZeroAction
#include "PhantomZeroAction.h"
// 引入 Slate 虚拟摇杆类 SVirtualJoystick，用于查询当前平台是否需要显示触控界面
#include "Widgets/Input/SVirtualJoystick.h"

// 游戏开始时执行：若为本地玩家且处于触控模式，则创建并挂载移动端触控 UI
void APhantomZeroActionPlayerController::BeginPlay()
{
	// 先调用父类 APlayerController::BeginPlay，确保引擎默认控制器初始化流程完整执行
	Super::BeginPlay();

	// IsLocalPlayerController() 确保只在当前本机操控的玩家控制器上生成 UI（多人联机时不在服务端或其他远程玩家上创建）；
	// 同时检查 ShouldUseTouchControls() 判断是否需要触控界面
	if (IsLocalPlayerController() && ShouldUseTouchControls())
	{
		// 使用配置的控件蓝图类 MobileControlsWidgetClass 实例化 UUserWidget，拥有者（Owner）设为当前控制器 this
		MobileControlsWidget = CreateWidget<UUserWidget>(this, MobileControlsWidgetClass);

		// 判断控件是否创建成功（如果 MobileControlsWidgetClass 未在蓝图中配置，CreateWidget 会返回 nullptr）
		if (MobileControlsWidget)
		{
			// 将触控控件添加到当前玩家的屏幕视口中，参数 0 表示渲染层级（ZOrder = 0），支持分屏多玩家隔离
			MobileControlsWidget->AddToPlayerScreen(0);

		} else {

			// 创建失败时输出 Error 级别日志到控制台与日志文件，便于排查是否遗漏配置 MobileControlsWidgetClass
			UE_LOG(LogPhantomZeroAction, Error, TEXT("Could not spawn mobile controls widget."));

		}

	}
}

// 初始化输入组件时执行：向本地玩家的增强输入子系统注册对应的输入映射上下文（IMC）
void APhantomZeroActionPlayerController::SetupInputComponent()
{
	// 调用父类实现，创建并初始化基础 InputComponent
	Super::SetupInputComponent();

	// 仅对本地玩家控制器注册输入映射（网络远端或纯服务端代理控制器没有本地输入子系统）
	if (IsLocalPlayerController())
	{
		// 从当前控制器所属的 LocalPlayer 上获取增强输入子系统 UEnhancedInputLocalPlayerSubsystem
		if (UEnhancedInputLocalPlayerSubsystem* Subsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(GetLocalPlayer()))
		{
			// 遍历所有默认输入映射上下文并逐个注册，优先级（Priority）均为 0
			for (UInputMappingContext* CurrentContext : DefaultMappingContexts)
			{
				// 将映射上下文加入子系统，使该 IMC 内定义的键位绑定立即生效
				Subsystem->AddMappingContext(CurrentContext, 0);
			}

			// 仅当未使用触控界面时，才额外注册桌面端/手柄专用（移动端需排除）的输入映射上下文
			if (!ShouldUseTouchControls())
			{
				// 遍历并注册所有在移动端被排除的 IMC，优先级同样设为 0
				for (UInputMappingContext* CurrentContext : MobileExcludedMappingContexts)
				{
					// 向增强输入子系统添加非触控平台的映射上下文
					Subsystem->AddMappingContext(CurrentContext, 0);
				}
			}
		}
	}
}

// 判断是否启用触控界面
bool APhantomZeroActionPlayerController::ShouldUseTouchControls() const
{
	// 满足以下任一条件即返回 true：
	// 1. SVirtualJoystick::ShouldDisplayTouchInterface()：引擎检测到当前为触屏设备或项目设置启用了触控界面
	// 2. bForceTouchControls：开发者手动勾选了强制开启触控控件开关
	return SVirtualJoystick::ShouldDisplayTouchInterface() || bForceTouchControls;
}
