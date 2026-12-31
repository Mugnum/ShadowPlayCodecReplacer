param(
    [string]$Path = "$env:LOCALAPPDATA\ShadowPlayAudioCodecReplacer\ShadowPlayAudioBridge.dll.timing",
    [ValidateRange(1,4096)][int]$Last = 30
)

$ErrorActionPreference = 'Stop'
$file = [IO.File]::Open($Path, 'Open', 'Read', 'ReadWrite,Delete')
try {
    if ($file.Length -eq 0) { return }
    if ($file.Length -ne 262152) { throw 'Unexpected bridge timing file size' }
    $reader = [IO.BinaryReader]::new($file)
    $cursor = $reader.ReadInt64()
    for ($n = [Math]::Max([long]1, $cursor - $Last + 1); $n -le $cursor; ++$n) {
        $file.Position = 8 + ($n % 4096) * 64
        if ($reader.ReadInt64() -ne $n) { continue }
        $time = [DateTime]::FromFileTimeUtc($reader.ReadInt64()).ToLocalTime()
        $processId = $reader.ReadUInt32()
        $stream = $reader.ReadUInt32()
        $eventName = [Text.Encoding]::ASCII.GetString($reader.ReadBytes(8)).TrimEnd([char]0)
        $frames = $reader.ReadInt64()
        $pts = $reader.ReadInt64()
        $gap = $reader.ReadInt64()
        $elapsed = $reader.ReadInt64()
        [pscustomobject]@{
            LocalTime = $time.ToString('yyyy-MM-dd HH:mm:ss.fff')
            PID = $processId
            Stream = $stream
            Event = $eventName
            Frames = $frames
            PtsSeconds = if ($pts -ne -1) { [Math]::Round($pts / 1e7, 4) }
            GapMs = [Math]::Round($gap / 1e4, 3)
            ElapsedMs = [Math]::Round($elapsed / 1e4, 3)
        }
    }
} finally {
    $file.Dispose()
}
