#requires -Version 5.1
<#
.SYNOPSIS
  Repeat FullBodyRig QA on an existing project. Check (default) is read-only.
.DESCRIPTION
  Selected stages run serially in dependency order. Use a fresh Label for a
  new run, or resume the same Label with stages that have not run. See README.md.
#>
[CmdletBinding()]
param(
    [ValidateSet('Check','Build','Tests','Workflow','Preview','Reference','Sample','Repeat',
                 'Views','Measure','Playback','Package','Win64','All')]
    [string[]] $Stage = @('Check'),
    [ValidatePattern('^[A-Za-z][A-Za-z0-9_-]{0,31}$')]
    [string] $Label = ('QA' + (Get-Date -Format 'yyyyMMdd_HHmmss')),
    [string] $EngineRoot, [string] $Blender, [string] $Python,
    [string] $SkillRoot, [string] $V028Blend, [string] $Session28,
    [ValidateSet('dx11','dx12')] [string] $Rhi = 'dx11',
    [ValidateRange(120,10000)] [int] $Frames = 360,
    [ValidateRange(128,1024)] [int] $TileSize = 320
)
Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
$pipeline = @('Build','Tests','Workflow','Preview','Reference','Sample','Repeat','Views',
              'Measure','Playback','Package','Win64')
$steps = @($pipeline | Where-Object { 'All' -in $Stage -or $_ -in $Stage })
$tools = Split-Path -Parent $PSScriptRoot
$plugin = Split-Path -Parent $tools
$root = [IO.Path]::GetFullPath("$plugin\..\..")
$project = "$root\SenkaBanren.uproject"
$demo = "$root\Content\SenkaBanren\Demo"
$lab = '/Game/SenkaBanren/Demo/Lvl_PoseLab'
$qa = "$root\Saved\PoseLab"
$run = "$qa\Runs\$Label"
$reference = "$run\Reference"
$samples = "$qa\Samples\$Label"
$archive = "$qa\Win64\$Label"
$packageExe = "$archive\Windows\SenkaBanren\Binaries\Win64\SenkaBanren.exe"
$subjects = @('Sphene','Yshtola')
$clips = @('Capoeira','TwoHandedSwordDeath')
$common = @($lab,'-RenderOffscreen',"-$Rhi",'-windowed','-ResX=1920','-ResY=1080',
            '-NoSplash','-unattended','-nosound','-NoP4')
$editorArgs = $common + @('-NoLoadLayout','-NoAssetEditorRestore')
$gameArgs = $common + @('-game','-NoVSync')

function Assert-LabFile([string] $Path) {
    if (!$Path -or !(Test-Path -LiteralPath $Path -PathType Leaf) -or !(Get-Item -LiteralPath $Path).Length) {
        throw "Missing or empty file: $Path"
    }
    if ($Path -match '\.(umap|uasset|blend)$' -and (Get-Item -LiteralPath $Path).Length -lt 1024) {
        if ((Get-Content -LiteralPath $Path -Encoding ASCII -TotalCount 1) -like 'version https://git-lfs*') {
            throw "Materialize this Git LFS object before running QA: $Path"
        }
    }
}

function Assert-LabNew([string] $Path) {
    if (Test-Path -LiteralPath $Path) { throw "Output exists. Choose a fresh -Label. $Path" }
}

function Resolve-LabInput([string] $Name, [string] $Path) {
    if (!$Path) { throw "This stage needs -$Name. See Tools/QA/README.md." }
    return (Resolve-Path -LiteralPath $Path).ProviderPath
}

