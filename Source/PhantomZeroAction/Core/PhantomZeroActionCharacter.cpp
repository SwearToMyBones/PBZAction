// Copyright Epic Games, Inc. All Rights Reserved.
// ============================================================================
// 文件说明：PhantomZeroActionCharacter.cpp
// 作用：实现第三人称基础角色的默认组件构建、移动参数配置、增强输入绑定以及移动/视角/跳跃处理逻辑。
// ============================================================================

// 包含本类的声明头文件（放第一位）
#include "Core/PhantomZeroActionCharacter.h"
// 引入本地玩家头文件
#include "Engine/LocalPlayer.h"
// 引入相机组件 UCameraComponent 完整定义
#include "Camera/CameraComponent.h"
// 引入胶囊体碰撞组件 UCapsuleComponent 完整定义
#include "Components/CapsuleComponent.h"
// 引入角色移动组件 UCharacterMovementComponent 完整定义（控制速度、跳跃、转向、制动等物理参数）
#include "GameFramework/CharacterMovementComponent.h"
// 引入弹簧臂组件 USpringArmComponent 完整定义
#include "GameFramework/SpringArmComponent.h"
// 引入控制器基类 AController（用于读取相机控制旋转 GetControlRotation）
#include "GameFramework/Controller.h"
// 引入增强输入组件 UEnhancedInputComponent（用于 BindAction）
#include "EnhancedInputComponent.h"
// 引入增强输入子系统头文件
#include "EnhancedInputSubsystems.h"
// 引入增强输入值结构 FInputActionValue（用于从回调中读取 FVector2D 等输入值）
#include "InputActionValue.h"
// 引入项目主头文件，以使用 LogPhantomZeroAction 日志分类
#include "PhantomZeroAction.h"

// 构造函数：配置角色的碰撞体积、旋转方式、移动手感参数以及弹簧臂+跟随相机结构
APhantomZeroActionCharacter::APhantomZeroActionCharacter()
{
	// 设置角色根碰撞胶囊体的尺寸：半径 42 cm、半高 96 cm（总高度 192 cm，匹配标准人形角色）
	GetCapsuleComponent()->InitCapsuleSize(42.f, 96.0f);
		
	// 关闭角色直接跟随控制器（鼠标/摇杆）旋转的开关，让控制器旋转仅带动摄像机绕角色转动，而不是让角色硬转
	bUseControllerRotationPitch = false;
	bUseControllerRotationYaw = false;
	bUseControllerRotationRoll = false;

	// 开启「朝向移动方向自动转向」：角色向哪个方向走，身体就平滑转向哪个方向（经典第三人称动作游戏手感）
	GetCharacterMovement()->bOrientRotationToMovement = true;
	// 设置角色的转向角速度：仅绕 Yaw（垂直 Z 轴）以每秒 500 度的速度平滑旋转
	GetCharacterMovement()->RotationRate = FRotator(0.0f, 500.0f, 0.0f);

	// 提示：以下移动参数在这里给出默认值，实际迭代调优时可直接在派生的角色蓝图中覆盖，无需重新编译 C++
	// 起跳瞬间的垂直向上初速度（单位：cm/s）
	GetCharacterMovement()->JumpZVelocity = 500.f;
	// 空中控制系数（0~1）：0.35 表示角色在跳跃滞空时仍能保留 35% 的横向变向操控力
	GetCharacterMovement()->AirControl = 0.35f;
	// 地面行走/奔跑的最大水平移动速度（单位：cm/s，500 cm/s = 5 m/s）
	GetCharacterMovement()->MaxWalkSpeed = 500.f;
	// 使用手柄摇杆轻推时的最低模拟行走速度（防止微推摇杆时角色完全静止不动）
	GetCharacterMovement()->MinAnalogWalkSpeed = 20.f;
	// 地面松开移动键后的刹停减速度（单位：cm/s^2），值越大急停越利落
	GetCharacterMovement()->BrakingDecelerationWalking = 2000.f;
	// 空中松开移动键后的水平空气制动减速度（单位：cm/s^2）
	GetCharacterMovement()->BrakingDecelerationFalling = 1500.0f;

	// 创建弹簧臂默认子对象 "CameraBoom"（遇到地形或墙壁阻挡时会自动拉近相机，避免相机穿墙）
	CameraBoom = CreateDefaultSubobject<USpringArmComponent>(TEXT("CameraBoom"));
	// 将弹簧臂挂接到角色的根组件（胶囊体 RootComponent）下，随角色一起移动
	CameraBoom->SetupAttachment(RootComponent);
	// 设置相机与角色之间的默认臂长为 400 cm（子类 APBZPlayerCharacter 会将其拉远至 560 cm）
	CameraBoom->TargetArmLength = 400.0f;
	// 允许弹簧臂跟随玩家控制器的旋转（玩家转鼠标/右摇杆时，相机围绕角色旋转）
	CameraBoom->bUsePawnControlRotation = true;

	// 创建跟随相机默认子对象 "FollowCamera"
	FollowCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("FollowCamera"));
	// 将相机挂接到弹簧臂末端的内置插槽 USpringArmComponent::SocketName 上
	FollowCamera->SetupAttachment(CameraBoom, USpringArmComponent::SocketName);
	// 相机自身不再叠加控制器旋转（因为父级弹簧臂已经旋转过了，避免重复旋转）
	FollowCamera->bUsePawnControlRotation = false;

	// 说明：继承自 ACharacter 的骨骼网格体（Mesh）和动画蓝图（AnimBlueprint）资产引用，
	// 统一在派生的角色蓝图资产中指定，避免在 C++ 中直接硬编码资产路径。
}

