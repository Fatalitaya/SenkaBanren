# SenkaBanren

SenkaBanren is a text adventure told through cinematic 3D scenes.

## Getting started

Install Git LFS and clone the project with its plugins.

```sh
git lfs install
git clone --recurse-submodules https://github.com/Fatalitaya/SenkaBanren.git
cd SenkaBanren
git lfs pull
```

For an existing checkout, run `git submodule update --init --recursive` after pulling changes. The project pins [Tonemapper Switcher](https://github.com/Fatalitaya/TonemapperSwitcher) at `Plugins/TonemapperSwithcer`. Keep this spelling to match the Unreal plugin descriptor.

Associate `SenkaBanren.uproject` with your Unreal Engine 5.9 build, generate project files and build `SenkaBanrenEditor` for Win64 Development. Press Play on the startup map, `/Game/SenkaBanren/Level/Lvl_MainPage`, for the main menu. Playing `/Game/SenkaBanren/Demo/Lvl_LastLight` directly starts a new chapter. Both maps use `BP_SenkaGM`. All Blueprint defaults and references are included.

## Playing 最后一盏灯

Start a new game with **开始游戏**. The first advance reveals the rest of the line. The next advance moves on. Automatic reading and fast-forward stop at choices. Open **剧情路线** to revisit unlocked choices, checkpoints or endings. Replaying a node restores its story variables, history and camera. Global unlocks survive loads and replays.

| Action | Default keys |
| --- | --- |
| Advance | Left click, Space, Enter |
| Menu or back | Right click, Esc |
| History | Wheel up, Page Up |
| Auto read, hold to skip, toggle skip | A, Ctrl, Tab |
| Hide interface | H, middle click |
| Quick save, quick load | F5, F9 |
| Save, load, routes | S, L, M |
| Choose | 1–9 or Up / Down and Enter |
| Secondary menu action (mute, decrease or request deletion) | Space |
| Navigate, confirm | Arrows, Enter |
| Fullscreen | F11, Alt+Enter |

Use **系统设置** to adjust reading, graphics, volume or bindings. Click a value to cycle forward or use the minus button to cycle back. **应用** commits the draft and **取消** discards it. Window mode and resolution changes revert after 15 seconds without confirmation. Run standalone to use Esc and the fullscreen keys outside the editor's own shortcuts.

The first visit to the title map without a valid `Senka_Settings` profile opens **显示模式 → 画面宽高比 → 画面质量**. Choose borderless, windowed or exclusive fullscreen, pick **2.39:1** (default) or **2:1**, then select **高画质** for DX12 with hardware Lumen or **低画质** for DX11. Cancel a display preview to start over. Once confirmed, the choices persist. Change the renderer later under **系统设置 → 画面 → 渲染模式** on the title screen. Switching renderers requires a restart. Choose **立即重启** or **下次启动时生效**. In PIE, restart the standalone game to use the new renderer.

Windows starts on DX11 by default. UE reads `[D3DRHIPreference] PreferredRHI` in `GameUserSettings.ini` before device selection. The D3D12 profiles inherit `Windows_LumenRT`. If hardware ray tracing is unavailable, the game saves the DX11 preset and prompts for a restart if still running on DX12. To force a diagnostic launch, use `-dx11` or `-dx12 -DeviceProfile=Windows_LumenRT`.

`AdventureLocalPlayer` centers the 3D scene at the selected aspect ratio during setup, on the title screen and throughout the story. In a 1920×1080 viewport, **2.39:1** uses 1920×803 and **2:1** uses 1920×960. **系统设置 → 画面 → 画面宽高比 → 应用** updates the scene immediately, including during play. The window mode and resolution stay unchanged. First-run windowed mode uses 90% of each desktop dimension for either aspect ratio.

`Lvl_MainPage` loads `Lvl_LastLight` as an Always Loaded sublevel and renders the pier behind the menu. Edit the `Title_Pier` camera in the persistent level to adjust the opening shot independently of the story cameras. Keep **Auto Activate for Player** set to **Player 0**. Starting or continuing the story opens `Lvl_LastLight` as the main map and hands control to Sequencer.

The audio classes and mix live under `/Game/SenkaBanren/Audio`. The existing ferry horn uses SFX and serves as a test sound for all six channels.

## Editing the game in Blueprints

The runtime C++ templates live in [AdventureToolkit](Plugins/AdventureToolkit/README.md). The two target rules in `Source` use Unreal's built-in `UnrealGame` module and preserve the Windows packaging options. There is no project C++ module.

| Blueprint under `/Game/SenkaBanren` | Toolkit parent | What to edit |
| --- | --- | --- |
| `Blueprint/BP_SenkaGI` | `AdventureGameInstance` | Title and story maps, chapter, sequence, opening and preview audio, mix, sound classes and save names |
| `Blueprint/BP_SenkaGM` | `AdventureGameMode` | Player controller class |
| `Blueprint/BP_SenkaPlayerController` | `AdventurePlayerController` | Menu class and viewport Z order |
| `UI/WBP_Menu` | `AdventureMenuWidget` | Subtitle, title override, maximum save columns and widget classes |
| `UI/WBP_Control` | `AdventureControlWidget` | Button bindings, selection colors, preview and volume sliders |
| `UI/WBP_Dialogue` | `AdventureDialogueWidget` | Dialogue body, speaker, line, choice class and history panel |
| `UI/WBP_DialogueChoice` | `AdventureChoiceWidget` | Choice button and caption |
| `UI/WBP_DialogueHistory` | `AdventureHistoryWidget` | Transcript and return button |

All five UMG base classes are abstract. The game instantiates the project's Widget Blueprints. **Use Template Layout** arranges their named controls at runtime. Turn it off on the menu, control or dialogue blueprint to use its Designer layout. Keep the named bindings intact.

In `WBP_Menu`, the **Adventure → Style** defaults let you assign separate child widgets for quick actions, list rows and save cards. Empty overrides use `ControlClass`. Override `FormatLabel` for button copy or implement `OnScreenBuilt` for page transitions. In `WBP_Control`, use `FocusedTextColor` and `FocusedButtonTint` for keyboard selection. Override `StyleSelection` for custom animations.

## Story and saves

- [AdventureToolkit](Plugins/AdventureToolkit/README.md) handles chapter evaluation, reading, history and sequence state. Edit the demo in `DA_LastLight` and `LS_LastLight`. The placed `BP_LastLight` holds the configured dialogue component. The controller starts it once and plays the ferry call only on a new game.
- `UAdventureSaveSubsystem` owns the current chapter, cross-map resume state and Blueprint save/settings APIs. Manual slots use indices 0–59. Quick and automatic writes rotate over 3 and 10 slots. Auto saves occur on entry, before decisions, at checkpoints and on returning to the title. Continue selects the newest successful valid write.
- SaveGame files live under the active user directory in `Saved/SaveGames`. The game verifies a trailing CRC before loading the UE payload. `LastLight_Progress` and `Senka_Settings` are independent from story slots. Unreal stores display and scalability values in GameUserSettings.ini.

## Verification

Run `Plugins.AdventureToolkit` in Editor Automation, including `SettingsAndInput`. For the two-process gameplay test, use a fresh directory beginning with `Saved/Journey` for each pair. The second launch reads the first process's Echo save and tests both endings, route replay, persistent settings, input and video timeout. Use a rendered viewport for this test.

```powershell
$project = (Resolve-Path SenkaBanren.uproject).Path
$editor = Join-Path $env:UE_ROOT 'Engine/Binaries/Win64/UnrealEditor-Cmd.exe'
$testArgs = @($project, '-game', '-RenderOffscreen', '-windowed', '-unattended',
    "-UserDir=Saved/Journey$([guid]::NewGuid().ToString('N'))",
    '-ExecCmds=Automation RunTests Adventure.Journey; Quit', '-TestExit=Automation Test Queue Empty')
& $editor @testArgs
if ($LASTEXITCODE -eq 0) { & $editor @testArgs -ResumeJourney }
```

On a DXR-capable Windows machine, run `Adventure.Renderer` three times in the same fresh directory to check display rollback, DX11 → DX12 hardware Lumen → DX11, and deferred restarts. Let the saved preference select the RHI.

```powershell
$renderArgs = @($project, '-game', '-RenderOffscreen', '-windowed', '-unattended',
    "-UserDir=Saved/JourneyRenderer$([guid]::NewGuid().ToString('N'))",
    '-ExecCmds=Automation RunTests Adventure.Renderer; Quit', '-TestExit=Automation Test Queue Empty')
foreach ($pass in 1..3) {
    & $editor @renderArgs
    if ($LASTEXITCODE -ne 0) { break }
}
```

To build a Windows archive, set `UE_ROOT` to the directory containing Engine and run the following after building the editor.

```powershell
$project = (Resolve-Path SenkaBanren.uproject).Path
$archive = Join-Path (Get-Location) 'Saved/LastLightShipping'
& "$env:UE_ROOT/Engine/Build/BatchFiles/RunUAT.bat" BuildCookRun "-project=$project" -noP4 -unattended -platform=Win64 -clientconfig=Shipping -skipbuildeditor -build -cook -stage -pak -iostore -archive "-archivedirectory=$archive" '-unrealexe=UnrealEditor-Cmd.exe' -nodebuginfo -compressed -SkipCookingEditorContent
```
