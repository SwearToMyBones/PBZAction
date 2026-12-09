// Copyright Epic Games, Inc. All Rights Reserved.
// ============================================================================
// 文件说明：PhantomZeroActionPlayerController.h
// 作用：声明第三人称动作游戏的基础玩家控制器类（PlayerController）。
//      主要负责注册增强输入映射上下文（IMC），以及在移动端或强制触控模式下生成触控 UI。
// ============================================================================

// 头文件防重复包含指令
#pragma once

// 引入 UE 核心最小头文件集
#include "CoreMinimal.h"
// 引入 APlayerController 基类，负责连接真实玩家输入、本地玩家子系统与受控角色（Pawn）
#include "GameFramework/PlayerController.h"
// 引入 UHT 自动生成的反射代码头文件（必须位于所有 #include 的最后）
#include "PhantomZeroActionPlayerController.generated.h"

// 前向声明：在头文件中仅以指针或 TSubclassOf 形式引用这两个类时，使用前向声明可避免额外 #include，加快编译
class UInputMappingContext;
class UUserWidget;

// 声明为抽象 UE 反射类（abstract）：需在蓝图子类中指定具体的输入映射资产与移动端触控控件类
UCLASS(abstract)
class APhantomZeroActionPlayerController : public APlayerController
{
	// 注入 UE 反射系统所需代码（支持属性序列化、蓝图继承、垃圾回收追踪等）
	GENERATED_BODY()
	
protected:

	// 默认启用的增强输入映射上下文列表（所有平台生效，例如基础移动、视角、跳跃按键映射）
	// EditAnywhere 表示可在类默认配置及关卡实例细节面板中自由编辑；Category 指定在细节面板的分组路径
	UPROPERTY(EditAnywhere, Category ="Input|Input Mappings")
	TArray<UInputMappingContext*> DefaultMappingContexts;

	// 移动端触控模式下需要排除的输入映射上下文列表（仅在非触控环境下注册，例如纯鼠标/键盘专用映射）
	UPROPERTY(EditAnywhere, Category="Input|Input Mappings")
	TArray<UInputMappingContext*> MobileExcludedMappingContexts;

	// 移动端虚拟摇杆/触控按键的 UMG 控件类（TSubclassOf 限制在编辑器里只能选择 UUserWidget 或其子类）
	UPROPERTY(EditAnywhere, Category="Input|Touch Controls")
	TSubclassOf<UUserWidget> MobileControlsWidgetClass;

	// 运行时已生成的移动端触控控件实例指针
	// 标记 UPROPERTY() 并使用 TObjectPtr 包装，让 UE 垃圾回收器（GC）追踪引用，防止控件被误回收
	UPROPERTY()
	TObjectPtr<UUserWidget> MobileControlsWidget;

	// 是否强制启用 UMG 触控界面：若为 true，即使当前不在手机/平板平台也会显示触控按键（便于 PC 上调试触控）
	// Config 说明符表示该属性的值支持从项目 .ini 配置文件读写
	UPROPERTY(EditAnywhere, Config, Category = "Input|Touch Controls")
	bool bForceTouchControls = false;

	// 重写 AActor::BeginPlay：游戏开始且控制器初始化完毕后调用，用于在本地客户端创建移动端触控界面
	virtual void BeginPlay() override;

	// 重写 APlayerController::SetupInputComponent：初始化输入组件时调用，用于向增强输入子系统注册 IMC
	virtual void SetupInputComponent() override;

	// 辅助判断函数（const 表示不修改对象状态）：返回当前玩家是否应当使用 UMG 触控控件
	bool ShouldUseTouchControls() const;

};
