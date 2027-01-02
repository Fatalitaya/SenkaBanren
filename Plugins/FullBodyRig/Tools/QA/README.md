# 全身摆姿复测

从项目根目录打开 Windows PowerShell 5.1 或 PowerShell 7。第一次运行只检查本地文件，耗时很短。

```powershell
$qa = '.\Plugins\FullBodyRig\Tools\QA\RunPoseLab.ps1'
& $qa
```

默认的 `Check` 读取项目描述、插件开关、Cook 关卡列表、角色和材质资产、姿势库、两张地图及六个 Blender 样本。它会报告缺文件、空文件和未取回的 Git LFS 指针。可附带下文的路径参数检查外部工具。此步骤不启动 UE、Blender 或 Git，不写入文件。资产引用及插件二进制兼容性要到后续步骤才能验证。

如果运行脚本受限，先确认项目来源，遵守所在团队的脚本签名策略。若机器只有 Windows 默认限制，且允许执行本地脚本，可使用 `powershell.exe -NoProfile -ExecutionPolicy RemoteSigned` 开一个临时窗口，在其中运行上述命令。关闭窗口后该设置失效。

## 常用路径

示例路径均需换成本机位置。请使用已经完成构建的 UE 5.9、项目启用的其他插件、Visual Studio C++ 工具链和 Windows SDK。测试使用硬件渲染。先关闭占用项目 DLL 的编辑器，避免并行跑同一个工程。脚本不会下载依赖或重做绑定资产。

```powershell
$ue = 'D:\UE_5.9'
$run = 'Review01'
& $qa -Stage Build,Tests,Workflow,Preview -EngineRoot $ue -Label $run
```

这组命令适合摆姿交互回归。进一步检查动画、打包和两组实机性能可沿用同一名称。

```powershell
& $qa -Stage Playback,Package,Win64 -EngineRoot $ue -Label $run -Frames 360
```

`-EngineRoot` 可以指向安装目录或其中的 `Engine` 目录。默认使用 `-Rhi dx11`，也可选 `dx12`，跨轮比较时保持一致。包体为 Win64 Development，检查入口在 Shipping 中关闭。`Package` 调用项目的 BuildCookRun，使用当前 Cook 配置和已构建的编辑器。若只改变 C++ 或重新拉取代码，请先执行 `Build`。

## 完整验收

完整流程还需要 Blender 5.3.1、`character-rig-craft` 技能目录、v028 的原始工程和会话脚本。`session28.py` 旁应保留原配的 `hero_body28.zip`。这些文件由本地传入，请仅使用可信来源。默认使用 Blender 目录下 `5.3\python\bin\python.exe` 执行普通 Python 分析。如安装布局不同，可用 `-Python` 指定含 NumPy 的解释器。依赖 `bpy` 和 `mathutils` 的步骤始终由 Blender 执行。

```powershell
$options = @{
    Label     = 'Full01'
    EngineRoot = $ue
    Blender   = 'D:\Blender\blender.exe'
    SkillRoot = 'D:\Rig\character-rig-craft-main'
    V028Blend = 'D:\Rig\全身_v028\工程\主角_全身_v028_自由摆姿.blend'
    Session28 = 'D:\Rig\全身_v028\插件\session28.py'
}
& $qa @options -Stage Check
& $qa @options -Stage All
```

脚本按表中顺序串行执行选中的阶段。多选请在 PowerShell 窗口用 `& $qa -Stage Build,Tests` 的写法，直接把逗号列表传给 `powershell.exe -File` 会被当成一个字符串。分步复测时使用相同的 `-Label` 读取前一步结果，重跑同一阶段请更换名称。名称以英文字母开头，可含数字、下划线和短横线，最多 32 个字符。若省略，脚本按当前时间生成。两次全量采样和包体分别需要数 GB 空间，另预留引擎构建、Cook 和缓存空间。

