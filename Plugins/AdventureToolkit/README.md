# Adventure Toolkit

Adventure Toolkit 提供章节数据、播放组件、游戏流程和 UMG 的布局及交互模板。五个用户控件父类都是抽象 C++ 类。菜单、通用控件、对话、选项和历史记录的实例来自项目的控件蓝图。运行时通过游戏实例和数据资产取得内容引用。

## 接入项目

1. 将插件放入项目的 `Plugins` 目录，启用后编译编辑器目标。
2. 在项目内容目录创建控件蓝图。在父类选择器的「所有类」中搜索下表中的类名。先创建选项和历史记录，最后创建主面板。
3. 在 UMG 设计器按下表命名控件，勾选「是变量」并编译。必需控件通过 `BindWidget` 校验。蓝图事件图无需连接按钮或刷新台词。
4. 给剧情 Actor 添加 `AdventurePlayerComponent`。在组件的 `DialogueClass` 选择主面板蓝图，在主面板的类默认值中将 `ChoiceWidgetClass` 设为选项蓝图。
5. 创建 `AdventureChapter` 数据资产，设置 `Entry` 和 `Beats`。用本地玩家控制器、章节及可选的关卡序列播放器调用 `ShowDialogue`。可从序列事件或 Actor 蓝图触发。调用返回值表示是否成功打开界面。

## 控件约定

| 蓝图父类 | 设计器中的控件名 | UMG 类型 | 用途 |
| --- | --- | --- | --- |
| AdventureDialogueWidget | DialogueBody | Widget | 包含台词、继续按钮、选项及历史入口的容器 |
| | LineText | Text Block | 当前台词 |
| | SpeakerText | Text Block，可选 | 角色名，旁白时自动隐藏 |
| | ContinueButton | Button | 线性推进，分支时隐藏 |
| | ChoicesPanel | Panel Widget | 留空的多子项容器，建议使用 Vertical Box |
| | HistoryButton | Button，可选 | 打开历史 |
| | HistoryPanel | AdventureHistoryWidget 子蓝图，可选 | 与 DialogueBody 并列放置，避免一起隐藏 |
| AdventureChoiceWidget | ChoiceButton | Button | 提交当前选项 |
| | ChoiceText | Text Block | 放在 ChoiceButton 内，显示选项文字 |
| AdventureHistoryWidget | HistoryText | Text Block | 建议放在 Scroll Box 内并开启自动换行 |
| | BackButton | Button | 返回当前对话 |

只播放线性章节时可不设 `ChoiceWidgetClass`。组件默认保留最近 200 条记录，可将 HistoryLimit 设为 0～500。0 会关闭记录。内置面板按最新在前显示。提供历史入口及历史面板后，可绑定组件的 `OnHistoryRequested` 来接管展示。内置面板打开时会暂停阅读和镜头。

主面板的 `OnDialogueUpdated` 在自动刷新后触发，可用于启动动画或更新自定义控件。也可从蓝图调用 `Advance` 和 `Choose`，选项索引从 0 开始。

主面板默认开启 **Use Template Layout**。当 `DialogueBody` 与 `ChoicesPanel` 均为 Vertical Box 时，模板会在运行时重排蓝图绑定的控件。台词与选项可以分别滚动，历史和继续按钮留在上方。完整游戏模板按实际键位显示选项快捷键。自定义控制器可调用 `NavigateChoice(-1)` 或 `NavigateChoice(1)` 移动选中项，用 `AcceptChoice()` 确认。关闭此选项或使用其他容器时，沿用设计器布局。

## 播放与迁移