# Check local assets without invoking UE, Blender, Git, or an installer.
Assert-LabFile $project
$descriptor = Get-Content -LiteralPath $project -Raw -Encoding UTF8 | ConvertFrom-Json
if (!($descriptor.Plugins | Where-Object { $_.Name -eq 'FullBodyRig' -and $_.Enabled })) {
    throw 'FullBodyRig is not enabled in this project.'
}
if (!(Select-String -LiteralPath "$root\Config\DefaultGame.ini" -SimpleMatch "+MapsToCook=(FilePath=""$lab"")")) {
    throw "Missing MapsToCook entry for $lab"
}
Assert-LabFile "$plugin\FullBodyRig.uplugin"
Assert-LabFile "$demo\Lvl_PoseLab.umap"
Assert-LabFile "$demo\Lvl_RigShowcase.umap"
Assert-LabFile "$demo\Rig\Stage\LS_PoseLab.uasset"
foreach ($asset in 'Amber','Cyan','Backdrop','Floor') { Assert-LabFile "$demo\Rig\Stage\M_Stage_$asset.uasset" }
foreach ($asset in 'SK_Mixamo','SK_Mixamo_Skeleton','A_Capoeira','A_TwoHandedSwordDeath') {
    Assert-LabFile "$demo\Rig\Source\$asset.uasset"
}
Assert-LabFile "$tools\pose_lab_viewport.py"
foreach ($subject in $subjects) {
    foreach ($asset in @("SK_$subject","SK_$($subject)_Skeleton","RP_$subject","ABP_$($subject)_Physics",
                          "A_$($subject)_Capoeira","A_$($subject)_TwoHandedSwordDeath")) {
        Assert-LabFile "$demo\Rig\$subject\$asset.uasset"
    }
    foreach ($pose in 'Reach','Fist') { Assert-LabFile "$demo\Rig\Poses\Pose_$($subject)_$pose.uasset" }
    foreach ($file in @('rig') + $clips) { Assert-LabFile "$tools\Blender\Fixtures\$($subject)_$file.blend" }
}
$materials = @(Get-ChildItem -LiteralPath "$root\Content\Meddle" -File -Recurse -Filter '*.uasset')
if (!$materials.Count) { throw 'Missing Meddle materials.' }
foreach ($file in $materials) { Assert-LabFile $file.FullName }
foreach ($file in 'views','measure','samples','sections','intersections') { Assert-LabFile "$PSScriptRoot\$file.py" }
foreach ($file in 'inspect_rigs','extract_reference') { Assert-LabFile "$tools\Blender\$file.py" }

$needsEditor = @($steps | Where-Object { $_ -in @('Tests','Workflow','Preview','Sample','Repeat','Playback','Package') })
if ($EngineRoot -or $needsEditor.Count -or 'Build' -in $steps) {
    $engine = Resolve-LabInput 'EngineRoot' $EngineRoot
    if (Test-Path -LiteralPath "$engine\Engine\Build\Build.version") { $engine = "$engine\Engine" }
    $version = Get-Content -LiteralPath "$engine\Build\Build.version" -Raw | ConvertFrom-Json
    if ($version.MajorVersion -ne 5 -or $version.MinorVersion -ne 9) { throw 'Expected UE 5.9.' }
    $editor = "$engine\Binaries\Win64\UnrealEditor-Cmd.exe"
    Assert-LabFile $editor
    Assert-LabFile "$engine\Build\BatchFiles\Build.bat"
    Assert-LabFile "$engine\Build\BatchFiles\RunUAT.bat"
    if ($needsEditor.Count -and 'Build' -notin $steps) {
        foreach ($module in 'FullBodyRig','FullBodyRigGraph','FullBodyRigEditor') {
            Assert-LabFile "$plugin\Binaries\Win64\UnrealEditor-$module.dll"
        }
    }
}
$analysis = 'Reference' -in $steps -or 'Measure' -in $steps
if ($Blender -or $analysis -or 'Views' -in $steps) {
    $Blender = Resolve-LabInput 'Blender' $Blender
    Assert-LabFile $Blender
    if (!$Python -and $analysis) { $Python = "$(Split-Path -Parent $Blender)\5.3\python\bin\python.exe" }
}
if ($Python -or $analysis) {
    $Python = Resolve-LabInput 'Python' $Python
    Assert-LabFile $Python
}
$hasRef = 'Reference' -in $steps -or (Test-Path -LiteralPath "$reference\v028.npz")
if ($SkillRoot -or 'Reference' -in $steps -or 'Views' -in $steps -or ('Measure' -in $steps -and $hasRef)) {
    $SkillRoot = Resolve-LabInput 'SkillRoot' $SkillRoot
    foreach ($name in 'bl_check','bl_scan','kb','audit') { Assert-LabFile "$SkillRoot\scripts\$name.py" }
}
if ($V028Blend -or $Session28 -or 'Reference' -in $steps) {
    $V028Blend = Resolve-LabInput 'V028Blend' $V028Blend
    $Session28 = Resolve-LabInput 'Session28' $Session28
    Assert-LabFile $V028Blend
    Assert-LabFile $Session28
    Assert-LabFile "$(Split-Path -Parent $Session28)\hero_body28.zip"
}
if ('Sample' -notin $steps -and ('Repeat' -in $steps -or 'Views' -in $steps -or 'Measure' -in $steps)) {
    foreach ($subject in $subjects) { Assert-LabFile "$samples\$subject\frames.csv" }
}
if ('Win64' -in $steps -and 'Package' -notin $steps) { Assert-LabFile $packageExe }
foreach ($step in $steps) { Assert-LabNew "$run\Logs\$step" }
if ('Sample' -in $steps) { Assert-LabNew $samples }
if ('Repeat' -in $steps) { Assert-LabNew "$samples-Repeat" }
if ('Package' -in $steps) { Assert-LabNew $archive }
if ('Preview' -in $steps) {
    foreach ($id in $subjects) {
        Assert-LabNew "$qa\Preview\$($Label)_$($id)_Fast.csv"
        Assert-LabNew "$qa\Preview\$($Label)_$($id)_Full.csv"
    }
}
Write-Host "Checked FullBodyRig inputs ($($materials.Count) Meddle assets)."
if (!$steps.Count) { return }

