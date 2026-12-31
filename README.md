## ShadowPlay Codec Replacer
Audio codec replacer for NVIDIA ShadowPlay, allowing to get video recordings
with audio bitrate above 192 kbps.


### Demonstration
![alt text](https://raw.githubusercontent.com/Mugnum/ShadowPlayCodecReplacer/refs/heads/master/media/MediaInfo-1.png)
![alt text](https://raw.githubusercontent.com/Mugnum/ShadowPlayCodecReplacer/refs/heads/master/media/MediaInfo-2.png)


### Installation
- Download [latest release](https://github.com/Mugnum/ShadowPlayCodecReplacer/releases) and extract it's contents
to a permanent location, such as `%LOCALAPPDATA%\ShadowPlayAudioCodecReplacer\ShadowPlayAudioBridge.dll`
- Install [WindHawk](https://windhawk.net/)
- Create new WindHawk mod: [shadowplay-audio-codec-replacer](https://github.com/Mugnum/ShadowPlayCodecReplacer/blob/master/scripts/shadowplay-audio-codec-replacer.hw.cpp)
- Compile and enable the mod
- Restart nvcontainer.exe: [PowerShell script](https://github.com/Mugnum/ShadowPlayCodecReplacer/blob/master/scripts/Stop-NvContainer.ps1)


### Configuration
![alt text](https://raw.githubusercontent.com/Mugnum/ShadowPlayCodecReplacer/refs/heads/master/media/Windhawk-Settings.png)

### Audio timing
The x64 bridge accepts 48 kHz, 16-bit stereo PCM. Each raw AAC-LC packet
represents 1,024 sample frames. The bridge reads FDK's delay at startup,
omits the whole priming packets and emits the delayed audio on drain.

The bridge counts PCM frames and tracks the median of three input clock
observations. It corrects 1/32 of the remaining offset per AAC packet,
limited to 1 ms per packet. A sustained timestamp step can therefore leave
a temporary A/V offset while the clocks converge. Forward gaps over 250 ms
confirmed by two consecutive inputs are preserved. Timing corrections
never insert silence or drop PCM. Missing capture audio and video stalls
cannot be repaired by the encoder.

### Investigating a replay
Timing diagnostics are optional. To enable them, create an empty
`ShadowPlayAudioBridge.dll.timing` file next to the DLL before starting
Instant Replay. For a custom DLL path, pass the corresponding file path
to the reader with `-Path`. With the default installation, run

```powershell
$trace = "$env:LOCALAPPDATA\ShadowPlayAudioCodecReplacer\ShadowPlayAudioBridge.dll.timing"
if (!(Test-Path -LiteralPath $trace)) { New-Item -ItemType File -Path $trace }
# After recording, run from the repository directory
.\scripts\Read-Timing.ps1 -Last 40 | Format-Table -AutoSize
```

The file holds the last 4,096 events across streams in a fixed 262,152-byte
ring. It contains timing and counters only. Stream IDs identify encoder
instances within each process. Compare local times with the recording time.

| Event | What to check |
| --- | --- |
| `start`, `first`, `reset` | First input, first timed output and stream reset |
| `input` | Input timestamp error of at least 20 ms or at least 50 ms between callbacks. `GapMs` compares timestamp spacing with the previous PCM length. `ElapsedMs` measures time between callbacks. |
| `encode`, `error` | FDK calls taking at least 10 ms or returning an error |
| `output` | Output timestamp error of at least 20 ms |
| `summary` | Maximum FDK call time in `ElapsedMs` for each minute of PCM |

To disable tracing, turn off Instant Replay, remove the timing file, and
turn Replay on again. Toggling Replay clears its unsaved buffer.

### Updating or rolling back the bridge
Save any replay you want to keep and stop any manual recording. Keep a
copy of the previous DLL. To switch builds without changing Windhawk's
bitrate setting, turn off Instant Replay, rename the loaded DLL to a
unique backup name, and copy the desired version to the configured path.
Restart the NVIDIA capture host and overlay or restart Windows, then verify
that Replay is on. Toggling Replay alone can leave the previous DLL loaded.

### Build and test
Build `ShadowPlayCodecReplacer.slnx` in Release x64 with Visual Studio
2026 and the C++ desktop tools. Run `.\tests\Run.ps1` in PowerShell
from the repository. The tests use the actual Release DLL and its adjacent
FDK runtime in a standalone Media Foundation host. They also simulate 12
hours of clock skew without recording the desktop or interacting with NVIDIA.


### Third-party components
This project includes FDK-AAC headers and libfdk-aac-2.dll, which are
licensed separately. See [THIRD-PARTY-NOTICES.md](https://github.com/Mugnum/ShadowPlayCodecReplacer/blob/master/THIRD-PARTY-NOTICES.md)
and [LICENSE-FDK-AAC.txt](https://github.com/Mugnum/ShadowPlayCodecReplacer/blob/master/third-party/fdk-aac/LICENSE-FDK-AAC.txt).