| 阶段 | 做什么 | 核对依据 |
|---|---|---|
| `Build` | 编译 SenkaBanrenEditor Win64 Development | 构建返回码，编译输出 |
| `Tests` | 跑插件编辑器测试及单独的 `-game` 骨骼网格测试 | 逐项检查求解、匹配、台阶、姿势传递、压陷、自接触、摆动及网格绑定 |
| `Workflow` | 验证关卡初始视角，在空序列叠加原舞步，匹配、撤销、重做、保护上一帧、镜像至另一角色，再开新进程读档 | `Write.log`、`Read.log` 的手腕变换、手指断言和 `manifest.txt` |
| `Preview` | 实际关卡视口逐帧拖动，移动台阶，检查控件，再启动并结束 PIE | 两角色各两档 1920×1080 预览，单次 240 帧。常规编辑中位数须达到 30 FPS |
| `Reference` | 在后台对三套源文件执行 `bl_check.py` 和 `bl_scan.py`，提取各自的静息骨架、顶点和姿势 | `Reference` 下逐角色日志、源网格扫描和三个 NPZ 文件 |
| `Sample` | 导出双角色 LOD 0、逐层姿势、连续与跳转样本、两段原动画及半帧 | `frames.csv` 是二进制数据的帧索引，时间单位秒，位置单位厘米 |
| `Repeat` | 在独立编辑器进程重跑采样 | 与 `Sample` 分目录保存，下一步由 `Measure` 逐点对比 |
| `Views` | 由 UE 实测网格渲染正、背、侧、斜下、线框和剪影，含关节特写、握臂、分层膝盖和两段动作 | 先看灰模与轮廓，记录异常部位及帧号。默认每格 320 像素，可设 `-TileSize 512` |
| `Measure` | 分析分层差异、连续性、脚底、循环，分别跑常规和严格两种三角面相交检查。有参考数据时再算顶点映射和截面 | 每角色 `metrics.json`、CSV、肘膝剖面。若有重开样本，检查 raw、live、full 的匹配数及最大位移 |
| `Playback` | 编辑器 `-game` 下以固定 24、60 FPS 步长各跑 8 秒示例序列 | 每档 192 或 480 个测量帧、六张截图、腕部活动范围和稀疏 Morph 样本 |
| `Package` | 构建、Cook、Stage、Pak、IoStore、归档 | `Cook.stdout` 及归档目录中的可执行文件 |
| `Win64` | 运行实际包体，复查双人序列，并分别跑两段原动作 | 单角色各跑 Fast 和 Full，四角色另加 Off 对照，共 16 组 |

如果没有 v028，可只选 `Sample,Repeat,Views,Measure` 并传入 `-EngineRoot`、`-Blender` 与 `-SkillRoot`。这条路径能检查 UE 的帧间变化、重开一致性和三角面相交。缺少 `Reference` 时不会生成同拓扑逐点对照或 v028 剖面。仅在完整流程通过后再对外报告跨拓扑结果。

要单独复测两次启动的一致性，可使用以下命令。

```powershell
& $qa -Stage Sample,Repeat,Measure -Label Repeat01 -EngineRoot $ue -Blender $options.Blender
```

`Sample` 和 `Repeat` 各启动一个编辑器进程。`Measure` 先核对骨架、蒙皮、三角形索引和按序排列的帧号、动作、采样号、层及时间，保留跳转时重复访问的帧。耗时 `surface_ms` 可以不同。随后 `measure.py --repeat` 逐层核对 raw、live、full 的所有采样，顶点或骨骼位置的最大偏差超过 0.01 毫米会终止流程。只有一份样本时，`Measure` 会警告并跳过跨进程对比。`Workflow` 的独立读写进程另行验证序列和姿势能否重开。

释放后的接触位移单独核验。两名角色在 `release` 帧的 live 和 full 顶点位置必须完全一致，即 `metrics.json` 中的 `contact.release.peak_mm` 为零。仅看到 `changed` 为零还不够，该项只统计位移超过 0.01 毫米的顶点。

`metrics.json` 中的 `repeat` 同时比较骨骼位置、旋转和最终表面，位置容差为 0.01 毫米，旋转容差为 0.01 度。`review` 复测独立审查指出的两条肩袖边和三个裙摆采样点，长度单位为厘米。编号仅适用于当前两套 UE LOD 0，换拓扑后须重选位置。

