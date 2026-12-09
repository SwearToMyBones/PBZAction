// 仅在启用开发自动化测试（WITH_DEV_AUTOMATION_TESTS）的构建配置下编译此测试文件
#if WITH_DEV_AUTOMATION_TESTS
// 引入 Unreal 自动化测试框架核心头文件（提供 IMPLEMENT_SIMPLE_AUTOMATION_TEST、TestEqual、TestNotNull 等宏与断言）
#include "Misc/AutomationTest.h"
// 引入软对象路径（FSoftObjectPath）头文件，用于按资产/脚本路径查找、重定向并加载 UObject
#include "UObject/SoftObjectPath.h"

// 注册一个简单自动化测试：
// - 测试类名：FTraversalMigrationTest
// - 测试显示路径："PhantomZeroAction.Traversal.Migration"
// - 标记：在客户端上下文（ClientContext）中运行，归属于产品级过滤分组（ProductFilter）
// 该测试用于验证项目将旧的梅花桩/梯子命名迁移到统一 PBZ/Traversal 命名后，CoreRedirects 配置是否生效且目标资产可正常加载
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTraversalMigrationTest, "PhantomZeroAction.Traversal.Migration",
                                 EAutomationTestFlags::ClientContext | EAutomationTestFlags::ProductFilter)

// 自动化测试入口函数：Parameters 为可选命令行参数，返回 true 表示测试执行流程已完成
bool FTraversalMigrationTest::RunTest(const FString &Parameters)
{
    // 定义局部 Lambda 辅助函数：检查单个旧路径（OldPath）是否能被 CoreRedirects 正确重定向到期望路径（ExpectedPath）并成功加载
    const auto CheckRedirect = [this](const TCHAR *OldPath, const TCHAR *ExpectedPath)
    {
        // 用旧资产/类路径构造软对象路径 FSoftObjectPath
        FSoftObjectPath Path{FString(OldPath)};
        // 根据引擎配置（如 DefaultEngine.ini 中的 CoreRedirects）修正路径到迁移后的新名称
        Path.FixupCoreRedirects();
        // 断言：修正后的路径字符串必须与期望的新路径完全一致
        TestEqual(OldPath, Path.ToString(), FString(ExpectedPath));
        // 断言：按新路径尝试同步加载对应类或资产，返回值不能为空指针，确保目标确实存在且可加载
        TestNotNull(ExpectedPath, Path.TryLoad());
    };

    // 验证旧 C++ 角色类 PlumPoleCharacter 已重定向到统一玩家角色类 PBZPlayerCharacter
    CheckRedirect(TEXT("/Script/PhantomZeroAction.PlumPoleCharacter"), TEXT("/Script/PhantomZeroAction.PBZPlayerCharacter"));
    // 验证旧 C++ HUD 类 LadderHUD 已重定向到统一玩家 HUD 类 PBZPlayerHUD
    CheckRedirect(TEXT("/Script/PhantomZeroAction.LadderHUD"), TEXT("/Script/PhantomZeroAction.PBZPlayerHUD"));
    // 验证旧梅花桩测试地图 L_PlumPoleTest 已重定向到统一翻越测试地图 L_TraversalTest
    CheckRedirect(TEXT("/Game/PlumPole/Maps/L_PlumPoleTest.L_PlumPoleTest"),
                  TEXT("/Game/Traversal/Maps/L_TraversalTest.L_TraversalTest"));
// 仅在编辑器环境（WITH_EDITOR）下才存在蓝图资产本体（UBlueprint 对象，无 _C 后缀）
#if WITH_EDITOR
    // 验证旧角色蓝图资产 BP_PlumPoleCharacter 已重定向到新角色蓝图资产 BP_PBZPlayerCharacter
    CheckRedirect(TEXT("/Game/PlumPole/Blueprints/BP_PlumPoleCharacter.BP_PlumPoleCharacter"),
                  TEXT("/Game/Traversal/Blueprints/BP_PBZPlayerCharacter.BP_PBZPlayerCharacter"));
#endif
    // 验证旧角色蓝图生成类（带 _C 后缀，在编辑器与打包运行时均有效）已重定向到新蓝图生成类 BP_PBZPlayerCharacter_C
    CheckRedirect(TEXT("/Game/PlumPole/Blueprints/BP_PlumPoleCharacter.BP_PlumPoleCharacter_C"),
                  TEXT("/Game/Traversal/Blueprints/BP_PBZPlayerCharacter.BP_PBZPlayerCharacter_C"));
    // 测试执行完毕（具体成败由上述所有 TestEqual / TestNotNull 断言结果决定）
    return true;
}
// 结束 WITH_DEV_AUTOMATION_TESTS 条件编译块
#endif