function Invoke-LabProcess([string] $Name, [string] $Program, [string[]] $Arguments) {
    $output = "$logDir\$Name.stdout"
    Write-Host "  $Name"
    if ($Program.EndsWith('.bat')) {
        # Use native PowerShell argument handling for Epic's batch files.
        $ErrorActionPreference = 'Continue'
        & $Program @Arguments *> $output
        $code = $LASTEXITCODE
        $ErrorActionPreference = 'Stop'
    } else {
        # Start-Process joins arguments with spaces. Quote each value individually,
        # preserving UE's -key="value with spaces" syntax on Windows PowerShell 5.1.
        $quoted = foreach ($arg in $Arguments) {
            if ($arg.Contains('"')) { throw "Unexpected double quote in argument: $arg" }
            if ($arg -notmatch '\s') { $arg }
            elseif ($arg -match '^(-\w+=)(.*)$') { $Matches[1] + '"' + $Matches[2] + '"' }
            else { '"' + $arg + '"' }
        }
        $process = Start-Process -FilePath $Program -ArgumentList ($quoted -join ' ') -PassThru -Wait -WindowStyle Hidden -RedirectStandardOutput $output -RedirectStandardError "$logDir\$Name.stderr"
        $code = $process.ExitCode
    }
    if ($code -ne 0) { throw "$Name failed with exit code $code. See $logDir" }
}

function Read-LabLog([string] $Path, [string[]] $Required) {
    Assert-LabFile $Path
    $log = Get-Content -LiteralPath $Path -Raw -Encoding UTF8
    if ($log -match 'Fatal error|Assertion failed|Ensure condition failed|LogPython: Error:|LogAutomationController: Error:|Test Completed\. Result=\{Fail') {
        throw "UE reported errors. See $Path"
    }
    foreach ($marker in $Required) {
        if (!$log.Contains($marker)) { throw "Missing '$marker' in $Path" }
    }
    $log -split '\r?\n' | Where-Object { $_ -match 'PoseLab (result|preview|PIE|reopen|match|[SY]\w+ \d+ samples)' } |
        ForEach-Object { Write-Host $_ }
}

function Invoke-LabTest([string] $Name, [string] $Filter, [string[]] $Expected,
                        [string[]] $Options, [string[]] $Markers, [switch] $Game) {
    $path = "$logDir\$Name.log"
    $flags = if ($Game) { $gameArgs } else { $editorArgs }
    $params = @($project) + $flags + $Options + @("-abslog=$path",
        "-ExecCmds=Automation RunTests Plugins.FullBodyRig$Filter; Quit",'-TestExit=Automation Test Queue Empty')
    Invoke-LabProcess $Name $editor $params
    # The three Editor tests are opt-in. Their success lines alone can mean a no-op.
    foreach ($test in $Expected) {
        $Markers += "Test Completed. Result={Success} Name={$test} Path={Plugins.FullBodyRig"
    }
    Read-LabLog $path $Markers
}

function Invoke-LabBlender([string] $Name, [string] $Script, [string[]] $Options, [string[]] $Open = @()) {
    $params = @('-b','--factory-startup','-t','4','-Y','--python-exit-code','3') + $Open + @('-P',$Script,'--') + $Options
    Invoke-LabProcess $Name $Blender $params
    if (Select-String -LiteralPath "$logDir\$Name.stdout","$logDir\$Name.stderr" -SimpleMatch 'Traceback (most recent call last)') {
        throw "Blender Python exception in $Name. See $logDir"
    }
}

