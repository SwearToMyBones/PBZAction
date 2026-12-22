# 地形动作的 Gameplay Tag 归属

[跨系统调用链](ActionIntegration.md) · [GAS 交接说明](TraversalGAS.md)

## 从一个问题开始

角色挂在梯子上，玩家按 W 仍然可以爬，按普通跳跃却不能直接从模板角色起跳。原因在于角色先把方向交给梯子和滑沙，再决定是否执行普通移动。普通移动与普通跳跃分别查询 ASC 的行为限制。想知道角色正抓着第几档，仍然读梯子组件的 Step。跨系统共享的事实用标签表示，组件内部的连续数值和动画阶段留在局部状态机。

## 谁维护哪些数据

| 标签或属性 | 添加者与解除时机 | 读取方和约束 |
|---|---|---|
| GA 的 Asset Tags，旧字段 AbilityTags | 每个 GA 的类默认值，随资产保存 | GAS 按能力类型匹配。不会自动成为角色状态 |
| State.Traversal.Active | 八个 GA 的 Activation Owned Tags，随能力结束撤销 | Activation Blocked Tags 阻止并发进入。协调器抑制空闲候选 |
| State.Traversal.Action.* | 每个 GA 只持有自己的一个叶标签 | 角色用 PlumPole 路由桩内动作。其他系统可查询具体状态。不要手动加这些身份标签 |
| Combat.State.Active | 战斗 GA 激活时持有，结束时由 GAS 释放 | 地形 GA 拒绝新激活，协调器隐藏交互提示，普通移动需先经过取消窗口 |
| CharacterState.Forbid.Combat | 八种穿越 GA 激活时持有，外部来源也可持有 | 战斗连招提交前检查，战斗 GA 再检查直接激活 |
| CharacterState.Forbid.WeaponSwitch | 八种穿越 GA 激活时持有，外部来源也可持有 | 装备组件对所有换装入口执行同一检查 |
| CharacterState.Forbid.Move | 全部地形 GA 持有，允许外部另加一份 | 屏蔽角色父类的常规移动。保留挂梯输入、转向和桩间移动 |
| CharacterState.Forbid.Jump | 全部地形 GA 持有，允许外部另加一份 | 限制模板 Jump。横跑、插坡、滑沙和桩内专用指令先交给活动组件 |
| CharacterState.AbilityState.Dash.Forbid | 全部地形 GA 持有 | 限制地面发起快速上桩。当前桩内远跳仍走局部规则，工程没有单独的通用冲刺能力 |
| CharacterState.Forbid.Interact | 外部限制来源持有，例如对话，退出时由该来源撤销 | 协调器统一隐藏提示并拒绝主动交互，包括横跑换墙。不会锁住自动滑沙或组件内部调用 |
| CharacterState.Forbid.Traversal | 外部限制来源持有 | 阻止发起新地形能力。协调器隐藏入口，GAS 也阻止直接激活。不取消现有动作，横跑能力内换墙仍可用 |

要同时禁止新动作和换墙，可同时持有最后两项。需要立即结束已激活的能力时，应走 GAS 取消路径。禁止新激活本身没有取消语义。项目当前没有自动施加最后两项的剧情或冷却系统。

公共规则见 [TraversalGameplayAbility.cpp](../Source/PhantomZeroAction/Abilities/TraversalGameplayAbility.cpp)。需要从 C++ 高频读取的标签声明在 [TraversalTags.h](../Source/PhantomZeroAction/Abilities/TraversalTags.h)，定义在 [TraversalTags.cpp](../Source/PhantomZeroAction/Abilities/TraversalTags.cpp)。只供资产匹配的标签在 [DefaultGameplayTags.ini](../Config/DefaultGameplayTags.ini)。同一标签只在一处注册。

## 八个蓝图的身份

内容浏览器打开 /Game/Traversal，找到对应子目录的 GA。进入 Class Defaults，搜索 Tags。所有角色状态使用 State.Traversal.Action. 加上表中第一列。能力标签与角色状态分开，避免把匹配能力的查询误用成角色状态查询。

