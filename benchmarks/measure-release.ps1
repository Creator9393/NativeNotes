param(
    [string]$NativeNotesExe = (Join-Path (Split-Path -Parent $PSScriptRoot) 'outputs\NativeNotes-dev\NativeNotes.exe'),
    [ValidateRange(3,12)][int]$Runs = 5,
    [string]$OutputJson = (Join-Path (Split-Path -Parent $PSScriptRoot) '.build\release-benchmark.json')
)

# Isolated release benchmark. No input events, window interrogation, screen
# capture, user settings import, machine-cache flush, or existing-process kill.
$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest
$NativeNotesExe = (Resolve-Path -LiteralPath $NativeNotesExe).Path
$sourceDir = Split-Path -Parent $NativeNotesExe
$payload = @('NativeNotes.exe','Scintilla.dll','lexilla.dll')
foreach ($name in $payload) {
    if (!(Test-Path -LiteralPath (Join-Path $sourceDir $name) -PathType Leaf)) {
        throw "Missing benchmark payload: $name"
    }
}
if (Get-Process NativeNotes -ErrorAction SilentlyContinue) {
    throw 'Close any running NativeNotes instance before starting this isolated benchmark.'
}

function Write-Note([string]$Path,[int]$Length) {
    $line = [Text.Encoding]::ASCII.GetBytes("Synthetic release benchmark: a simple line of text for NativeNotes. 0123456789`r`n")
    $bytes = [byte[]]::new($Length)
    for ($offset = 0; $offset -lt $Length; $offset += $line.Length) {
        [Array]::Copy($line,0,$bytes,$offset,[Math]::Min($line.Length,$Length-$offset))
    }
    [IO.File]::WriteAllBytes($Path,$bytes)
}

function Wait-Recent([Diagnostics.Process]$Process,[Diagnostics.Stopwatch]$Clock,[string]$Recent,[string]$Document) {
    # loadFile() calls rememberRecent()/persistRecent() after newDocument()
    # and updateStatus(). Observe that flushed path rather than equating first
    # input-idle or the delayed recovery snapshot with document completion.
    while ($Clock.ElapsedMilliseconds -lt 12000 -and !$Process.HasExited) {
        try {
            if ([IO.File]::Exists($Recent) -and
                ([IO.File]::ReadAllLines($Recent) -contains $Document)) {
                return [Math]::Round($Clock.Elapsed.TotalMilliseconds,1)
            }
        } catch [IO.IOException] {}
        Start-Sleep -Milliseconds 5
    }
    throw "Portable recent-file readback did not confirm document loading: $Document"
}

function Wait-Session([Diagnostics.Process]$Process,[Diagnostics.Stopwatch]$Clock,[string]$Session,[string]$Document) {
    $needle = if ($Document) { [BitConverter]::ToString([Text.Encoding]::Unicode.GetBytes($Document)) } else { '' }
    while ($Clock.ElapsedMilliseconds -lt 12000 -and !$Process.HasExited) {
        try {
            if ([IO.File]::Exists($Session)) {
                $value = [IO.File]::ReadAllBytes($Session)
                if ($value.Length -ge 12 -and [Text.Encoding]::ASCII.GetString($value,0,4) -in @('NNS5','NNS6')) {
                    if (!$needle -or [BitConverter]::ToString($value).Contains($needle)) {
                        return [Math]::Round($Clock.Elapsed.TotalMilliseconds,1)
                    }
                }
            }
        } catch [IO.IOException] {
            # The app atomically publishes its session; retry until readable.
        }
        Start-Sleep -Milliseconds 15
    }
    throw "Portable session did not confirm the opened document: $Document"
}

function Median([double[]]$Values) {
    $ordered = @($Values | Sort-Object)
    $middle = [int][Math]::Floor($ordered.Count/2)
    if ($ordered.Count % 2) { return [Math]::Round($ordered[$middle],2) }
    return [Math]::Round(($ordered[$middle-1]+$ordered[$middle])/2,2)
}