function Invoke-LabReference {
    $params = @("$tools\Blender\inspect_rigs.py",'--blender',$Blender,'--skill',$SkillRoot,
        '--v028',$V028Blend,'--session',$Session28,'--shots','--out',$reference)
    Invoke-LabProcess 'Inspect' $Python $params
    foreach ($id in $subjects + @('v028')) {
        $open = if ($id -eq 'v028') { @($V028Blend,'-P',$Session28) } else { "$tools\Blender\Fixtures\$($id)_rig.blend" }
        $npz = "$reference\$id.npz"
        Invoke-LabBlender $id "$tools\Blender\extract_reference.py" @('--skill',$SkillRoot,'--out',$npz) $open
        Assert-LabFile $npz
    }
}

function Invoke-LabViews {
    $pages = @('overview','shoulder','cross','hip','fold','fingers','ends','steps','poles','twist','waist')
    $detail = @('shoulder','hip','fold','fingers','ends')
    $actions = [ordered]@{
        dance = @('Capoeira:0','Capoeira:36','Capoeira:82','Capoeira:142','Capoeira:164')
        fall = @('TwoHandedSwordDeath:0','TwoHandedSwordDeath:68','TwoHandedSwordDeath:84','TwoHandedSwordDeath:94','TwoHandedSwordDeath:110')
        grasp = @('grasp_l:0:full:hand_l:42','grasp_l:18:full:hand_l:42','grasp_l:24:full:hand_l:42',
                  'grasp_l:48:full:hand_l:42','grasp_r:24:full:hand_r:42')
        layers = @('knee_l:30:raw','knee_l:30:helpers','knee_l:30:base','knee_l:30:live','knee_l:30:fast','knee_l:30:full')
    }
    foreach ($id in $subjects) {
        $params = @('--skill',$SkillRoot,'--data',"$samples\$id",'--out',"$run\Views",'--size',$TileSize)
        Invoke-LabBlender $id "$PSScriptRoot\views.py" ($params + '--page' + $pages)
        Invoke-LabBlender "$id-detail" "$PSScriptRoot\views.py" ($params + @('--mode','detail','--page') + $detail)
        foreach ($joint in 'elbow','knee') {
            $size = if ($joint -eq 'elbow') { 38 } else { 49 }
            $bones = if ($joint -eq 'elbow') { '(upperarm|lowerarm|elbow|sode|shoulder|hiji).*_l$' }
                     else { '(thigh|calf|knee|boot|foot|hiza).*_l$' }
            $rows = foreach ($angle in 90,110,130,150,160) { "$($joint)_l:$($angle/5):full:all:$size" }
            Invoke-LabBlender "$id-$joint" "$PSScriptRoot\views.py" ($params + @('--fold','--only',$bones,'--page',$joint,'--rows') + $rows)
        }
        foreach ($page in $actions.Keys) {
            Invoke-LabBlender "$id-$page" "$PSScriptRoot\views.py" ($params + @('--page',$page,'--rows') + $actions[$page])
        }
        foreach ($page in $pages + @($actions.Keys) + @('elbow','knee')) { Assert-LabFile "$run\Views\$($id)_$($page)_clay.png" }
        foreach ($page in $detail) { Assert-LabFile "$run\Views\$($id)_$($page)_detail.png" }
    }
}

function Assert-LabRepeat([string] $First, [string] $Second) {
    foreach ($file in 'skeleton.csv','skin.csv','triangles.u32') {
        if ((Get-FileHash -LiteralPath "$First\$file").Hash -ne (Get-FileHash -LiteralPath "$Second\$file").Hash) {
            throw "Different $file in $First and $Second."
        }
    }
    # Compare ordered frame keys, including repeated seeks. Timings vary per process.
    $a = @(Import-Csv -LiteralPath "$First\frames.csv")
    $b = @(Import-Csv -LiteralPath "$Second\frames.csv")
    if (!$a.Count -or $a.Count -ne $b.Count) { throw "Different or empty frame counts in $First and $Second." }
    for ($i = 0; $i -lt $a.Count; ++$i) {
        foreach ($key in 'id','case','sample','layer','time_s') {
            if ($a[$i].$key -cne $b[$i].$key) { throw "Frame $i differs in $key between $First and $Second." }
        }
    }
}