// 绑定输入组件：将增强输入动作（InputAction）与本类的响应函数关联起来
void APhantomZeroActionCharacter::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	// 尝试将基础 UInputComponent 安全向下转型为 UE5 增强输入组件 UEnhancedInputComponent
	if (UEnhancedInputComponent* EnhancedInputComponent = Cast<UEnhancedInputComponent>(PlayerInputComponent)) {
		
		// 绑定跳跃动作：按下触发 Started 时调用 ACharacter::Jump（因为 Jump 是虚函数，实际会多态派发到子类重写版本）
		EnhancedInputComponent->BindAction(JumpAction, ETriggerEvent::Started, this, &ACharacter::Jump);
		// 松开触发 Completed 时调用 ACharacter::StopJumping，结束跳跃按键按住状态
		EnhancedInputComponent->BindAction(JumpAction, ETriggerEvent::Completed, this, &ACharacter::StopJumping);

		// 绑定移动动作：持续按住期间每帧触发 Triggered，调用 Move 解析 2D 摇杆/WASD 输入
		EnhancedInputComponent->BindAction(MoveAction, ETriggerEvent::Triggered, this, &APhantomZeroActionCharacter::Move);
		// 绑定鼠标视角动作：鼠标移动触发 Triggered 时调用 Look 转动视角
		EnhancedInputComponent->BindAction(MouseLookAction, ETriggerEvent::Triggered, this, &APhantomZeroActionCharacter::Look);

		// 绑定手柄视角动作：右摇杆推动触发 Triggered 时同样调用 Look 转动视角
		EnhancedInputComponent->BindAction(LookAction, ETriggerEvent::Triggered, this, &APhantomZeroActionCharacter::Look);
	}
	else
	{
		// 如果项目设置未启用 EnhancedInputComponent，打印明确错误日志提示开发者检查输入系统配置
		UE_LOG(LogPhantomZeroAction, Error, TEXT("'%s' Failed to find an Enhanced Input component! This template is built to use the Enhanced Input system. If you intend to use the legacy system, then you will need to update this C++ file."), *GetNameSafe(this));
	}
}

// 处理增强输入系统传来的移动事件
void APhantomZeroActionCharacter::Move(const FInputActionValue& Value)
{
	// 从通用输入值容器中提取二维向量：X 分量对应左右（A/D 或摇杆水平轴），Y 分量对应前后（W/S 或摇杆垂直轴）
	FVector2D MovementVector = Value.Get<FVector2D>();

	// 将提取出的左右和前后分量路由给虚函数 DoMove（便于子类如 APBZPlayerCharacter 统一拦截扩展）
	DoMove(MovementVector.X, MovementVector.Y);
}

// 处理增强输入系统传来的视角旋转事件
void APhantomZeroActionCharacter::Look(const FInputActionValue& Value)
{
	// 从输入值中提取二维视角增量：X 对应水平偏航（Yaw），Y 对应垂直俯仰（Pitch）
	FVector2D LookAxisVector = Value.Get<FVector2D>();

	// 转发给虚函数 DoLook 执行实际的控制器旋转输入
	DoLook(LookAxisVector.X, LookAxisVector.Y);
}

// 根据当前摄像机水平朝向，把 2D 移动输入转化为世界空间中的角色移动输入
void APhantomZeroActionCharacter::DoMove(float Right, float Forward)
{
	// 仅在角色已被控制器（Controller）接管时才能读取相机控制旋转
	if (GetController() != nullptr)
	{
		// 获取玩家控制器当前的完整三维旋转（包含 Pitch 俯仰、Yaw 偏航、Roll 滚转）
		const FRotator Rotation = GetController()->GetControlRotation();
		// 只保留水平偏航角 Yaw，将 Pitch 和 Roll 归零，确保无论相机仰视还是俯视，角色都只在水平地面上移动
		const FRotator YawRotation(0, Rotation.Yaw, 0);

		// 由水平旋转构建旋转矩阵，取出其本地 X 轴单位向量作为「相机正前方」方向（UE 中 X 轴向前）
		const FVector ForwardDirection = FRotationMatrix(YawRotation).GetUnitAxis(EAxis::X);

		// 取出同一旋转矩阵的本地 Y 轴单位向量作为「相机正右方」方向（UE 中 Y 轴向右）
		const FVector RightDirection = FRotationMatrix(YawRotation).GetUnitAxis(EAxis::Y);

		// 向 CharacterMovementComponent 累加前后与左右方向的移动输入向量，驱动角色移动
		AddMovementInput(ForwardDirection, Forward);
		AddMovementInput(RightDirection, Right);
	}
}

// 将视角旋转增量应用到玩家控制器，从而转动弹簧臂与跟随相机
void APhantomZeroActionCharacter::DoLook(float Yaw, float Pitch)
{
	// 仅当存在有效控制器时才施加旋转输入
	if (GetController() != nullptr)
	{
		// 增加控制器的水平偏航角输入（左右转视角）
		AddControllerYawInput(Yaw);
		// 增加控制器的垂直俯仰角输入（上下抬头/低头）
		AddControllerPitchInput(Pitch);
	}
}

// 供蓝图/UI 调用的起跳入口函数
void APhantomZeroActionCharacter::DoJumpStart()
{
	// 通知角色执行跳跃（触发 ACharacter::Jump 或子类的重写版本）
	Jump();
}

// 供蓝图/UI 调用的停止跳跃入口函数
void APhantomZeroActionCharacter::DoJumpEnd()
{
	// 通知角色结束跳跃按键按住状态
	StopJumping();
}
