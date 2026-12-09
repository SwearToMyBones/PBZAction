// Copyright Epic Games, Inc. All Rights Reserved.
// ============================================================================
// 文件说明：PhantomZeroActionCharacter.h
// 作用：声明第三人称基础角色类 APhantomZeroActionCharacter。
//      提供标准的弹簧臂跟随相机、基础移动/视角/跳跃增强输入绑定，以及可供子类重写与蓝图调用的动作接口。
//      游戏实际玩家角色 APBZPlayerCharacter 即继承自本类。
// ============================================================================

// 防止头文件被重复包含
#pragma once

// 引入 UE 核心最小头文件集
#include "CoreMinimal.h"
// 引入 ACharacter 基类（自带胶囊体碰撞、骨骼网格体 Mesh 与角色移动组件 CharacterMovementComponent）
#include "GameFramework/Character.h"
// 引入日志宏头文件，支持下方的 DECLARE_LOG_CATEGORY_EXTERN
#include "Logging/LogMacros.h"
// 引入 UHT 自动生成的反射头文件（必须放在最后一个 #include）
#include "PhantomZeroActionCharacter.generated.h"

// 前向声明组件与输入相关类型，减少头文件耦合、缩短编译时间
class USpringArmComponent;
class UCameraComponent;
class UInputAction;
struct FInputActionValue;

// 声明模板角色的专用日志分类 LogTemplateCharacter（默认日志级别 Log，编译期保留全部级别 All）
DECLARE_LOG_CATEGORY_EXTERN(LogTemplateCharacter, Log, All);

// 声明为抽象第三人称角色基类（abstract），需由具体角色类（如 APBZPlayerCharacter 或角色蓝图）继承使用
UCLASS(abstract)
class APhantomZeroActionCharacter : public ACharacter
{
	// UE 反射代码注入宏
	GENERATED_BODY()

	// 弹簧臂组件（摄像机摇臂）：负责把跟随相机架在角色后方一定距离处，遇到墙体遮挡时会自动缩短臂长防止穿模
	// VisibleAnywhere + BlueprintReadOnly：可在编辑器与蓝图中查看和读取其属性，但不能替换指针本身
	// meta = (AllowPrivateAccess = "true")：虽然该成员在 C++ 中是 private，但允许蓝图读取它
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta = (AllowPrivateAccess = "true"))
	USpringArmComponent* CameraBoom;

	// 第三人称跟随相机组件：挂接在 CameraBoom 末端，向玩家屏幕渲染当前视角画面
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Components", meta = (AllowPrivateAccess = "true"))
	UCameraComponent* FollowCamera;
	
protected:

	// 跳跃输入动作资产（Enhanced Input 的 InputAction，在蓝图中绑定为 IA_Jump）
	UPROPERTY(EditAnywhere, Category="Input")
	UInputAction* JumpAction;

	// 移动输入动作资产（2D 轴输入：X 为左右、Y 为前后，在蓝图中绑定为 IA_Move）
	UPROPERTY(EditAnywhere, Category="Input")
	UInputAction* MoveAction;

	// 手柄右摇杆等视角控制输入动作资产（2D 轴输入：X 为水平偏航 Yaw、Y 为垂直俯仰 Pitch）
	UPROPERTY(EditAnywhere, Category="Input")
	UInputAction* LookAction;

	// 鼠标移动视角输入动作资产（与手柄分开配置便于独立调整鼠标灵敏度与反转）
	UPROPERTY(EditAnywhere, Category="Input")
	UInputAction* MouseLookAction;

public:

	// 构造函数：初始化碰撞胶囊体、角色移动参数、弹簧臂与跟随相机
	APhantomZeroActionCharacter();	

protected:

	// 重写 APawn::SetupPlayerInputComponent：将各个 UInputAction 绑定到本类成员函数
	virtual void SetupPlayerInputComponent(class UInputComponent* PlayerInputComponent) override;

protected:

	// 增强输入回调：接收 MoveAction 的 FInputActionValue，提取二维向量后转发给 DoMove
	void Move(const FInputActionValue& Value);

	// 增强输入回调：接收 LookAction / MouseLookAction 的 FInputActionValue，提取二维向量后转发给 DoLook
	void Look(const FInputActionValue& Value);

public:

	// 处理角色平面移动输入（同时支持键鼠/手柄输入与触控 UI/蓝图调用；virtual 允许子类如 APBZPlayerCharacter 重写）
	// Right：左右轴输入值（右为正，左为负）；Forward：前后轴输入值（前为正，后为负）
	UFUNCTION(BlueprintCallable, Category="Input")
	virtual void DoMove(float Right, float Forward);

	// 处理相机视角旋转输入（同时支持键鼠/手柄与触控 UI/蓝图调用）
	// Yaw：左右水平旋转增量；Pitch：上下垂直俯仰增量
	UFUNCTION(BlueprintCallable, Category="Input")
	virtual void DoLook(float Yaw, float Pitch);

	// 开始跳跃（供蓝图或触控按钮调用，内部转发到 ACharacter::Jump()）
	UFUNCTION(BlueprintCallable, Category="Input")
	virtual void DoJumpStart();

	// 结束跳跃蓄力/松开跳跃键（供蓝图或触控按钮调用，内部转发到 ACharacter::StopJumping()）
	UFUNCTION(BlueprintCallable, Category="Input")
	virtual void DoJumpEnd();

public:

	// 内联 Getter：获取弹簧臂组件 CameraBoom（FORCEINLINE 提示编译器直接展开，避免函数调用开销）
	FORCEINLINE class USpringArmComponent* GetCameraBoom() const { return CameraBoom; }

	// 内联 Getter：获取跟随相机组件 FollowCamera
	FORCEINLINE class UCameraComponent* GetFollowCamera() const { return FollowCamera; }
};

