// Copyright Epic Games, Inc. All Rights Reserved.
// ============================================================================
// 文件说明：PhantomZeroAction.Build.cs
// 作用：定义主游戏模块 PhantomZeroAction 的模块构建规则（ModuleRules）。
//      用于配置预编译头策略、头文件搜索路径以及所依赖的引擎模块清单。
// ============================================================================

// 引入 UnrealBuildTool 命名空间，提供 ModuleRules、ReadOnlyTargetRules、PCHUsageMode 等类与枚举
using UnrealBuildTool;

// 定义主模块构建规则类，继承自 ModuleRules，类名必须与模块文件夹名一致
public class PhantomZeroAction : ModuleRules
{
	// 构造函数：接收只读的目标配置 Target（如当前是否构建编辑器、目标平台等），并调用基类构造
	public PhantomZeroAction(ReadOnlyTargetRules Target) : base(Target)
	{
		// 启用显式或共享预编译头（IWYU 模式）：每个 .cpp 只需包含自己真正用到的头文件，可显著提升编译速度
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		// 将当前模块的根目录（Source/PhantomZeroAction）加入公共头文件搜索路径，
		// 这样代码中可以直接用 #include "Core/..." 或 #include "Traversal/..." 按相对模块根目录的方式引用头文件
		PublicIncludePaths.Add(ModuleDirectory);

		// 添加公共依赖模块（对外暴露的头文件与实现均可直接使用的引擎模块）：
		// - "Core"：基础类型（FVector、FString、TArray、数学库、日志宏等）
		// - "CoreUObject"：UObject 对象系统、反射（UCLASS/UPROPERTY/UFUNCTION）与垃圾回收
		// - "Engine"：游戏框架核心（AActor、ACharacter、UActorComponent、AHUD、动画与物理系统等）
		// - "InputCore"：按键键值定义（EKeys，例如 EKeys::E、EKeys::LeftShift 等）
		// - "EnhancedInput"：UE5 增强输入系统（UEnhancedInputComponent、UInputAction、UInputMappingContext）
		// - "UMG"：Unreal Motion Graphics 界面系统（UUserWidget、CreateWidget 等）
		// - "Slate"：底层 UI 框架（如触摸屏虚拟摇杆 SVirtualJoystick 的检测接口）
		PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "InputCore", "EnhancedInput", "UMG", "Slate", "GameplayAbilities", "GameplayTags", "GameplayTasks", "Niagara", "PBZCombatRuntime" });
		// 仅在构建编辑器目标（Target.bBuildEditor 为 true）时，私有依赖 UnrealEd 编辑器模块，避免打包独立游戏时引入编辑器依赖
        if (Target.bBuildEditor) PrivateDependencyModuleNames.Add("UnrealEd");
    }
}