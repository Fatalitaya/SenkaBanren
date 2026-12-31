# Adventure Toolkit

Adventure Toolkit 为分支对话提供章节数据、播放组件和 UMG 控件基类。插件本身不包含游戏资产。项目负责界面布局、字体、颜色、按钮文案和动画。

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

只播放线性章节时可不设 `ChoiceWidgetClass`。只有同时提供历史入口和面板且 `HistoryLimit` 大于零时才启用历史记录。默认保留本次会话最近 60 条，最新台词排在前面。

主面板的 `OnDialogueUpdated` 在自动刷新后触发，可用于启动动画或更新自定义控件。也可从蓝图调用 `Advance` 和 `Choose`，选项索引从 0 开始。

## 播放与迁移

- 升级旧项目时，请为所有调用 `ShowDialogue` 或 `ShowLine` 的组件指定具体控件类。原生 Slate 面板和样式字段已移除。缺少主面板或分支所需的选项类时，调用返回 false，并保留已有会话。
- `DialogueZOrder` 默认为 0。`bShowMouseCursorDuringDialogue` 默认关闭，组件不接管鼠标。启用后会在打开时显示鼠标，关闭时还原。输入模式由项目控制。
- `ShowLine` 可播放单条台词。`ShowDialogue` 默认从 `Entry` 开始，也可指定 `StartAt`。每个节点可指定 `Next` 或 `Choices`，两者均为空时推进即结束。使用镜头指令时传入对应的序列播放器，帧号使用序列的绝对显示帧。
- 自定义展示或编辑器预览可调用 `StartChapter`，通过 `OnBeatChanged` 和 `OnFinished` 接收事件。此路径无需控件和序列播放器，不执行镜头指令。
- 在编辑器的自动化测试中运行 `Plugins.AdventureToolkit`。其中 `DialogueAndSequence` 会启动一次 PIE 并创建临时控件蓝图，无需示例项目。