## 查结果

以 `Saved/PoseLab/` 为基准，各组记录如下。

- `Runs/<Label>/Logs/<阶段>/` 包含独立的 UE 日志或工具标准输出。自动化除检查退出码外，也检查对应测试的 `Test Completed. Result={Success}` 及实测标志。只运行 `Tests` 时，Samples、Viewport、Workflow 可能返回成功但未执行场景，需另选各自阶段。
- `Runs/<Label>/Reference`、`Views`、`Measures` 依次保存源文件扫描、看图页和测量结果。每组均位于对应的 `Runs/<Label>/` 下。
- `Samples/<Label>` 与 `Samples/<Label>-Repeat` 分别保存两次采样。各角色目录中的 `skin.csv`、`skeleton.csv`、`vertices.f32`、`bones.f32` 和 `triangles.u32` 可由 [samples.py](samples.py) 读取。
- `Workflow/Run_<GUID>/` 存放临时序列与姿势，`Workflow/last.txt` 由每次写入更新。脚本在两次打开之间核对它与本轮副本，避免把其他轮次当作本轮的重开结果。
- `Preview/` 保存控制器截图和逐帧耗时。`Playback/` 保存编辑器游戏进程的 CSV 和 PNG。`Win64/<Label>/Windows/` 保存实际包体，包内记录在 `SenkaBanren/Saved/PoseLab/Playback/`。截图在计时结束后依次切机位拍摄，人物姿势会随播放变化。
- 运行期间引擎会照常更新中间文件和本机缓存。脚本没有重建场景、覆盖角色配置、更新预设或保存 Blender 原工程的步骤。

**读数要配合画面。** `wall_ms` 是帧间墙钟时间，`surface_ms` 只计角色表面求值。固定步长测试检验动画时间采样，实时吞吐请看 `fixed=0` 的单人和四人记录。游戏测量预热 90 帧，实时档由 `-Frames` 决定有效帧数。检查 `median` 的同时看 `p95` 和尖峰对应帧，保留硬件、RHI、帧率上限和画质设置。

`layers.csv` 比较辅助、基础、实时和接触层。`pointwise.csv` 依赖同一角色的静息拓扑映射。`*_sections.csv` 以肢段长度归一化，截面凸包面积包含衣物，不能直接推算软组织体积。`motion.csv` 记录近地顶点速度和离地情况，请对照原动作及连续帧区分滑步和主动腾空。

两种相交统计都在 `Runs/<Label>/Measures/` 下，每列按部位对计数。空白表示该项没有检查，零表示检查后没有命中。两者都不能量出穿透深度。看图时还要检查轮廓、折痕是否张开、装饰层是否错位。

- `*_hits.csv` 使用 `intersections.py` 默认的 live、full、source、swing、play24、play60 层。每个三角面至少两个顶点属于对应区域，排除静息时共点或近乎共点的面后，记录 BVH 相交对数。
- `*_crossings.csv` 使用 `--strict --layers live full play60`。三个顶点须全部属于对应区域，排除静息时相邻的面，只计边穿过另一面内部且交线段长度超过 0.1 毫米的三角形对。对照两张表时请选同一角色、动作、采样号和层。

## 人工复核与账本

脚本不代填技能账本。先记录冷读观察，再用数字定位。可在建立本轮 `Runs/<Label>` 后，使用技能自带工具新建一本复测账。

```powershell
$skill = $options.SkillRoot
$book = ".\Saved\PoseLab\Runs\$($options.Label)\audit.json"
python "$skill\scripts\kb.py" ask knee,elbow --brief
python "$skill\scripts\audit.py" --book $book start '双角色绑定与摆姿复测'
python "$skill\scripts\audit.py" --book $book add ask '深屈回程是否出现跳变'
```

用 `seen` 记录具体帧、视角和观察，用 `close` 对应每项原始诉求。安排未参与修改的审查者在工程副本复核，并记录实际复审结论。最后执行 `python "$skill\scripts\audit.py" --book $book gate --draft $draft`，其中 `$draft` 指向本轮报告草稿。保留仍可见、未解决和缺少证据的项目。
