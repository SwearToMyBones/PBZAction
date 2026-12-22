# 追命锁镰的固定缺口互动

> 这里保留重构前的实现与测试记录。当前能力、输入、资产归属和验证方法请读 [GAS 版本交接说明](TraversalGAS.md)。

## 在关卡里体验

打开 [L_TraversalTest](../Content/Traversal/Maps/L_TraversalTest.umap)。出生后转身，沿正后方的坡道上到深绿色平台。朝对面木台移动，靠近黄线时金色圆环上方出现 E。按一次 E 即可跨越。松开方向看完整落地收势，持续向前则在落地恢复阶段接跑。到达木台后转身朝原绿色平台走近黄线，原平台边缘同样设有返程钩锁圆环（`Gap - Return`），按 E 可直接飞回原平台（`+80 cm` 上坡跨隙）。

[实机演示](../Reference/Manny_GapTraversal.mp4) · [原速并排对照](../Reference/Manny_GapComparison.mp4) · [架构总览](TraversalArchitecture.md)

## 原作依据与训练关选择

- [参考视频](../影之刃零追命锁镰.mp4) 约 34.5–36.5 秒出现固定缺口提示、地面起手、跨越和落地接续。对照视频按可见起手近似对齐，双方均为原速。画面无法证明按键按住时长、原作距离阈值或精确取消帧。
- 本地 `Reference/PBZ_Hook/Logic/GapBlocker` 中有 GrabPoint、LandArea、TriggerBox、互动事件和 2500 厘米的 DisplayPointDistance。训练关沿用预设互动点和 E 键，不开放任意墙面交互。
- 从已提取的地形序列重定向了 5 段到 Manny。视频中的一次快速通过使用地面 Start、Flying、End_01。另两段 Start_Air 和 Flying_Loop 保留在资源目录。视频没有展示空中起手或悬停分支，本次没有给它们添加触发规则。
- [构建脚本](../Tools/BuildGapCourse.py) 从 Start 与 Flying_Shot 两份 Montage 的 AnimSegments 读取片段边界和速度。选 Shot 是根据视频时长和姿势作出的匹配，尚无原作运行时分支日志。表中时间取自资源，实机输入和测试观察会有帧量化误差。

|阶段|源动画时间|实际播放时长|
|---|---|---|
|Start|0–0.767 秒，原速|约 0.767 秒|
|Flight|前 0.13 秒原速，余下至 1.15 秒按 2.2 倍|约 0.594 秒|
|Landing|End_01 前 2.517 秒按 1.2 倍|完整约 2.097 秒|

完整约 3.46 秒。训练关允许在 End_01 源时间达到 0.46 秒后通过移动输入恢复控制，约在启动后 1.74 秒。该窗口和链条伸缩时机均为 Manny 适配，可在 [DA_GapCrossing](../Content/Gap/DA_GapCrossing.uasset) 修改。挂点使用圆环，链条为实例化几何表现。没有复刻原作完整装备外观、镜头、音效或场景美术。

## 代码阅读顺序

