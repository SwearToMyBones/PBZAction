# 地形交互系统 · GAS 版本交接说明

2026-12-12 · UE 5.8 · 单机训练关。此页记录当前代码。旧教程和面试手册保留重构前的快照。

## 原作证据与实现边界

提取目录中能找到 GA_StandingOnPole、GA_SpecialMove_ClimLadder、GA_SpecialMove_Mantle、GA_SpecialMove_UpRunning、GA_SpecialMove_SideRunning、GA_SpecialMove_DownSliding、GA_SpecialMove_SlopeSlide、GA_ASM_RopeSwing、GA_Hun_ShachiHook_HookMove 等资产记录。可以确认原作采用能力分工。现有资料不包含完整服务端、原生能力基类、标签关系和全部蓝图接线。

本工程保留训练关的八类动作。Mantle 与 UpRunning 共用 GA_Wall 和同一套几何判定。八个 GA 蓝图分别继承同一个原生能力，存放独立的能力默认值。原作的专用 Ability Task、效果链、费用、冷却和联网预测未复刻。不要把本项目交接方案描述成原作源码。

## 统一标签规则

请先读[标签归属、输入限制和蓝图配置](TraversalTags.md)。所有地形 GA 在激活期间各持有一个动作状态及公共限制，GAS 负责计数和释放。外部系统可以单独限制交互或新能力激活。

## 先追一次接梯

1. [角色](../Source/PhantomZeroAction/Core/PBZPlayerCharacter.cpp)创建 ASC，在 PostInitializeComponents 中把角色同时作为 Owner、Avatar。控制器加载 IMC_Traversal。IA_Interact 的 Started 触发 Interact。
2. [协调器](../Source/PhantomZeroAction/Core/TraversalCoordinatorComponent.cpp)让提示和提交共享查询逻辑。按键时重新查询，空闲顺序为梯、侧跑、插坡、摆荡、跨隙、墙。当前 HUD 仍使用 Canvas，读取映射中的首个键名。走向桩和滑沙有独立入口。
3. [动作基类](../Source/PhantomZeroAction/Abilities/TraversalActionComponent.cpp)在 BeginPlay 按组件的 AbilityClass 授予能力，Spec 的 SourceObject 是本组件。请求走自己的 SpecHandle。直接从外部激活一个没有配套请求的 Spec 会被拒绝。
4. [能力基类](../Source/PhantomZeroAction/Abilities/TraversalGameplayAbility.cpp)采用 InstancedPerActor、ServerOnly。在单机中本地角色具有权威。能力激活持有 State.Traversal.Active，同一标签阻止另一项地形能力启动。协调器仍读局部状态来区分具体动作。两层分工分别是上下文选择和能力互斥。
5. 六种主动交互从 StartTraversal 执行。桩和滑沙先完成空间筛选，申请成功后在原调用点继续起步，避免空闲每帧激活能力。桩间连跳和横跑换墙保持同一个能力实例。按 E 换墙时 Running 分支直接进入组件内切换。
6. [梯子组件](../Source/PhantomZeroAction/Traversal/Ladder/LadderTraversalComponent.cpp)控制接梯、停留、上下移动和离梯。正常释放先恢复局部状态，再 CompleteTraversal。ASC 主动取消时先断开双方引用，再 AbortTraversal 复用原有清理，避免同一能力递归结束。动画被强停由组件检查并释放。

当前设计依赖同步请求。给能力增加消耗前，应先把最终目标和资源校验移到 CommitAbility 之前。异步加载需要显式保存申请上下文和取消代次。局部状态机、采样时钟与动态 Montage 仍由动作组件维护。

## 编辑入口

| 修改内容 | 内容浏览器路径或属性 |
|---|---|
| 玩家、能力绑定、动作配置引用 | /Game/Traversal/Blueprints/BP_PBZPlayerCharacter 的继承组件 |
| 八种能力 | /Game/Traversal/各系统名/GA_系统名 |
| 新迁入的动作库 | /Game/Traversal 下 Wall、SideWallRun、DownSlide、SlopeSlide、RopeSwing 目录内的 DA_*Motion |
| 已有动作库 | /Game/Ladder/DA_LadderMotion、/Game/PlumPole/Retarget/DA_PlumPoleMotion、/Game/Gap/DA_GapCrossing |
| 输入 | /Game/Traversal/Input/IMC_Traversal 和四个 IA。控制器 BP_PlumPolePlayerController 的 DefaultMappingContexts 引用该 IMC |
| 视觉 | /Game/Traversal/Presentation/FX 中两个 NS，Meshes/SM_Ring。玩家组件 SandTrail、SurfaceContact、GapTether 和 BP_GapTraversalPoint 的 Marker 引用它们 |
| 关卡 | /Game/Traversal/Maps/L_TraversalTest |

