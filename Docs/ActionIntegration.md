# 战斗、穿越与武器装备交接

适用 UE 5.8 单机训练关。下面的规则来自本项目代码、已保存资产和自动化测试。原作的全部 C++、网络预测与取消策略未得到验证。

## 从一次换武器读代码

1. 打开 `BP_PlumPolePlayerController` 的 Default Mapping Contexts。它引用 `IMC_Traversal` 和 `IMC_Equipment`。战斗输入由 CombatInputResolver 从输入配置添加。角色蓝图 `BP_PBZPlayerCharacter` 的 Weapon Slot Actions 与 Weapon Loadout 按相同下标配对。槽位从零开始，HUD 显示实际映射键。
2. [角色](../Source/PhantomZeroAction/Core/PBZPlayerCharacter.cpp) 创建组件，初始化 ASC，并保留蓝图已序列化的 WeaponMesh、LeftWeaponMesh、WeaponLoadout、CurrentWeaponIndex、ActiveWeaponDef 字段和四个换装函数。武器数组和当前值只有一份。角色 BeginPlay 在组件初始化完后申请装备起始武器。
3. [装备组件](../Source/PhantomZeroAction/Equipment/WeaponEquipmentComponent.cpp) 将数字键、轮换、按标签及直接传入资产的请求汇合到 EquipDefinition。检查定义、必要引用、ASC 限制及回调重入。切换连招配置成功后再写槽位、武器引用和外观。外部定义不在槽位中时索引为 INDEX_NONE，下一次轮换从首槽开始。
4. [连招组件](../Plugins/PBZCombat/Source/PBZCombatRuntime/Private/Combo/CombatComboComponent.cpp) 负责旧窗口、输入缓冲、旧技能、事件监听及新技能授予。换配置时同步广播的 OnComboConfigChanged 表示连招配置已变更，此时外观还未刷新。请勿在此回调再次换装。
5. [时间轴任务](../Plugins/PBZCombat/Source/PBZCombatRuntime/Private/Abilities/AbilityTask_CombatTimeline.cpp) 区分连续派生与换武器。派生交给下一招混合，换武器取消旧能力时，从取消帧的姿势混出。只把旧 Montage 的采样速度设为零，权重继续淡出，避免旋转斩在混合过程中跨过半圈产生姿势跳变。默认混出 0.26 秒，可在 CombatCombo 的 Weapon Switch Blend Out 调节。播放时保留其他 Montage 组，同组仍按引擎规则互斥。
6. [表现组件](../Source/PhantomZeroAction/Presentation/WeaponPresentationComponent.cpp) 在装备时读取 DA_Weapon 的双手网格和握姿，在 PostPhysics 按动画曲线更新挂点。Weapon 和 Weapon2 各有独立的手、骨盆权重与四元数缓存。换装时重置缓存，缺少曲线时回到待机握姿。跨手混合距离可在组件默认值 Max Hand Blend Distance 中调节。

## 行为限制与状态归属

| 条件 | 行为 | 实现位置 |
| --- | --- | --- |
| 战斗能力激活 | 禁止启动地形 GA，隐藏 E 提示，保留战斗中换武器 | Combat.State.Active 由战斗 GA 持有，协调器和八个地形 GA 检查 |
| 穿越能力激活 | 禁止战斗技能与换装，保留当前穿越组件的局部操作 | 地形 GA 持有 CharacterState.Forbid.Combat 和 CharacterState.Forbid.WeaponSwitch |
| 外部限制 | 单独禁止战斗或换装，已有状态按各自生命周期结束 | 每个来源只释放自己添加的标签计数 |
| 桩上 Shift 与鼠标 | 使用梅花桩远跳和攻击。地面时由战斗或上桩判断接管 | IA_Combat_Dodge、Light、Heavy 关闭 Consume Input。战斗输入优先级较高，独占按键会让低优先级的桩上操作收不到事件 |
| 落地 | 角色移除自己添加的 InAir。技能的 AirAttackUsed 由该技能结束时释放 | OnMovementModeChanged 和 UCombatGameplayAbility::EndAbility |