- 升级旧项目时，请为所有调用 `ShowDialogue` 或 `ShowLine` 的组件指定具体控件类。原生 Slate 面板和样式字段已移除。缺少主面板或分支所需的选项类时，调用返回 false，并保留已有会话。
- `DialogueZOrder` 默认为 0。`bShowMouseCursorDuringDialogue` 默认关闭，组件不接管鼠标。启用后会在打开时显示鼠标，关闭时还原。输入模式由项目控制。
- `ShowLine` 可播放单条台词。`ShowDialogue` 默认从 `Entry` 开始，也可指定 `StartAt`。每个节点可指定 `Next` 或 `Choices`，两者均为空时推进即结束。使用镜头指令时传入对应的序列播放器，帧号使用序列的绝对显示帧。
- 自定义展示或编辑器预览可调用 `StartChapter`，通过 `OnBeatChanged` 和 `OnFinished` 接收事件。此路径无需控件和序列播放器，不执行镜头指令。
- 在编辑器的自动化测试中运行 `Plugins.AdventureToolkit`。其中 `DialogueAndSequence` 会启动一次 PIE 并创建临时控件蓝图，无需示例项目。

## 多章节与场景制作

完整游戏从游戏实例的 `Campaign` 进入。旧项目仍可用 `Chapter`、`StoryMap` 和 `Sequence` 启动单章节。现有控件通过 `UAdventureSaveSubsystem` 的蓝图接口调用剧情、存档和偏好功能。

| 类型 | 用途 |
| --- | --- |
| FAdventureStorySession | 统一执行变量变更、条件、选择和访问计数。编辑器预览、运行时及测试共用规则 |
| UAdventureStorySubsystem | 持有当前周目身份、跨地图状态与回放标志，处理章节出口和恢复 |
| UAdventureCampaign | 按顺序引用章节，声明周目变量默认值 |
| UAdventureChapter | 保存入口、台词、选择、分支和出口 |
| UAdventureSceneDefinition | 指定 SceneId、Entry、地图、角色列表和按 ShotId 索引的序列 |
| AAdventureSceneDirector | 注册当前持久关卡，绑定角色与物件，控制演出和暂停 |
| UAdventurePlayerComponent | 提交操作、显示台词、控制阅读进度、在结束前导出状态 |
| UAdventureSaveSubsystem | 读写槽位、解锁与检查点，迁移旧档 |
| UAdventureSettingsSubsystem | 管理偏好、声音、显示预览和渲染模式。旧接口通过转发继续工作 |

1. 创建角色数据资产，填写唯一的 `CharacterId`、名称、颜色、默认类和按名称索引的动作、姿态及情绪蒙太奇。用 `CharacterUpdates` 写入角色的完整逻辑状态。活动、可见、关系、知识、标记、外观、姿态和动作随存档保留。角色实体由关卡提供。
2. 创建章节和场景定义，指定相同的入口节点。将关卡序列放入 `Shots`，填写 `DefaultShot`。节点可用 `ShotId` 切换序列，旧镜头仍用绝对显示帧。正常播放会触发节点音效，快进和恢复会跳过音效。暂停时阅读计时、镜头和角色动画同时停止。
3. 在每个剧情地图的持久关卡放置一个 `AdventureSceneDirector`。指定 Definition 和带播放组件的 Dialogue Owner。用 Characters 把 CharacterId 绑定到场景演员，用 Objects 绑定世界状态键。值为零时隐藏物件及其附属物。标题背景子关卡不注册剧情。复制地图后应在目标地图中重新绑定 Sequencer 相机。
4. 在 Campaign 的 Chapters 中按顺序添加章节 ID、章节软引用和场景列表。第一项为默认场景。普通节点使用 Next 或 Choices。无后继的 `ChapterResult` 进入下一章，也可在 Destination 指定章节 ID。`SceneExit` 使用同章的目标 SceneId，独立入口还需加入 SceneEntries。`Finale` 和旧版无出口节点回标题。
5. 在游戏实例蓝图指定 Campaign。将新地图加入打包设置的 MapsToCook，确保软引用资产在烘焙范围内。项目示例在 `/Game/SenkaBanren/Demo`，从 DA_SenkaCampaign 依次打开 CH00_LastLight 和 CH01_MorningPier。前者沿用 LS_LastLight，后者的 LS_MorningPier 使用五个机位，前 120 帧为移动镜头。

## 章节变量与路线