$temp = [IO.Path]::GetFullPath([IO.Path]::GetTempPath()).TrimEnd([IO.Path]::DirectorySeparatorChar)
$ownedName = 'NativeNotes-release-bench-' + [Guid]::NewGuid().ToString('N')
$fixture = Join-Path $temp $ownedName
New-Item -ItemType Directory -Path $fixture | Out-Null
$samples = [Collections.Generic.List[object]]::new()
try {
    # Keep one immutable source snapshot, even when a new build is prepared
    # concurrently. Each launch uses its own copy and empty portable session.
    $snapshot = Join-Path $fixture 'snapshot'
    New-Item -ItemType Directory -Path $snapshot | Out-Null
    foreach ($name in $payload) {
        Copy-Item -LiteralPath (Join-Path $sourceDir $name) -Destination (Join-Path $snapshot $name)
    }
    $snapshotExe = Join-Path $snapshot 'NativeNotes.exe'
    $version = (Get-Item -LiteralPath $snapshotExe).VersionInfo.FileVersion
    $sha = (Get-FileHash -LiteralPath $snapshotExe -Algorithm SHA256).Hash
    $small = Join-Path $fixture 'small-note.txt'
    $large = Join-Path $fixture 'one-mebibyte.txt'
    Write-Note $small 4096
    Write-Note $large 1048576
    $initialHashes = @((Get-FileHash -LiteralPath $small).Hash,(Get-FileHash -LiteralPath $large).Hash)
    $cases = @(
        @{Name='fresh process'; File=''; Size=0},
        @{Name='open small note'; File=$small; Size=4096},
        @{Name='open 1 MiB'; File=$large; Size=1048576}
    )

    for ($run = 1; $run -le $Runs; ++$run) {
        for ($caseNumber = 0; $caseNumber -lt $cases.Count; ++$caseNumber) {
            $case = $cases[$caseNumber]
            $instance = Join-Path $fixture ("run-$run-case-$caseNumber")
            New-Item -ItemType Directory -Path $instance | Out-Null
            foreach ($name in $payload) {
                Copy-Item -LiteralPath (Join-Path $snapshot $name) -Destination (Join-Path $instance $name)
            }
            [IO.File]::WriteAllBytes((Join-Path $instance 'NativeNotes.portable'),[byte[]]::new(0))
            $state = Join-Path $instance 'NativeNotes-data'
            New-Item -ItemType Directory -Path $state | Out-Null
            # Optional update checks must not contact the network or contend
            # with the release measurement (ignored by pre-update builds).
            [IO.File]::WriteAllText((Join-Path $state 'update-settings.txt'),'NNU1 0 0',[Text.UTF8Encoding]::new($false))
            $info = [Diagnostics.ProcessStartInfo]::new()
            $info.FileName = Join-Path $instance 'NativeNotes.exe'
            if ($case.File) { $info.Arguments = '"' + $case.File + '"' }
            $info.WorkingDirectory = $instance
            $info.UseShellExecute = $false
            $info.WindowStyle = [Diagnostics.ProcessWindowStyle]::Hidden
            $info.CreateNoWindow = $true
            $process = $null
            try {
                $clock = [Diagnostics.Stopwatch]::StartNew()
                $process = [Diagnostics.Process]::Start($info)
                if (!$process -or !$process.WaitForInputIdle(10000) -or $process.HasExited) {
                    throw "NativeNotes failed to enter GUI input-idle: $($case.Name)"
                }
                $idleMs = [Math]::Round($clock.Elapsed.TotalMilliseconds,1)
                $readyMs = if ($case.File) {
                    Wait-Recent $process $clock (Join-Path $state 'recent.txt') $case.File
                } else { $idleMs }
                $process.Refresh()
                $readyWorking = [Math]::Round($process.WorkingSet64/1MB,2)
                $readyPrivate = [Math]::Round($process.PrivateMemorySize64/1MB,2)
                $sessionMs = Wait-Session $process $clock (Join-Path $state 'session.bin') $case.File
                # Sample all cases 2 seconds after input-idle, or after the
                # verified readback if session publication takes longer.
                $remaining = [Math]::Ceiling($idleMs+2000-$clock.Elapsed.TotalMilliseconds)
                if ($remaining -gt 0) { Start-Sleep -Milliseconds ([int]$remaining) }
                if ($process.HasExited) { throw 'Fixture exited before the settled memory reading.' }
                $process.Refresh()
                $samples.Add([pscustomobject]@{
                    Case=$case.Name; Run=$run; Bytes=$case.Size
                    FirstInputIdleMs=$idleMs; ReadyProxyMs=$readyMs; SessionReadbackMs=$sessionMs
                    WorkingSetAtReadyMiB=$readyWorking; PrivateAtReadyMiB=$readyPrivate
                    SettledWorkingSetMiB=[Math]::Round($process.WorkingSet64/1MB,2)
                    SettledPrivateMiB=[Math]::Round($process.PrivateMemorySize64/1MB,2)
                    SessionVerified=$true
                })
                Write-Host ("{0} #{1}: input-idle {2} ms, ready {3} ms, verified session {4} ms, private {5} MiB" -f
                    $case.Name,$run,$idleMs,$readyMs,$sessionMs,$samples[$samples.Count-1].SettledPrivateMiB)
            } finally {
                if ($process) {
                    # This is the exact process object we created, never an
                    # app found by its image name, HWND, or foreground state.
                    if (!$process.HasExited) {
                        $process.Kill()
                        if (!$process.WaitForExit(5000)) { throw 'Fixture process could not be stopped.' }
                    }
                    $process.Dispose()
                }
            }
        }
    }
    if ((Get-FileHash -LiteralPath $small).Hash -ne $initialHashes[0] -or
        (Get-FileHash -LiteralPath $large).Hash -ne $initialHashes[1]) {
        throw 'Benchmark notes changed unexpectedly.'
    }

    $summary = foreach ($case in $cases) {
        $matches = @($samples | Where-Object Case -eq $case.Name)
        $repeat = @($matches | Where-Object Run -gt 1)
        [pscustomobject]@{
            Case=$case.Name; Bytes=$case.Size; Samples=$matches.Count
            FirstFreshProcessMs=$matches[0].FirstInputIdleMs
            FirstFreshReadyMs=$matches[0].ReadyProxyMs
            RepeatMedianInputIdleMs=(Median @($repeat.FirstInputIdleMs))
            RepeatMedianReadyMs=(Median @($repeat.ReadyProxyMs))
            RepeatMedianSessionMs=(Median @($repeat.SessionReadbackMs))
            RepeatMedianWorkingSetMiB=(Median @($repeat.SettledWorkingSetMiB))
            RepeatMedianPrivateMiB=(Median @($repeat.SettledPrivateMiB))
        }
    }
    $notepadFile = Join-Path $env:WINDIR 'System32\notepad.exe'
    $notepadVersion = if (Test-Path -LiteralPath $notepadFile) {
        (Get-Item -LiteralPath $notepadFile).VersionInfo.FileVersion
    } else { $null }
    $obsidianCandidates = @(
        (Join-Path $env:LOCALAPPDATA 'Obsidian\Obsidian.exe'),
        (Join-Path $env:LOCALAPPDATA 'Programs\Obsidian\Obsidian.exe'),
        (Join-Path $env:ProgramFiles 'Obsidian\Obsidian.exe')
    )
    $obsidianDetected = [bool](@($obsidianCandidates | Where-Object { Test-Path -LiteralPath $_ -PathType Leaf }).Count)
    $result = [pscustomobject]@{
        MeasuredAt=(Get-Date).ToString('yyyy-MM-dd HH:mm:ss zzz')
        OS=[Environment]::OSVersion.VersionString
        LogicalProcessors=[Environment]::ProcessorCount
        NativeNotesVersion=$version; NativeNotesSha256=$sha
        DiskCacheFlushed=$false; ProcessRunsPerCase=$Runs
        NotepadVersion=$notepadVersion
        NotepadBenchmark='Not measured: no isolated user-profile mode was verified; launching against the real profile would risk settings changes.'
        ObsidianDetectedInStandardPaths=$obsidianDetected
        ObsidianBenchmark=if ($obsidianDetected) {
            'Not measured: isolated profile was not verified.'
        } else { 'Not measured: executable not detected in standard installation directories.' }
        Summary=@($summary); Samples=@($samples.ToArray())
    }
    $result | ConvertTo-Json -Depth 6 | Set-Content -LiteralPath $OutputJson -Encoding utf8
    $summary | Format-Table -AutoSize
    Write-Host "Benchmark results saved: $OutputJson"
} finally {
    # Remove only the unique, explicitly created benchmark tree after checking
    # its resolved location. It cannot be the user's vault/profile/install dir.
    if (Test-Path -LiteralPath $fixture -PathType Container) {
        $actual = [IO.Path]::GetFullPath((Resolve-Path -LiteralPath $fixture).Path)
        $expected = [IO.Path]::GetFullPath((Join-Path $temp $ownedName))
        if (![string]::Equals($actual,$expected,[StringComparison]::OrdinalIgnoreCase) -or
            ![string]::Equals((Split-Path -Parent $actual),$temp,[StringComparison]::OrdinalIgnoreCase) -or
            ((Get-Item -LiteralPath $actual).Attributes -band [IO.FileAttributes]::ReparsePoint)) {
            throw 'Unexpected benchmark directory; refusing cleanup.'
        }
        Remove-Item -LiteralPath $actual -Recurse -Force
    }
}