新增穿越蓝图时使用 UTraversalGameplayAbility，并同步 [TraversalTags.py](../Tools/TraversalAssets/TraversalTags.py) 的身份和校验规则。新增武器时配置 DA_Weapon、DA_Combo、技能注册表、连招表和技能定义，再将武器加到角色 Weapon Loadout。新增直选槽位还需在 IMC_Equipment 和 Weapon Slot Actions 添加对应 IA。Tab 可遍历有效槽位。

## 恢复工程

1. 在空工作目录检出同一版工程。Git 范围包含 .uproject、插件源码、主模块、配置、脚本、测试地图、玩法蓝图、输入、动作配置和战斗数据。二进制按 .gitattributes 处理。预览资产、个人目录、外部提取目录和本地备份不进入 Git。
2. 由工程持有人提供与 [LocalContent.sha256](../Tools/LocalContent.sha256) 一致的本地依赖。在工程根目录恢复匹配压缩包内的 Content 子目录。请勿直接覆盖另一套正在编辑的资产。包中仅含 Git 忽略的运行资源及清单，不含源码、参考导出和烘焙工具输入。
3. 在根目录执行 `python Tools/ContentSnapshot.py`。它逐个核对本地依赖并列出新增、变化和缺失项。新增或修改资源后，关掉编辑器并执行 `python Tools/ContentSnapshot.py --snapshot`，生成按内容版本命名的私有 ZIP，回读校验并更新清单。把清单随本次工程配置一起保存，另行保管相同版本的 ZIP。Git 不提供本地美术二进制，单机副本也不能替代异地备份。
4. 编译 PhantomZeroActionEditor Win64 Development 后打开 L_TraversalTest。日常修改优先使用数据资产、连招树与时间轴编辑器。不要为启动工程重建场景或重新导入动画。

## 验证

在项目根目录使用 PowerShell。两个测试脚本默认使用 D 盘 UE 5.8，可通过 -Engine 调整。

```powershell
& ./Tools/TestCombat.ps1
& ./Tools/TestTraversal.ps1 -Fps 60
& ./Tools/TestTraversal.ps1 -Fps 30 -Cases ActionOwnership,PlayCourse,AbilityCancel
```

[ActionOwnershipTest.cpp](../Source/PhantomZeroAction/Tests/ActionOwnershipTest.cpp) 在真实训练梯前按数字键，启动轻攻击，验证八个 GA 的标签条件及直接接梯，战斗中换装，再接梯并验证所有换装入口、Tab、动画、外部计数以及取消后恢复。PlayCourse 还覆盖 Shift 远跳。使用 -PlumPoleAttackExit 可将第一次下桩改成鼠标跳出攻击。测试使用 NullRHI，不能替代渲染画面、材质和动画观感检查。

下面的命令只读校验资产。旧版工程缺少换装输入或能力标签时，在备份后把脚本参数换成 Tools/CombatAssets/EquipmentInput.py 执行一次迁移，再用新进程复查。该迁移创建缺失的输入资产、补充必要标签与默认引用，并将三个共享动作的 Consume Input 设为关闭。它保留已有键位映射。

```powershell
$editor = 'D:/ue5/UE_5.8/Engine/Binaries/Win64/UnrealEditor-Cmd.exe'
foreach ($script in 'Tools/CombatAssets/ValidateEquipment.py','Tools/TraversalAssets/Validate.py') {
    & $editor "$PWD/PhantomZeroAction.uproject" -run=pythonscript "-script=$PWD/$script" -unattended -nullrhi -nosound
    if ($LASTEXITCODE -ne 0) { throw "Validation failed $script" }
}
```

## 实机衔接检查

[ActionFlowTest.cpp](../Source/PhantomZeroAction/Tests/ActionFlowTest.cpp) 提供两条用于逐帧复查的路线。每次启动独立游戏进程。只有测试起点会摆放角色，路线中使用 PlayerController 注入真实按键事件，经过项目的 Enhanced Input 映射。加上 ActionFlowCapture 后启用测试相机，UE 逐帧保存 PNG 到 Saved/ActionFlow 的时间戳子目录。RenderOffscreen 使用图形设备，回归脚本里的 NullRHI 路径仅用于逻辑检查。