| 子目录与状态后缀 | GA 的 Asset Tag | 来源 |
|---|---|---|
| PlumPole | Ability.SpecialMove.Pole | 原作持有标签，工程用作能力标识 |
| Ladder | Ability.SpecialMove.ClimLadder | 工程命名，沿用导出类的 ClimLadder 拼写 |
| Wall | Ability.SpecialMove.Mantle | 工程命名，翻墙和向上跑墙仍共用此能力 |
| SideWallRun | Ability.Action.Hun.SpecialMove.SideRunning | 原作持有标签，工程用作能力标识 |
| DownSlide | Ability.SpecialMove.DownSliding | 工程命名 |
| SlopeSlide | Ability.SpecialMove.SlopeSlide | 工程命名 |
| Gap | Ability.Action.Hun.ShachiAbility.ShachiHook.HookMove | 原作能力标签 |
| RopeSwing | Ability.SpecialMove.RopeSwing | 原作能力标签 |

GA_PlumPole 的 Block Abilities With Tag 按导出配置添加 Ability.Action.Stance、Ability.Action.Hun.ShachiAbility、Ability.Action.Hun.Weapon.Switch、Ability.Action.Hun.UseItem、Ability.Action.Hun.AirDash。当前工程只有部分匹配能力。标签配置不代表这些玩法已实现。未接入对应消费者的无敌、受击、腿部 IK 状态没有伪造。原作证据可查 [梅花桩默认对象](../Reference/PBZ_Pole/Logic/GA_StandingOnPole.38.Default__GA_StandingOnPole_C.json)。

## 边界与调试

1. 在 [QueryInteraction](../Source/PhantomZeroAction/Core/TraversalCoordinatorComponent.cpp) 检查 HUD 和 E 的公共候选，在 [RequestTraversal](../Source/PhantomZeroAction/Abilities/TraversalActionComponent.cpp) 检查提交。主动输入受限与能力被禁止是不同失败原因。
2. 在 [玩家输入](../Source/PhantomZeroAction/Core/PBZPlayerCharacter.cpp) 观察动作内输入与普通输入。GetActiveAction 仍根据组件判断阶段。GAS 会在启动期间先添加标签，具体地形检测可能尚未通过，不能直接把 ActiveOn 改成只读公共锁，否则会把本次启动当成冲突。
3. 运行 PIE，使用 showdebug abilitysystem 查看活动能力与持有标签。对单个标签可在调试器观察 GetTagCount。爬梯正常计数为 1，外部另加跳跃限制后为 2。爬梯退出只能减到 1。外部来源退出后归零。不能把计数强制写成 0。
4. [梯子测试](../Source/PhantomZeroAction/Tests/LadderInterruptProbe.cpp) 用临时 Loose Tag 模拟外部持有者，分别覆盖外部强停动画、ASC 主动取消、拒绝重复激活和其他来源的限制保留。业务中如需持续时间和叠加策略，可以由以后独立的 Gameplay Effect 管理。

## 资产工作流

已保存的 GA 是实际运行配置。普通调参不用执行生成脚本。[TraversalTags.py](../Tools/TraversalAssets/TraversalTags.py) 为旧版 GA 补齐必要标签，保留额外标签并拒绝冲突的动作身份。初次创建新 GA 时 Migrate.py 只初始化新资产。八份 GA 蓝图在版本管理范围内。动画等依赖见[恢复工程](ActionIntegration.md#恢复工程)。

修改规则时同步更新标签字典、GA 类默认值和校验规则。新增标签前确定它是能力身份、角色状态还是行为限制，并指定唯一负责释放该份计数的来源。暂时需要验证单一标签时优先在测试里模拟外部来源。

~~~powershell
& D:/ue5/UE_5.8/Engine/Binaries/Win64/UnrealEditor-Cmd.exe "$pwd/PhantomZeroAction.uproject" -run=pythonscript "-script=$pwd/Tools/TraversalAssets/Validate.py" -nullrhi -unattended -nosound
& ./Tools/TestTraversal.ps1 -Fps 60 -Cases AbilityCancel,LadderInterrupt,PlayCourse,PlaySideWallRun
~~~

Validate.py 只读检查八个类的能力标识、状态归属、公共限制、互斥条件及桩上能力阻止列表。确认 TAG_POLICY_OK changed=0、TRAVERSAL_VALIDATED 和进程退出码 0。