1. [协调组件](../Source/PhantomZeroAction/Core/TraversalCoordinatorComponent.cpp) 让 HUD 与 E 使用相同的查询顺序。当前空闲优先级为梯子、侧跑、缺口、翻墙。移动选桩保持独立。跨越期间禁止重复交互及普通跳跃。
2. [场景点](../Source/PhantomZeroAction/Traversal/Gap/GapTraversalPoint.h) 只描述允许进入的区域、表现锚点和落区。角色移动逻辑在 [GapTraversalComponent](../Source/PhantomZeroAction/Traversal/Gap/GapTraversalComponent.cpp)。FindInteraction 检查站地、区域、朝向、视线、落区支撑和胶囊净空。按 E 时重新检查。
3. [动作配置](../Source/PhantomZeroAction/Traversal/Gap/GapMotionProfile.h) 将每个采样点的 Root 和 SourceTime 分开保存。实际时长决定查表位置，SourceTime 驱动 Montage，Root 驱动胶囊。相邻段先扣除各自第一帧，再接到上段终点，避免 End_01 自带的远距离根偏移被重复累加。
4. PositionFor 以 End_01 约 0.30 秒时的根位置为接触参考，把原轨迹对齐到落区中心下方的可行走表面。保留原始腾空起伏和接触后的收势步幅。该对齐方式是训练工程实现。当前只支持静态平台，起步时锁定落点，途中不追踪移动地面。
5. [GapTetherComponent](../Source/PhantomZeroAction/Traversal/Gap/GapTetherComponent.cpp) 在姿势更新后读取 Manny 左手，连接到 GrabPoint。它只绘制视觉效果。ContactRoot 和 LandArea 决定落点。显示期间通过实例化方块组成环节，仍有逐帧更新成本。
6. 遇到阻挡时胶囊 Sweep 会停下。动画中断、互动点失效、主动取消和正常结束都走 Finish。清理链条和本动作 Montage，再将仍处于禁用状态的角色移交给 CharacterMovement。途中中断时允许自然下落。

## 自己摆放

从内容浏览器拖入 [BP_GapTraversalPoint](../Content/Gap/BP_GapTraversalPoint.uasset)，或者在大纲中复制 Gap - Crossing。它只含互动信息和圆环，平台需另外摆放。

- 将原点放到起跳侧地面，局部 +X 朝向对岸。建议保持单位缩放，在组件面板分别调整三个子组件。
- EntryArea 包住允许起手的位置，检测的是角色脚底。GrabPoint 放在对岸可见处，避免埋入阻挡 Visibility 的模型。
- LandArea 中心对齐目标地面，让盒子的上下范围夹住可行走表面。给角色胶囊和收势留出空间。测试场使用约 12 米的起点至落点距离和约 0.8 米的下降量。
- 不显示 E 时依次检查角色是否站地、是否已有活动动作、脚点是否在盒内、朝向与视线、落区碰撞。中途掉落时检查胶囊沿途是否遇到障碍。

## 重建与验证

沿用工程现有 Hun 骨架、IK Retargeter 和 Manny。先编译 Editor，在工程根目录用 PowerShell 执行下列命令。构建脚本会更新配置、角色蓝图和测试关卡，手工改动请先保存。已存在的同名训练物件保留原摆放。

```powershell
$ue = 'D:/ue5/UE_5.8/Engine/Binaries/Win64/UnrealEditor-Cmd.exe'
$project = "$pwd/PhantomZeroAction.uproject"
$env:PBZ_IMPORT_SET = 'Gap'
& $ue $project -unattended -nullrhi -run=PythonScript "-script=$pwd/Tools/ImportHunPole.py"
Remove-Item Env:PBZ_IMPORT_SET
& $ue $project -unattended -nullrhi -run=PythonScript "-script=$pwd/Tools/BuildGapCourse.py"
& ./Tools/TestTraversal.ps1 -Cases PlayGap -Fps 60
```

[PlayGap](../Source/PhantomZeroAction/Tests/GapCourseTest.cpp) 覆盖从坡道接近、完整收势、落地接跑、缺少落区地面、重复 E、空中强制停播、飞行中新增阻挡物，以及木台→原绿色平台返程上坡跨隙（`Gap - Return`，`+80 cm` 高差）。它会检查落点、控制释放和链条清理。测试通过不能证明所有高度和距离都贴合。

重录使用下列命令。编码需要 FFmpeg、Pillow、微软雅黑及根目录原始参考视频。

```powershell
& $ue $project /Game/Traversal/Maps/L_TraversalTest -game -unattended -nosound -UseFixedTimeStep -FPS=30 -dx11 -RenderOffscreen -windowed -ResX=960 -ResY=540 -ForceRes -GapCapture '-ExecCmds=Automation RunTests PhantomZeroAction.Traversal.PlayGap' '-TestExit=Automation Test Queue Empty' "-abslog=$pwd/Saved/Logs/GapVideo.log"
python -X utf8 Tools/EncodeGap.py
```