```powershell
$editor = 'D:/ue5/UE_5.8/Engine/Binaries/Win64/UnrealEditor-Cmd.exe'
foreach ($case in 'FlowLadder','FlowWall') {
    $test = "PhantomZeroAction.Traversal.$case"
    $log = "$PWD/Saved/Logs/$case.log"
    & $editor "$PWD/PhantomZeroAction.uproject" /Game/Traversal/Maps/L_TraversalTest -game -RenderOffscreen -Windowed -ResX=960 -ResY=540 -Benchmark -FPS=30 -ActionFlowCapture -Unattended -NoSplash -NoSound "-ExecCmds=Automation RunTests $test;Quit" "-TestExit=Automation Test Queue Empty" "-AbsLog=$log"
    if ($LASTEXITCODE -ne 0 -or !(Select-String -Path $log -SimpleMatch "Result={Success} Name={$case}" -Quiet)) { throw $test }
}
```

- FlowLadder 使用亡命斩马刀轻击，攻击期间尝试 E，换绝影双刃后接梯，攀爬、滑降、离梯后立即重击并换装。FlowWall 持斩马刀翻过 2 米墙，在墙顶重击并切回黑魔伤。两条路线都在穿越中尝试 Tab 和鼠标输入。
- 武器定义的 Carry Socket 和左右 Carry Transform 使用骨骼局部空间。当前六套资产采用 Manny 的 spine_03。双刀分层交叉放置。梅花桩保留原有桩上动作，其他穿越临时收纳，退出后恢复手部挂点。收纳使用本工程的 Manny 手臂过渡动画，见下文。
- 新武器在首个战斗能力开始前不采用旧技能残留曲线。WeaponPresentation 的 Idle Floor Clearance 使用移动组件的当前地面和刀身局部正 Z 端点，地面待机时只修正刀尖向下的角度，不改攻击判定。武器方向不符合此约定时需先校正资产轴向。
- 查看 FLOW_SUMMARY 记录的换装收势手腕峰值速度及刀尖坐标。穿越中的线段测试沿武器局部 Z 轴检查场景阻挡，可发现深度穿插。刀刃宽度、与角色自身的重叠和全部视角仍需结合画面检查。

## 六类地形与六套武器交叉回归

编译 PhantomZeroActionEditor 后，从工程根目录运行以下命令。默认使用独立的 UE 游戏进程，在 L_TraversalTest 中离屏渲染。每条路线只在准备阶段重置角色位置，后续通过玩家控制器模拟按键。每个组合独立断言武器槽位、GAS 状态、目标地形、落点、挂点和换装结果。

```powershell
./Tools/TestWeaponTerrain.ps1
./Tools/TestWeaponTerrain.ps1 -Route Side -EveryFrame
./Tools/TestWeaponTerrain.ps1 -LogicOnly -Fps 60
```

| 路线 | 本次覆盖的动作 |
| --- | --- |
| Pole | 自动上桩，桩上左键跳出攻击 |
| Side | 起跑、按 E 换墙、跳出翻滚 |
| Gap | 锁镰从起点平台跨隙至对岸 |
| Down | 峭壁滑降至落地 |
| Slope | 沿滑道冲出至平地 |
| Rope | 抓绳摆荡至第一处落点 |

- 每组先用数字键装备武器。穿越期间尝试 Tab 和左键，梅花桩改用 R 测试武技限制。着地解除地形状态后约 0.12 秒输入轻击，攻击开始后约 0.19 秒按 Tab，检查下一槽及 6 回到 1 的循环。单组通过不代表整条路线的每种分支都已覆盖。
- 日志在 Saved/Logs/WeaponTerrain-*.log。MATRIX 记录穿越帧数、刀身与世界相交次数、挂点异常次数及换装收势时右手峰值速度。双武器分开计数。1200 cm/s 是排查收势跳变的工程阈值。主观流畅度仍需结合画面复核。
- 截图在 Saved/TerrainQA/运行编号/路线与槽位。文件名依次记录帧序号、测试阶段和地形与战斗两个状态位。阶段 4 是穿越，5 是落地，6 和 7 是起手与攻击，8 是换装。默认每 8 个穿越帧采样一次，同时记录关键阶段。EveryFrame 会明显增加磁盘写入。
- 武器表现由 WeaponPresentationComponent 在 TG_PostUpdateWork 读取骨骼最终姿势，基础挂点来自武器数据资产。WeaponTraversalClearance.cpp 用球形扫掠约束刀身两端，手持固定握点，背负围绕背带旋转，坡脚两端冲突时允许背带有限平移。Traversal Clearance 和 Clearance Release Time 可在组件默认值里调节。避让仅作用于地形期间的显示模型，不修改招式曲线、伤害检测、输入规则和角色位移。