function Invoke-LabMeasure {
    $out = "$run\Measures"
    $repeat = 'Repeat' -in $steps -or (Test-Path -LiteralPath "$samples-Repeat")
    if ($repeat) {
        foreach ($id in $subjects) { Assert-LabRepeat "$samples\$id" "$samples-Repeat\$id" }
    } else {
        Write-Warning 'Single sample set. Run Sample,Repeat,Measure with a new label for cross-process checks.'
    }
    $params = @('--samples',$samples,'--out',$out)
    Invoke-LabBlender 'Intersections' "$PSScriptRoot\intersections.py" $params
    Invoke-LabBlender 'Crossings' "$PSScriptRoot\intersections.py" ($params + @('--strict','--layers','live','full','play60'))
    if ($hasRef) {
        $params += @('--reference',$reference)
        Invoke-LabBlender 'Sections' "$PSScriptRoot\sections.py" ($params + @('--skill',$SkillRoot))
        foreach ($part in 'knee','elbow') { Assert-LabFile "$out\$part.png" }
    }
    if ($repeat) { $params += @('--repeat',"$samples-Repeat") }
    Invoke-LabProcess 'Measure' $Python (@("$PSScriptRoot\measure.py") + $params)
    foreach ($id in $subjects) {
        Assert-LabFile "$out\$($id)_hits.csv"
        Assert-LabFile "$out\$($id)_crossings.csv"
        Assert-LabFile "$out\$id\motion.csv"
        $metrics = Get-Content -LiteralPath "$out\$id\metrics.json" -Raw -Encoding UTF8 | ConvertFrom-Json
        if ($metrics.contact.release.peak_mm -ne 0) { throw "$id has residual pressure after release. See $out" }
        if ($repeat) {
            $framesCsv = Import-Csv -LiteralPath "$samples\$id\frames.csv"
            foreach ($layer in 'raw','live','full') {
                $expected = @($framesCsv | Where-Object { $_.layer -eq $layer }).Count
                $result = $metrics.repeat.$layer
                if (!$expected -or $result.matches -ne $expected -or $result.peak_mm -gt .01 -or
                    $result.bone_mm -gt .01 -or $result.bone_deg -gt .01) {
                    throw "Repeat mismatch for $id $layer. See $out\$id\metrics.json"
                }
            }
        }
    }
}

function Invoke-LabPlayback([string] $Case, [int] $Actors, [string] $Mode, [int] $Count,
                            [int] $Rate = 0, [string] $Motion = '', [switch] $Yshtola) {
    $name = "$Label-$step-$Case"
    $path = "$logDir\$name.log"
    if ($step -eq 'Win64') {
        $program = $packageExe
        $params = $gameArgs.Clone()
        $captures = "$archive\Windows\SenkaBanren\Saved\PoseLab\Playback"
    } else {
        $program = $editor
        $params = @($project) + $gameArgs
        $captures = "$qa\Playback"
    }
    $params += @("-PoseLabRun=$name","-PoseLabActors=$Actors","-PoseLabMode=$Mode",
                 "-PoseLabFrames=$Count","-abslog=$path")
    if ($Rate) { $params += @("-PoseLabRate=$Rate",'-PoseLabShots') }
    if ($Motion) { $params += "-PoseLabMotion=$Motion" }
    if ($Yshtola) { $params += '-PoseLabYshtola' }
    Invoke-LabProcess $Case $program $params
    Read-LabLog $path @("PoseLab result $name 1920x1080 n=$Count actors=$Actors mode=$Mode fixed=$Rate",
                        "PoseLab check $name PASS")
    Assert-LabFile "$captures\$name.csv"
    if ($Rate) { foreach ($view in 0..5) { Assert-LabFile "$captures\$($name)_view$view.png" } }
}

