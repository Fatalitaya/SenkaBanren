# Adventure Toolkit

Adventure Toolkit 提供章节数据、播放组件、游戏流程和 UMG 控件的 C++ 模板。插件本身不包含游戏资产。项目负责界面布局、字体、颜色、按钮文案和动画。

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

只播放线性章节时可不设 `ChoiceWidgetClass`。组件默认保留最近 200 条记录，按时间顺序写入状态。内置面板按最新在前显示。提供历史入口及历史面板后，可绑定组件的 `OnHistoryRequested` 来接管展示。内置面板打开时会暂停阅读和镜头。

主面板的 `OnDialogueUpdated` 在自动刷新后触发，可用于启动动画或更新自定义控件。也可从蓝图调用 `Advance` 和 `Choose`，选项索引从 0 开始。

## 播放与迁移

- 升级旧项目时，请为所有调用 `ShowDialogue` 或 `ShowLine` 的组件指定具体控件类。原生 Slate 面板和样式字段已移除。缺少主面板或分支所需的选项类时，调用返回 false，并保留已有会话。
- `DialogueZOrder` 默认为 0。`bShowMouseCursorDuringDialogue` 默认关闭，组件不接管鼠标。启用后会在打开时显示鼠标，关闭时还原。输入模式由项目控制。
- `ShowLine` 可播放单条台词。`ShowDialogue` 默认从 `Entry` 开始，也可指定 `StartAt`。每个节点可指定 `Next` 或 `Choices`，两者均为空时推进即结束。使用镜头指令时传入对应的序列播放器，帧号使用序列的绝对显示帧。
- 自定义展示或编辑器预览可调用 `StartChapter`，通过 `OnBeatChanged` 和 `OnFinished` 接收事件。此路径无需控件和序列播放器，不执行镜头指令。
- 在编辑器的自动化测试中运行 `Plugins.AdventureToolkit`。其中 `DialogueAndSequence` 会启动一次 PIE 并创建临时控件蓝图，无需示例项目。

## 章节变量与路线

- 为长期使用的章节指定唯一且稳定的 `ChapterId`。旧资产留空时使用资产名。节点 ID 来自 `Beats` 的键，发布存档后请保持这些键稳定。
- 在 `InitialVariables` 声明整数变量和初始值。进入节点时应用该节点的 `Assignments`，选择分支时先应用选项的 `Assignments`，再进入目标节点。编辑器预览也执行这些规则。
- 线性节点可添加 `Branches`。按顺序取首个满足条件的目标，未命中时使用 `Next`。选项的 `Conditions` 必须全部满足才显示，至少保留一个无条件选项。`Choose` 使用过滤后的索引。支持等于、不等于、小于、大于等于四种比较。
- 用 `bCheckpoint` 标记检查点，用 `RouteTitle` 写路线标题。无出口的节点为结局。编辑器检查变量、条件、目标、缺少兜底选项和从入口无法到达的节点，允许有出口的合流及循环。
- 在项目里监听 `OnBeatChanged` 并保存关键节点的 `ExportState`。路线回放用 `RestoreNode` 传入当时的完整状态。它恢复变量、选择目标、对话历史、已显示字数、游玩时长、序列显示帧和播放状态，不再次应用节点赋值或广播进入事件。仅预览时控制器和序列播放器均可为空。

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
| `AdventureControlWidget` | 在设计器中编辑按钮样式、文字和预览图尺寸。焦点颜色由 `FocusedTextColor` 和 `FocusedButtonTint` 控制 |

在剧情关卡放置带有 `AdventurePlayerComponent` 的 Actor，并选好 `DialogueClass`。控制器在进入剧情关卡时自动开始新章节或恢复跨关卡存档。关卡蓝图无需再调用 `ShowDialogue`。新游戏才会播放 `OpeningSound`。存档使用 UE SaveGame 序列化并附加 CRC，手动档索引为 0～59。

### 同步加载界面

使用 `AdventureGameInstance` 的项目默认启用地图加载界面。在游戏实例蓝图的「Adventure → Loading」中可关闭 `Auto Loading Screen`，或修改 `Loading Text`。界面显示当前章节标题和循环动画。

- **自动切图**。从当前游戏实例的 `PreLoadMapWithContext` 开始，目标关卡完成首次视口绘制后结束。新游戏、继续、读档、回放、返回标题和蓝图 `Open Level` 都走这条路径。地图加载失败时释放自动加载状态。
- **手动控制**。蓝图从 `Get Game Instance` 转换到 `AdventureGameInstance`，在同步工作前调用 `BeginLoading`，完成、失败或取消时调用 `EndLoading`。重复开始只需结束一次。手动和自动状态相互独立，跨关卡保留手动状态时，应在新关卡或游戏实例中结束它。
- **事件**。`IsLoading` 查询两种状态的并集。`OnLoadingStarted` 在首次进入加载时触发，`OnLoadingFinished` 在两种状态都结束时触发。关闭自动切图界面仍可使用手动接口。

在独立游戏或打包版中，UE 的 MoviePlayer 使用独立 Slate 加载线程，在游戏窗口内播放动画，无需额外程序或视频。同步操作应紧接在 `BeginLoading` 之后。游戏恢复逐帧运行时，尚未结束的手动加载界面会转到普通视口，下一次切图会重新启用加载线程。

在编辑器内嵌 PIE 或单线程渲染模式下，UE 会禁用 MoviePlayer，普通 Slate 界面可能随游戏线程暂停。请用 Standalone Game 验证同步加载。渲染线程本身阻塞也会影响动画。可在 `-game` 模式运行自动化测试 `Adventure.LoadingThread`，检查游戏线程暂停期间 Slate 仍在绘制。

### 自定义菜单样式

在 UMG 设计器中保留以下同名控件及类型，布局、背景、字体、图刷和按钮状态均可在项目蓝图里修改。推荐复制已接入的控件蓝图后再编辑。为避免键盘焦点抢占输入，菜单按钮应关闭 Is Focusable。

| 蓝图 | 控件名 | 类型 |
| --- | --- | --- |
| 菜单 | Poster | Image |
| 菜单 | Shade、Home、Page、Banner | Border |
| 菜单 | Kicker、Title、Heading、Notes、Message | Text Block |
| 菜单 | Options、Rows | Vertical Box |
| 菜单 | QuickBar、Tabs、Footer | Horizontal Box |
| 菜单 | Scroll、Cards | Scroll Box、Uniform Grid Panel |
| 通用控件 | Select、Secondary | Button |
| 通用控件 | Label、Detail、SecondaryLabel | Text Block |
| 通用控件 | Preview、Volume | Image、Slider |

菜单的 `TitleOverride` 留空时取章节标题，`Subtitle` 设置副标题，`SaveColumns` 控制存档列数。卡片高度在 Cards 上设置，缩略图尺寸在 Preview 上设置。覆写 `FormatLabel` 可替换动态按钮文案，`OnScreenBuilt` 可按页面播放入场动画。按钮选中动画可覆写 `StyleSelection`，要沿用默认配色时调用父类实现。

从蓝图获取 `AdventureSaveSubsystem` 可调用 `NewGame`、`ContinueGame`、`GetSlots`、`SaveSlot`、`LoadSlot`、`DeleteSlot`、`Replay`、`Defaults`、`ApplySettings` 及 `ConfirmDisplay`。监听 `OnSaved` 获取异步保存结果。声音通道依次为 Master、Music、Voice、Effects、Ambience、Interface。将五个子通道的 Sound Class 挂在 Master 下。