- 为长期使用的章节指定唯一且稳定的 `ChapterId`。旧资产留空时使用资产名。节点 ID 来自 `Beats` 的键，发布存档后请保持这些键稳定。
- 在 Campaign.Variables 声明跨章整数，在引用它的章节 InitialVariables 中填写同名预览默认值。`ChapterVariables` 随章节重置，`SceneVariables` 每次进入场景时重置。`Changes` 可以赋值，也可以用 bAdd 加上正负增量。World 记录物件状态，CharacterActive 用角色 ID 检查是否活动。进入节点时应用该节点的 `Assignments`，选择分支时先应用选项的 `Assignments`，再进入目标节点。编辑器预览也执行这些规则。
- 线性节点可添加 `Branches`。按顺序取首个同时满足 Condition 和 And 列表的目标，未命中时使用 `Next`。选项的 `Conditions` 必须全部满足才显示，至少保留一个无条件选项。`Choose` 使用过滤后的索引。支持等于、不等于、小于、大于等于四种比较。
- 用 `bCheckpoint` 标记检查点，用 `RouteTitle` 写路线标题。场景出口、章节结果和最终结局由 Exit 区分。编辑器检查变量、条件、目标、缺少兜底选项和从入口无法到达的节点，允许有出口的合流及循环。
- 路线图从左到右展示剧情，合并连续普通台词，保留分歧、合流、回环、检查点、带标题的节点和当前位置。青色实线表示本轮走过的路径，浅色实线表示其他轮次走过的路径，虚线表示未记录。点击标有「回放」的节点或用方向键选择并确认，即可进入重玩确认页。
- 给每个选项填写节点内唯一的 `ChoiceId`。界面仍按可见索引提交，执行时转成稳定 ID。`FAdventureDecision` 记录来源、目标、ID 和访问次数。新版路线按 ID 匹配，允许重新排序。没有 ID 的旧内容仍按原始序号匹配。
- `FAdventureNodeRef` 使用 ChapterId 和 BeatId 区分同名节点。`FAdventureRunState` 保存周目身份、各作用域变量、历史记录、路线、决定、角色和世界状态。`FAdventureState` 在此基础上保存演出和阅读位置。切章后仍可在路线页切回已探索章节查看本轮路径。
- 在项目里监听 `OnBeatChanged` 并保存关键节点的 `ExportState`。路线回放用 `RestoreNode` 传入当时的完整状态。它恢复变量、选择目标、对话历史、已显示字数、游玩时长、序列显示帧和播放状态，不再次应用节点赋值或广播进入事件。仅预览时控制器和序列播放器均可为空。

## 存档迁移与回放

`FAdventureCheckpoint` 以 RunId、章节、节点和访问次数区分快照。打开已探索的关键节点可选择快照，本轮优先。同一章中的循环也保留不同的访问次数。回放会复制状态并分配新的临时 RunId。临时周目可以解锁路线和结局，自动和快速存档暂停。另存到空白手动槽位成功后才会切换继续游戏目标。退出回放或保存失败会保留之前的目标。

版本 2 沿用 UE SaveGame 和尾部 CRC。加载时校验槽位类型、章节、节点、变量和序列帧。读档、检查点和回放使用同一套兼容性规则。版本 1 的 SenkaRecord 和 AdventureRecord 可迁移至 LastLight，保留 Power、镜头、已显示字数、历史、阅读进度和两个结局。只有目标能唯一确定选项时才补录其 ID。新增变量使用定义中的默认值。加载快照时直接重建表现，不重复应用增量或选择。

`_Progress` 按章节保存已读、已见、经过的路线和结局。`_Checkpoints` 独立保存完整快照。短时间内的多次变更会合并写入，切图、退出时排空队列。损坏时尝试读取 `_Backup`，写回前先保留损坏文件的原始字节。手动档、自动档和快速档均跳过损坏槽位。偏好保存在独立的 `UAdventurePreferences`。

## 阅读控制

在 `ShowDialogue` 前用 `ConfigureReading` 配置每秒字数、自动阅读延迟、快进范围、字号倍率和背景不透明度。旧项目默认瞬间显示，字速为零也会立即显示。可选的 `DialogueBackground` 需为 Border。未显示完的台词第一次 `Advance` 会补全，分支出现时自动阅读和快进停止。

