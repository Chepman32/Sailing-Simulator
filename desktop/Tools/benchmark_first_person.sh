#!/usr/bin/env bash
# One Mac player at a time. Never terminate someone else's session.
set -euo pipefail

tools="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)"
desktop="$(dirname "$tools")"
project="${SAILING_BENCHMARK_PROJECT:-$desktop/SailingSimulatorDesktop.uproject}"
ue="${UE_ROOT:-/Users/Shared/Epic Games/UE5/UE_5.8}"
editor="$ue/Engine/Binaries/Mac/UnrealEditor.app"
frames=120
if [[ "${1:-}" =~ ^[0-9]+$ ]]; then frames="$1"; shift; fi
launch=(open -nW "$editor" --args)
presentation=(-fullscreen)
check=(--native-4k)
weathers=(day storm)
leg=""
silent=0
for option in "$@"; do
    case "$option" in
        --offscreen)
            launch=("$editor/Contents/MacOS/UnrealEditor")
            presentation=(-windowed -RenderOffscreen)
            check=(--native-4k-offscreen) ;;
        --no-audio) silent=1 ;;
        --leg=helm|--leg=beach|--leg=ski) leg="${option#*=}" ;;
        --weather=storm|--weather=day) weathers=("${option#*=}") ;;
        *) echo "Unexpected option $option" >&2; exit 2 ;;
    esac
done
if [[ -n "$leg" ]]; then
    presentation+=("-SailingBenchmarkLeg=$leg")
    check+=(--leg "$leg")
fi
if (( silent )); then presentation+=(-nosound); fi
if [[ ! -x "$editor/Contents/MacOS/UnrealEditor" || ! -f "$project" ]]; then
    echo "Check UE_ROOT and the desktop project." >&2
    exit 2
fi
if [[ ! "$frames" =~ ^[1-9][0-9]*$ ]] || ((frames < 120 || frames > 18000)); then
    echo "Expected 120 to 18000 frames per camera." >&2
    exit 2
fi

sample_processes() {
    LC_ALL=C ps -A -o %cpu=,comm= | LC_ALL=C awk '
        /\/(UnrealEditor(-Cmd)?|SailingSimulatorDesktop(-Mac-Shipping)?|Sailing Simulator Pro)$/ {n++}
        /MTLCompilerService/ {metal+=$1}
        END {printf "%d,%.1f\n", n, metal}'
}

mkdir -p "$desktop/Saved"
out="$(mktemp -d "$desktop/Saved/FirstPerson.XXXXXX")"
echo "Writing $out"
files=()
for weather in "${weathers[@]}"; do
    sample="$(sample_processes)"
    if [[ "${sample%%,*}" != 0 ]]; then
        echo "Close the other Unreal instance before measuring performance." >&2
        exit 2
    fi
    ini="$out/$weather.ini"
    cat > "$ini" <<'INI'
[/Script/Engine.GameUserSettings]
Version=5
FullscreenMode=1
LastConfirmedFullscreenMode=1
ResolutionSizeX=3840
ResolutionSizeY=2160
bUseVSync=False
bUseDynamicResolution=False

[Sailing.World]
RenderResolution=X=3840 Y=2160
FrameLimit=0
ShadingMode=1
Graphics=4
INI
    echo "utc,editors,metal_compiler_cpu_percent" > "$out/$weather.load.csv"
    "${launch[@]}" "$project" /Game/Maps/CoralPass -game \
        -NoSaveConfig "-GAMEUSERSETTINGSINI=$ini" -unattended -NoSplash -NoTrace -nocrashreports -NoP4 -DDC=NoShared \
        -SailingMeridianVolatile -SailingGraphics=4 -SailingShading=1 -SailingCaptureNative -ForceRes \
        -ResX=3840 -ResY=2160 "${presentation[@]}" -NoVSync -SailingFirstPerson -SailingHelm "-SailingWeather=$weather" \
        "-SailingBenchmarkFrames=$frames" "-SailingBenchmark=$out/$weather.csv" "-abslog=$out/$weather.log" \
        > "$out/$weather.launch.log" 2>&1 &
    launcher=$!
    seen=0
    peak=0
    while kill -0 "$launcher" 2>/dev/null; do
        sample="$(sample_processes)"
        count="${sample%%,*}"
        printf '%s,%s\n' "$(date -u '+%F %T')" "$sample" >> "$out/$weather.load.csv"
        if (( count > peak )); then peak=$count; fi
        if (( count == 1 )); then seen=$((seen+1)); fi
        sleep 1
    done
    wait "$launcher"
    if (( peak != 1 || seen < 2 )); then
        echo "Invalid $weather run. Peak concurrent Unreal processes was $peak." >&2
        exit 3
    fi
    python3 "$tools/first_person_fps.py" "${check[@]}" "$out/$weather.csv"
    files+=("$out/$weather.csv")
done
python3 "$tools/first_person_fps.py" "${check[@]}" "${files[@]}" --out "$out/summary.csv"