## Manny 收刀、拔刀与换装

### 动画来源

本地已有的 PSA 中没有独立的成对收拔动画。资源索引里的 TangBlade、DoubleBlade、SnakeDual 等 WeaponIn 和 WeaponOut 名称只能证明条目存在，不能证明六个槽位分别使用这些片段。本工程使用六段由 RTG_HunToManny 重定向到 Manny 的已提取动作末帧提供手型和基础姿势，再按各自的握柄变换与背带变换，用 UE AnimationCore 的双骨骼 IK 烘焙两段原创过渡。没有把攻击招式当作完整收拔动作播放。

| 武器 | Manny 基础握姿动画（均以 Manny_A_Hun_ 开头） | 动作范围 |
| --- | --- | --- |
| 黑魔伤 | HeiMoShang_A | 右臂 |
| 炽刃 | ChiRen_Attack_A | 右臂 |
| 白影 | BaiYing_A | 右臂 |
| 白山风雷剑 | BaiShanDual_Attack_A | 双臂 |
| 绝影双刃 | DoubleBlade_Light_A01 | 双臂 |
| 亡命斩马刀 | WangMingZhanMaDao_Attack_A | 右臂 |

### 从资产到运行时

1. 在 /Game/Combat/Animations/Transfers 编辑 AS_Manny_武器名_Sheathe 与 AS_Manny_武器名_Draw。默认收刀 0.45 秒，交接在第 14 个采样间隔。拔刀 0.50 秒，交接在第 6 个采样间隔。采样率为 60 Hz。
2. 在 DA_Weapon_* 的 Weapon / Carry 分类绑定动画。WeaponArmWeight 控制手臂层权重，WeaponCarryWeight 控制刀柄从手到背部的混合，WeaponOnBack 的 0.5 阈值决定真正重挂的时机。调整交接时间时要一起校准三条曲线。
3. ABP_PlumPoleManny 的 DefaultSlot 和 Output Pose 中间有 Weapon Transition (Arms) 节点。节点在游戏线程读取表现组件的状态，动画线程只采样已有序列和混合锁骨分支。保留基础姿势的根运动、下肢和战斗曲线。Handover Blend Time 用于不同武器之间和中断时的短暂手臂混合。
4. 武器切换时，装备槽和 GAS 配置先提交。WeaponTransfer.cpp 等旧刀交给背带再换显示模型。新刀握柄帧取自该武器自己的 WeaponOnBack 曲线，避免重复举手。攻击抢先触发时优先提交当前模型并退回招式曲线，梅花桩继续保留手持动作。收刀与拔刀自动衔接已有地形状态，无需额外按键。
5. 工具代码在 Source/PhantomZeroActionEditor，仅供编辑器使用。Tools/CombatAssets/BuildWeaponTransitions.py 在 UE Python 环境中运行，默认保留已经存在的序列与自定义引用。只有显式设置环境变量 REBAKE_WEAPON_TRANSFERS=1 才覆盖同名序列，重烘焙前应备份手调内容。

### 复测

```powershell
./Tools/TestWeaponTerrain.ps1 -Route Gap -EveryFrame -ObserveTransfer
./Tools/TestWeaponTerrain.ps1 -LogicOnly -Fps 60
```

ObserveTransfer 让角色落地后等待 0.68 秒再攻击，用于观察完整拔刀。默认仍在约 0.12 秒发动轻击，检查拔刀被打断的路径。过渡期间同时检查挂点顺序、武器轴线、换装结束后的左右手模型和收势峰值。测试的峰值用来筛查跳变，还需要从游戏镜头复核刀柄和手掌的位置。