默认 E 交互、H 切换狮头，鼠标左右键用于桩上动作。Shift 和手柄左肩键只参与桩上快速动作。梯子仍用方向键输入默认快速上下。

翻墙先看 DA_WallMotion 的 Rules。举例，站立、250 cm 深平台、距离 120 cm 会选 HighStand。265 cm 进入下一档。各档下界含、上界不含，全局最高点包含。DepthProbe 决定深入探测距离，FacingThreshold 控制朝向，LiftWindow 控制部分上撑动作的抬升时间。规则必须对应有效 Motions 键。同一种平台条件的高度区间不能重叠。新动作如需不同的位移修正或退出逻辑，仍要检查组件中的专用分支。

## 编辑器工具的写入范围

- [Migrate.py](../Tools/TraversalAssets/Migrate.py) 用于升级旧玩家蓝图。先逐条核对旧动作和新资产序列化内容，再绑定并清空旧表。旧字段只在编辑器构建保留，运行时不回退。已有引用保持原样。当前工程已升级。
- [Input.py](../Tools/TraversalAssets/Input.py) 和 [Presentation.py](../Tools/TraversalAssets/Presentation.py) 用于初始化缺失资产及绑定。已有键位请直接在 IMC 调整。特效是 Niagara 模板起点，已移除插坡旧方块道具与两组方块粒子，尚无正式替代道具。跨隙用持久化网格按距离更新实例。梯子、摆荡和部分测试场景仍保留程序化灰盒。
- [Validate.py](../Tools/TraversalAssets/Validate.py) 只读检查能力、配置、规则、输入引用及表现绑定。命令行使用绝对路径，检查 TRAVERSAL_VALIDATED 和退出码。输入是否实际生效再用自动化用例确认。
- Tools/TraversalAssets/Bake*.py 和 Tools/BuildPoleMotionProfile.py 只通过 [Staging.py](../Tools/TraversalAssets/Staging.py) 写入 /Game/Traversal/Generated 下的预览资产。该目录可重复生成，禁止把它作为手工数据源。比较预览和正式资产后，在编辑器将需要的字段应用到正式配置。重新烘焙不改 AnimGraph。
- Tools/Build*Course.py 只负责各自测试区，直接引用磁盘中的蓝图和材质。运行会保存测试地图，日常调动作不必运行。新增场景请复制已有交互蓝图或放置原生 Actor。脚本仍按测试关卡标签和坐标建样例，重命名实例后重建可能产生重复对象。
- 交付范围和本地依赖校验见[恢复工程](ActionIntegration.md#恢复工程)。

## 验证

在工程根目录执行以下 PowerShell 命令。构建和回归使用安装在 D 盘的 UE 5.8。

~~~powershell
& D:/ue5/UE_5.8/Engine/Build/BatchFiles/Build.bat PhantomZeroActionEditor Win64 Development "-Project=$pwd/PhantomZeroAction.uproject" -WaitMutex
& D:/ue5/UE_5.8/Engine/Binaries/Win64/UnrealEditor-Cmd.exe "$pwd/PhantomZeroAction.uproject" -run=pythonscript "-script=$pwd/Tools/TraversalAssets/Validate.py" -nullrhi -unattended -nosound
& ./Tools/TestTraversal.ps1 -Fps 60
& ./Tools/TestTraversal.ps1 -Fps 30 -Cases AbilityCancel,PlayGap,PlayWalls,PlaySlopeSlideRunOut,PlayLadder
~~~

本次 Editor Development 编译通过。以下按不同测试名称合并成功日志，目录在 Saved/Logs。首次切换 Enhanced Input 时键名导入错误导致超时。修正后用真实按键路径重测。首批 PlayGap 在映射保存之前已经启动并超时，使用第二批成功日志。测试使用固定步长和 NullRHI，未进行打包、GPU 性能测量和视觉等价性验证。

### 60 FPS

- Traversal-20261212-064331-048-60fps · ExtendedLadder、PlayCourse、PlayDownSlide、PlayLadder、PlayRopeSwing、PlaySideWallRun、PlayWalls
- Traversal-20261212-064358-041-60fps · AbilityCancel、LadderEntryVariants、LadderInterrupt、Migration、PlayDownSlideOpposite、PlayGap、PlaySlopeSlideCliffLaunch、PlaySlopeSlideRunOut

### 30 FPS

- Traversal-20261212-064508-831-30fps · AbilityCancel、PlayGap、PlayLadder、PlaySlopeSlideRunOut、PlayWalls
