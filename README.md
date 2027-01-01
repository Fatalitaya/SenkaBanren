# SenkaBanren

SenkaBanren is a two-chapter Chinese text adventure told through cinematic 3D scenes.

## Getting started

Install Git LFS and clone the project with its plugins.

```sh
git lfs install
git clone --recurse-submodules https://github.com/Fatalitaya/SenkaBanren.git
cd SenkaBanren
git lfs pull
```

For an existing checkout, run `git submodule update --init --recursive` after pulling changes. The project pins [Tonemapper Switcher](https://github.com/Fatalitaya/TonemapperSwitcher) at `Plugins/TonemapperSwithcer`. Keep this spelling to match the Unreal plugin descriptor.

Associate `SenkaBanren.uproject` with your Unreal Engine 5.9 build, generate project files and build `SenkaBanrenEditor` for Win64 Development. Press Play on the startup map, `/Game/SenkaBanren/Level/Lvl_MainPage`, for the main menu. Playing `/Game/SenkaBanren/Demo/Lvl_LastLight` directly starts a new chapter. All three maps use `BP_SenkaGM`. All Blueprint defaults and references are included.

## Playing 最后一盏灯 and 清晨码头

Start a new game with **开始游戏**. The first advance reveals the rest of the line. The next advance moves on. Automatic reading and fast-forward stop at choices. Open **剧情路线** to revisit unlocked choices, checkpoints or endings. Replaying a node restores its story variables, history and camera. Global unlocks survive loads and replays.

Read past **靠岸** or **换班** to reach **清晨码头**. The last battery determines whether Seven is under repair beside the moored ferry or still on duty. The two paths converge at the duty roster. Seven’s state changes the available responses. Read the final line to return to the title.

The route screen offers a chapter button once another chapter has been explored. When a node has several snapshots, select the run and visit before confirming. The current run comes first. Replay creates a temporary run with automatic and quick saves disabled. Returning to the title preserves Continue. Save to an **empty manual slot** to make the new path permanent. A failed save leaves the original Continue target intact.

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
| `Blueprint/BP_SenkaGI` | `AdventureGameInstance` | Campaign, title map, legacy chapter and sequence, opening and preview audio, mix, sound classes and save names |
| `Blueprint/BP_SenkaGM` | `AdventureGameMode` | Player controller class |
| `Blueprint/BP_SenkaPlayerController` | `AdventurePlayerController` | Menu class and viewport Z order |
| `UI/WBP_Menu` | `AdventureMenuWidget` | Subtitle, title override, maximum save columns and widget classes |
| `UI/WBP_Control` | `AdventureControlWidget` | Button bindings, selection colors, preview and volume sliders |
| `UI/WBP_Dialogue` | `AdventureDialogueWidget` | Dialogue body, speaker, line, choice class and history panel |
| `UI/WBP_DialogueChoice` | `AdventureChoiceWidget` | Choice button and caption |
| `UI/WBP_DialogueHistory` | `AdventureHistoryWidget` | Transcript and return button |

All five UMG base classes are abstract. The game instantiates the project's Widget Blueprints. **Use Template Layout** arranges their named controls at runtime. Turn it off on the menu, control or dialogue blueprint to use its Designer layout. Keep the named bindings intact.

In `WBP_Menu`, the **Adventure → Style** defaults let you assign separate child widgets for quick actions, list rows and save cards. Empty overrides use `ControlClass`. Override `FormatLabel` for button copy or implement `OnScreenBuilt` for page transitions. In `WBP_Control`, use `FocusedTextColor` and `FocusedButtonTint` for keyboard selection. Override `StyleSelection` for custom animations.

## Campaign assets

The project uses the Runtime and Editor modules in [AdventureToolkit](Plugins/AdventureToolkit/README.md). Open `BP_SenkaGI` and follow its Campaign reference to `/Game/SenkaBanren/Demo/DA_SenkaCampaign`. The ordered entries have stable chapter IDs and soft chapter references. Scene definitions specify the entry, cast, map and named shots.

| Chapter ID | Scene definition | Dialogue | Map | Sequence |
| --- | --- | --- | --- | --- |
| LastLight | CH00_LastLight | DA_LastLight | Lvl_LastLight | LS_LastLight |
| MorningPier | CH01_MorningPier | DA_MorningPier | Lvl_MorningPier | LS_MorningPier |

Edit lines in the chapter assets. Keep published chapter, node, character and choice IDs stable. Place an Adventure Scene Director in each persistent story map. Set its Definition and Dialogue Owner, bind Seven to `Manny_Seven` and configure world objects by key. The keeper is a first-person speaker defined by `DA_Keeper`. The title map's streamed director stays inactive. Edit the five morning camera cuts and the opening dolly in `LS_MorningPier`. Rebind cameras to the new world when duplicating a level. Include additional story maps in `Config/DefaultGame.ini` under MapsToCook.

## Saves and recovery

- A run tracks scoped variables, decision IDs and visit counts, character and world state, chapter trails and reading history. A snapshot adds the active shot, frame, playback intent, animation positions and visible text. `Power` persists across both chapters.
- The 60 manual slots, three rotating quick slots and ten automatic slots use UE SaveGame payloads with a trailing CRC. Continue picks the newest valid save. Damaged slots remain available for explicit deletion.
- Version 1 records from SenkaBanren and AdventureToolkit load into LastLight. Migration preserves the dialogue, frame and Power, fills new defaults, and maps unambiguous choice targets. History supports 0–500 lines. The two Echo fixtures under `Tests/Fixtures` come from earlier automated game runs.
- In the active user's `Saved/SaveGames`, `LastLight_Progress` stores chapter unlocks, `LastLight_Checkpoints` stores snapshots, and `Senka_Settings` stores preferences. Progress writes are coalesced and flushed on travel and exit. A damaged profile falls back to its `_Backup`. The damaged bytes are copied to a unique `_Corrupt_` file before replacement.

## Verification

Run from the project root with UE 5.9. The commands below build the editor and run both editor suites. Check the log for discovery and individual test results.

```powershell
$env:UE_ROOT = 'D:\UE\Source\UnrealEngine-5.9.0-release'
$project = (Resolve-Path SenkaBanren.uproject).Path
$editor = Join-Path $env:UE_ROOT 'Engine/Binaries/Win64/UnrealEditor-Cmd.exe'
& "$env:UE_ROOT/Engine/Build/BatchFiles/Build.bat" SenkaBanrenEditor Win64 Development "-Project=$project" -WaitMutex
& $editor $project -RenderOffscreen -unattended -NoP4 `
    '-ExecCmds=Automation RunTests Plugins.AdventureToolkit+Plugins.FullBodyRig; Quit' '-TestExit=Automation Test Queue Empty'
```

Use a **fresh** directory beginning with `Saved/Journey` for each rendered pair. The first pass stages damaged test data for backup recovery, imports both V1 formats and writes both routes. The second restores Echo, loads both morning snapshots, tests cross-map replay, and checks display rollback. Look for `Test Completed. Result={Success}` for Journey in both logs and the same run IDs for Power 1 and 2 across launches. The skeletal mesh test needs a game world.

```powershell
$project = (Resolve-Path SenkaBanren.uproject).Path
$editor = Join-Path $env:UE_ROOT 'Engine/Binaries/Win64/UnrealEditor-Cmd.exe'
$testArgs = @($project, '-game', '-RenderOffscreen', '-windowed', '-unattended',
    "-UserDir=Saved/Journey$([guid]::NewGuid().ToString('N'))",
    '-ExecCmds=Automation RunTests Adventure.Journey; Quit', '-TestExit=Automation Test Queue Empty')
& $editor @testArgs
if ($LASTEXITCODE -eq 0) { & $editor @testArgs -ResumeJourney }
& $editor $project -game -RenderOffscreen -unattended "-UserDir=Saved/JourneyRig$([guid]::NewGuid().ToString('N'))" `
    '-ExecCmds=Automation RunTests Plugins.FullBodyRig.SkeletalMesh; Quit' '-TestExit=Automation Test Queue Empty'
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
$archive = Join-Path (Get-Location) 'Saved/SenkaCampaignShipping'
& "$env:UE_ROOT/Engine/Build/BatchFiles/RunUAT.bat" BuildCookRun "-project=$project" -noP4 -unattended -platform=Win64 -clientconfig=Shipping -skipbuildeditor -build -cook -stage -pak -iostore -archive "-archivedirectory=$archive" '-unrealexe=UnrealEditor-Cmd.exe' -nodebuginfo -compressed -SkipCookingEditorContent
```


Launch `Saved/SenkaCampaignShipping/Windows/SenkaBanren.exe` with a fresh `-UserDir` and complete setup. Start a game and read through either result. Verify the dawn camera, the ferry and Seven, then quick-save and restart. To repeat the packaged resume check using the rendered pair, copy the test preferences and one manual slot at a time into a fresh profile. Slots 01, 03 and 04 hold Echo and the two morning branches.