$previous = @{}
foreach ($key in 'PYTHONUTF8','PYTHONDONTWRITEBYTECODE','LOCALAPPDATA') {
    $previous[$key] = [Environment]::GetEnvironmentVariable($key)
}
Push-Location -LiteralPath $root
try {
    Write-Host "Label $Label. Evidence: $run"
    foreach ($step in $steps) {
        Write-Host "[$step]"
        $logDir = "$run\Logs\$step"
        [void][IO.Directory]::CreateDirectory($logDir)
        if ($step -in 'Reference','Views','Measure') {
            $env:PYTHONUTF8 = '1'
            $env:PYTHONDONTWRITEBYTECODE = '1'
            $env:LOCALAPPDATA = "$run\BlenderCache"
            [void][IO.Directory]::CreateDirectory($env:LOCALAPPDATA)
        }
        switch ($step) {
            Build {
                Invoke-LabProcess 'Build' "$engine\Build\BatchFiles\Build.bat" @(
                    'SenkaBanrenEditor','Win64','Development',"-Project=$project",'-WaitMutex','-NoHotReloadFromIDE')
            }
            Tests {
                Invoke-LabTest 'Editor' '' @('Reach','Match','Platform','Transfer','SelfContact','Surface','Swing') @() @(
                    'PoseLab match Sphene','PoseLab match Yshtola')
                Invoke-LabTest 'Client' '.SkeletalMesh' @('SkeletalMesh') @() @() -Game
            }
            Workflow {
                $viewLog = "$logDir\Viewport.log"
                Invoke-LabProcess 'Viewport' $editor (@($project) + $editorArgs + @(
                    "-ExecutePythonScript=$tools\pose_lab_viewport.py","-abslog=$viewLog"))
                Read-LabLog $viewLog @('PoseLab viewport')
                Invoke-LabTest 'Write' '.Editor.Workflow' @('Workflow') @('-FullBodyWorkflow=Write') @('PoseLab source',' keyed ')
                Copy-Item -LiteralPath "$qa\Workflow\last.txt" -Destination "$logDir\manifest.txt"
                Invoke-LabTest 'Read' '.Editor.Workflow' @('Workflow') @('-FullBodyWorkflow=Read') @('PoseLab reopen hand')
                if ((Get-FileHash -LiteralPath "$qa\Workflow\last.txt").Hash -ne (Get-FileHash -LiteralPath "$logDir\manifest.txt").Hash) {
                    throw 'Workflow manifest changed between editor sessions.'
                }
            }
            Preview {
                $markers = @('PoseLab PIE actor 0','PoseLab PIE actor 1')
                foreach ($id in $subjects) {
                    $markers += "PoseLab step $id"
                    foreach ($mode in 'Fast','Full') { $markers += "PoseLab preview $($Label)_$($id)_$mode 1920x1080" }
                }
                Invoke-LabTest 'Preview' '.Editor.Viewport' @('Viewport') @('-NoVSync',"-FullBodyPreview=$Label") $markers
            }
            Reference { Invoke-LabReference }
            { $_ -in 'Sample','Repeat' } {
                $id = if ($step -eq 'Sample') { $Label } else { "$Label-Repeat" }
                Invoke-LabTest $step '.Editor.Samples' @('Samples') @("-FullBodySamples=$id") @(
                    'PoseLab Sphene ', 'PoseLab Yshtola ', 'samples, step ')
                foreach ($subject in $subjects) {
                    foreach ($file in 'frames.csv','skin.csv','skeleton.csv','triangles.u32','vertices.f32','bones.f32') {
                        Assert-LabFile "$qa\Samples\$id\$subject\$file"
                    }
                }
            }
            Views { Invoke-LabViews }
            Measure { Invoke-LabMeasure }
            Package {
                Invoke-LabProcess 'Cook' "$engine\Build\BatchFiles\RunUAT.bat" @(
                    'BuildCookRun',"-project=$project",'-noP4','-unattended','-platform=Win64',
                    '-clientconfig=Development','-skipbuildeditor','-build','-cook','-stage',
                    '-pak','-iostore','-archive',"-archivedirectory=$archive",'-unrealexe=UnrealEditor-Cmd.exe',
                    '-nodebuginfo','-compressed','-SkipCookingEditorContent')
                Assert-LabFile $packageExe
            }
            { $_ -in 'Playback','Win64' } {
                foreach ($rate in 24,60) { Invoke-LabPlayback "Seq$rate" 2 'Full' ($rate*8) $rate }
                if ($step -eq 'Win64') {
                    foreach ($clip in $clips) {
                        foreach ($mode in 'Off','Fast','Full') {
                            Invoke-LabPlayback "$clip-Four-$mode" 4 $mode $Frames -Motion $clip
                            if ($mode -eq 'Off') { continue }
                            Invoke-LabPlayback "$clip-Sphene-$mode" 1 $mode $Frames -Motion $clip
                            Invoke-LabPlayback "$clip-Yshtola-$mode" 1 $mode $Frames -Motion $clip -Yshtola
                        }
                    }
                }
            }
        }
        foreach ($key in $previous.Keys) { [Environment]::SetEnvironmentVariable($key,$previous[$key]) }
    }
    Write-Host "Finished $($steps -join ', '). Review visual sheets and measurement tables independently."
} finally {
    foreach ($key in $previous.Keys) { [Environment]::SetEnvironmentVariable($key,$previous[$key]) }
    Pop-Location
}