将当前章节的全局已读集合填入 `ReadNodes`，用 `OnLineRead` 更新项目的全局进度。用 `SetAutoRead` 和 `SetFastForward` 开关阅读模式。打开项目菜单时调用 `SetReadingPaused(true)`，关闭时传入 false。暂停中导出的状态保留了打开菜单前的播放意图。使用下方的完整游戏模板时，插件会管理存档、缩略图、跨关卡切换、按键和全局进度。

## 完整游戏模板

项目可直接用蓝图继承下列类。在「项目设置 → 地图和模式」中选择游戏实例、默认游戏模式和标题地图。组件和章节仍可单独使用，只有继承 `AdventureGameInstance` 的游戏实例才创建 `AdventureSaveSubsystem`。

| 父类 | 在蓝图的「类默认值」中设置 |
| --- | --- |
| `AdventureGameInstance` | `TitleMap`、`StoryMap`、`Chapter`，按需指定 `Sequence`、`OpeningSound`、`PreviewSound`、`VolumeMix` 和六个 `SoundClasses`。为存档指定稳定的 `SlotPrefix` 和 `PreferencesSlot` |
| `AdventureGameMode` | 将 Player Controller Class 指向项目的玩家控制器蓝图 |
| `AdventurePlayerController` | `MenuClass` 指向菜单控件蓝图，`MenuZOrder` 控制显示层级 |
| `AdventureMenuWidget` | `ControlClass` 指向通用控件蓝图。可另配 `QuickControlClass`、`RowClass`、`SaveCardClass`。未指定时回退到通用控件 |
| `AdventureControlWidget` | 在设计器中绑定按钮、文字、滑块和预览图。焦点颜色由 `FocusedTextColor` 和 `FocusedButtonTint` 控制 |

在剧情关卡放置带有 `AdventurePlayerComponent` 的 Actor，并选好 `DialogueClass`。使用 Campaign 时还需在场景导演上显式指定该 Actor。控制器在进入剧情关卡时自动开始新章节或恢复跨关卡存档。关卡蓝图无需再调用 `ShowDialogue`。新游戏才会播放 `OpeningSound`。存档使用 UE SaveGame 序列化并附加 CRC，手动档索引为 0～59。

### 同步加载界面

使用 `AdventureGameInstance` 的项目默认启用地图加载界面。在游戏实例蓝图的「Adventure → Loading」中可关闭 `Auto Loading Screen`，或修改 `Loading Text`。界面显示当前章节标题和循环动画。

- **自动切图**。从当前游戏实例的 `PreLoadMapWithContext` 开始，目标关卡完成首次视口绘制后结束。新游戏、继续、读档、回放、返回标题和蓝图 `Open Level` 都走这条路径。地图加载失败时释放自动加载状态。
- **手动控制**。蓝图从 `Get Game Instance` 转换到 `AdventureGameInstance`，在同步工作前调用 `BeginLoading`，完成、失败或取消时调用 `EndLoading`。重复开始只需结束一次。手动和自动状态相互独立，跨关卡保留手动状态时，应在新关卡或游戏实例中结束它。
- **事件**。`IsLoading` 查询两种状态的并集。`OnLoadingStarted` 在首次进入加载时触发，`OnLoadingFinished` 在两种状态都结束时触发。关闭自动切图界面仍可使用手动接口。

在独立游戏或打包版中，UE 的 MoviePlayer 使用独立 Slate 加载线程，在游戏窗口内播放动画，无需额外程序或视频。同步操作应紧接在 `BeginLoading` 之后。游戏恢复逐帧运行时，尚未结束的手动加载界面会转到普通视口，下一次切图会重新启用加载线程。

在编辑器内嵌 PIE 或单线程渲染模式下，UE 会禁用 MoviePlayer，普通 Slate 界面可能随游戏线程暂停。请用 Standalone Game 验证同步加载。渲染线程本身阻塞也会影响动画。可在 `-game` 模式运行自动化测试 `Adventure.LoadingThread`，检查游戏线程暂停期间 Slate 仍在绘制。

