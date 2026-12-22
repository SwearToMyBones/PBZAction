# 八套地形交互的资产工作流与可接手性审查

> 这里保留重构前的实现与测试记录。当前能力、输入、资产归属和验证方法请读 [GAS 版本交接说明](TraversalGAS.md)。

2026-12-09 · UE 5.8 · [架构与阅读路线](TraversalArchitecture.md)

## 结论

按“接手者能在编辑器里找到内容、独立调整、保存、复用，重新导入后仍保留修改”的标准，整体未通过。运行时分工有学习价值，内容制作仍明显依赖最初写脚本的人。当前适合作为可玩的动作研究工程。直接把现有做法推广到更多动作，会持续增加交接成本。

本次静态检查覆盖运行时代码、构建脚本、磁盘资产和测试入口。没有在原工程上执行覆盖实验、性能分析或全量回归。下文区分已看到的写入路径和仍需实测的后果。视频、动画、曲线能支持行为还原，不能证明 PBZ 内部也采用同一架构。

## 最重要的三处问题

### 1. 编辑器能保存，下一次生成却可能丢修改

墙、横跑、插坡、滑沙、摆荡的 Motions 是可序列化的组件默认值。以[翻墙脚本](../Tools/BuildWallCourse.py#L172)为例，脚本整体赋值后保存玩家蓝图。如果动画师先改其中一项，随后有人为重建测试场景运行同一脚本，旧值就可能被生成值取代。五个人改五套动作还可能同时修改同一个二进制蓝图。其余四处写入见[横跑](../Tools/BuildSideWallRunCourse.py#L181)、[插坡](../Tools/BuildDownSlideCourse.py#L182)、[滑沙](../Tools/BuildSlopeSlideCourse.py#L133)、[摆荡](../Tools/BuildRopeSwingCourse.py#L146)。

独立 Data Asset 也需要保护。[梅花桩生成器](../Tools/BuildPoleMotionProfile.py)会写配置，[Profile 的编辑器代码](../Source/PhantomZeroAction/Traversal/PlumPole/PlumPoleMotionProfile.cpp#L20)还依赖动画图节点和引脚结构调整连线。编辑器逻辑有 WITH_EDITOR 隔离，但调整图结构后依然需要检查生成器。普通动作再导入不应顺带修改人工维护的 AnimGraph、玩家默认值或关卡。

**建议先明确每个字段由谁维护。** 导入器只更新生成数据，记录源文件标识、内容摘要、采样率和生成版本。人工 Profile 引用生成数据，另存覆盖项。键失效时报告具体资产和动作，禁止静默丢弃覆盖。场景搭建、首次初始化、动画再导入拆为独立命令，写入前列出差异。把需要操作编辑器图的工具移入编辑器模块。

### 2. 多处正式表现仍依靠基础体拼装

[插坡](../Source/PhantomZeroAction/Traversal/DownSlide/DownSlideComponent.cpp#L105)创建方块火花，[滑沙](../Source/PhantomZeroAction/Traversal/SlopeSlide/SlopeSlideComponent.cpp#L61)创建方块尘团。[跨隙表现](../Source/PhantomZeroAction/Traversal/Gap/GapTetherComponent.cpp#L69)每帧计算分段实例变换，数量变化时清空再添加。以可见跨度 1200 cm 估算，约 92 段 × 8 个基础体，合计约 736 个实例变换。这是代码规模估算，不能当作绘制调用次数或性能实测。

影响最直接的是美术无法仅通过替换资产完成造型、消散曲线和变体调整。建议把火花、沙尘做成可预览的 Niagara System 与材质实例，把固定造型做成网格资产。可伸缩表现使用可替换网格配实例或样条，参数由蓝图或配置引用。运行时提供接触位置、法线、速度、端点、强度和启停状态。基础体保留给灰盒与调试。

### 3. 动画有资产，完整动作时间线仍分散

工程已有 Manny 动画序列、重定向资源和动画蓝图。多套系统通过动态 Montage、手动定位播放时间、采样位移和角色移动配合，例如[摆荡播放](../Source/PhantomZeroAction/Traversal/RopeSwing/RopeSwingComponent.cpp#L150)与[滑沙播放](../Source/PhantomZeroAction/Traversal/SlopeSlide/SlopeSlideComponent.cpp#L154)。这个方案便于复现变速和对齐。代价是检查接触、过渡、取消、位移修正时经常需要同时读 Python、样本表和 C++。直接拖动动画序列无法预览整个交互。

先用一条翻墙动作试点。需要人工剪辑的分段放进持久化 Montage Sections，接触标记、连续窗口和权重分别考虑 Notify、Notify State 和 Curve。空间对齐可评估 Motion Warping，也可保留有原作证据的自定义轨迹。保留源时间与播放时间映射，明确唯一位移驱动，避免根运动重复施加。若仍手动跳帧，验证跨帧事件、循环和中断清理，不能假设所有通知会自然触发。纯采样动作也可保留动态播放，但应提供可预览、可校验的编辑入口。

## 逐项判断

| 系统 | 值得保留 | 接手障碍与第一步 |
|---|---|---|
| 梅花桩 | 独立 DA_PlumPoleMotion、桩点和动作状态 | 分离生成轨迹与人工调参，停止在普通导入时改动画图 |
| 爬梯 | DA_LadderMotion、可调梯长与间距、[构造阶段重复排列](../Source/PhantomZeroAction/Traversal/Ladder/LadderActor.cpp#L25) | 暴露美术网格及对齐参数。按梯长排列横档合理，保留构造逻辑 |
| 翻墙 | 空间探测和落点判断适合 C++ | [高度分档和距离](../Source/PhantomZeroAction/Traversal/Wall/WallTraversalComponent.cpp#L54)与选片耦合。提取可校验的高度、厚度、动作和偏移规则，显示失败原因 |
| 横向跑墙 | 左右侧、换墙和退出状态清晰可追踪 | 分离动作库和换墙窗口，补途中障碍测试。[组件](../Source/PhantomZeroAction/Traversal/SideWallRun/SideWallRunComponent.cpp) |
| 固定跨隙 | DA_GapCrossing、入口和落点可随实例调整 | 替换逐帧拼装表现，将[脚本摆放](../Tools/BuildGapCourse.py)的重复场景组合保存为可复用蓝图或 Level Instance |
| 插坡下滑 | 具名样本区分源时间和位移 | 独立动作库，接触事件驱动 Niagara，移除正式路径中的方块火花 |
| 滑沙 | [坡道实例参数](../Source/PhantomZeroAction/Traversal/SlopeSlide/SlopeSlideTrack.h)、地面适配和离坡判断 | 将动画窗口与尘效从玩家默认值和组件代码中分离 |
| 绳索摆荡 | [场景 Actor](../Source/PhantomZeroAction/Traversal/RopeSwing/RopeSwingActor.cpp#L36)已有材质入口，动态贴手有实际需要 | 提供可替换网格、对齐点和预览，保留动态端点更新。动作库独立保存 |

## 运行时骨架怎么学

先读[玩家](../Source/PhantomZeroAction/Core/PBZPlayerCharacter.cpp)、[协调器](../Source/PhantomZeroAction/Core/TraversalCoordinatorComponent.cpp#L56)、[梯子组件](../Source/PhantomZeroAction/Traversal/Ladder/LadderTraversalComponent.cpp)。角色负责接收输入，协调器让提示与执行共享候选选择，各组件处理局部状态。探测、碰撞、插值、恢复控制权和自动化测试都值得保留在 C++。默认子对象、运行时创建实例、对变化端点求解本身都是合理工具。

协调器仍逐类查询状态并分派，新增动作需要修改多个分支。先统一候选结果、退出原因和中断恢复约定，保留各动作自己的状态机。无需为了形式统一引入大型框架。

[输入](../Source/PhantomZeroAction/Core/PBZPlayerCharacter.cpp#L36)直接绑定 E，[HUD](../Source/PhantomZeroAction/Core/PBZPlayerHUD.cpp#L23)另写一次 E。即使共享交互判断，改键后提示仍可能错误。将交互与狮头切换接入 IA 和 IMC，提示由 WBP 读取当前映射。保持默认 E 单键交互、H 狮头切换、梯子上下快速通行。数学常量和算法约束留在代码，内容人员需要反复调整的值才进入资产。

## 迁移顺序与验收

1. **先保护手工成果。** 在副本保存当前蓝图默认值、关卡和轨迹基线。拆开生成与摆场命令。改一个窗口、一个材质和一个点位，保存重启、连续再导入两次，三项修改仍在，第二次无无关资产变化。
2. **用翻墙贯通一次。** 将旧 Motions 无损迁入独立 Profile，角色只引用资产。比对键、动画引用、样本数、时间和落点后再移除旧字段。接手者能独立新增高度档，校验器能定位缺片、区间重叠、空样本和非法时间。用第二个角色复用并单独覆盖一项。
3. **迁移另外四套并替换占位表现。** 美术能在编辑器替换网格、调整粒子和预览。关卡人员复制、旋转、移动交互实例后可直接测试，不依赖固定世界坐标或名称匹配。输入临时改键后提示同步，测完恢复默认。
4. **再推广时间线和公共逻辑。** 对照同一录屏检查接触帧、落点、退出与恢复。运行[已有测试](../Tools/TestTraversal.ps1)的 30/60 FPS 用例，增加再导入保留、缺资产、打包加载检查。运行测试通过只覆盖对应场景，无法替代制作流程验收。

后续新增动作提交时，附上资产路径、人工可改字段、生成器写入范围、关卡摆放方法、验证结果和仍属占位的内容。原作提取值、视频估计值、工程自定值分别标注。接手者应能完成日常内容修改而无需重新编译或通读生成脚本。