### 自定义菜单样式

在 UMG 设计器中保留以下同名控件及类型。菜单和通用控件蓝图可以分别关闭 **Adventure → Style → Use Template Layout**，保留设计器中的层级、间距、图刷与字号。默认开启时，插件会重排绑定控件并设置模板样式。额外添加的设计器内容请在关闭模板布局后使用。菜单按钮应关闭 Is Focusable，让玩家控制器处理键盘导航。

| 蓝图 | 控件名 | 类型 |
| --- | --- | --- |
| 菜单 | Poster（可选，仅静态背景使用） | Image |
| 菜单 | Shade、Home、Page、Banner | Border |
| 菜单 | Kicker、Title、Heading、Notes、Message | Text Block |
| 菜单 | Options、Rows | Vertical Box |
| 菜单 | QuickBar、Tabs、Footer | Horizontal Box |
| 菜单 | Scroll、Cards | Scroll Box、Uniform Grid Panel |
| 通用控件 | Select、Secondary | Button |
| 通用控件 | Label、Detail、SecondaryLabel | Text Block |
| 通用控件 | Preview、Volume | Image、Slider |

使用实时场景作背景时，移除菜单中的 `Poster`，在标题关卡中放置相机并将「Auto Activate for Player」设为「Player 0」。标题相机和剧情镜头共用玩家设置中的画面宽高比。示例项目将码头作为常驻子关卡加载，在 `Lvl_MainPage` 中调整 `Title_Pier` 即可改变开屏构图。

菜单的 `TitleOverride` 留空时取章节标题，`Subtitle` 设置副标题。模板布局下，`SaveColumns` 是列数上限，窗口变窄时自动减少列数，预览图保持 16∶9。设置行用 `Label` 和 `Detail` 分别显示名称和值。左侧亮条表示键盘焦点，下划线表示当前标签或启用状态。覆写 `FormatLabel` 可替换动态按钮文案，`OnScreenBuilt` 可按页面播放入场动画。按钮选中动画可覆写 `StyleSelection`，要沿用默认配色时调用父类实现。

从蓝图获取 `AdventureSaveSubsystem` 可调用 `NewGame`、`ContinueGame`、`GetSlots`、`SaveSlot`、`LoadSlot`、`DeleteSlot`、`Replay`、`Defaults`、`ApplySettings` 及 `ConfirmDisplay`。监听 `OnSaved` 获取保存结果。正常存档会等到视口绘制后再写入缩略图和记录。声音通道依次为 Master、Music、Voice、Effects、Ambience、Interface。将五个子通道的 Sound Class 挂在 Master 下。

## 自动化验证

在项目根目录运行以下命令。两次游戏测试需共用一个新的临时目录。测试会写入损坏的测试档来验证备份恢复，禁止使用玩家目录。

```powershell
$project = (Resolve-Path SenkaBanren.uproject).Path
$editor = Join-Path $env:UE_ROOT 'Engine/Binaries/Win64/UnrealEditor-Cmd.exe'
& $editor $project -RenderOffscreen -unattended '-ExecCmds=Automation RunTests Plugins.AdventureToolkit+Plugins.FullBodyRig; Quit' '-TestExit=Automation Test Queue Empty'
$dir = "Saved/Journey$([guid]::NewGuid().ToString('N'))"
$play = @($project,'-game','-RenderOffscreen','-windowed','-unattended',"-UserDir=$dir",'-TestExit=Automation Test Queue Empty')
& $editor @play '-ExecCmds=Automation RunTests Adventure.Journey; Quit'
if ($LASTEXITCODE -eq 0) {
    & $editor @play -ResumeJourney '-ExecCmds=Automation RunTests Adventure.Journey+Plugins.FullBodyRig.SkeletalMesh; Quit'
}
```

检查两次日志中的 Journey 成功记录，以及 Power 为 1、2 时的 MorningPier 周目 ID。构建、烘焙和 Win64 Shipping 验证见[项目说明](../../README.md#verification)。
