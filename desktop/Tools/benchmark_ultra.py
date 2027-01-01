"""Measure 3840 × 2160 Ultra in the macOS player or UnrealEditor.app -game."""

import argparse
import csv
import json
import math
import shutil
import statistics
import subprocess
import tempfile
from pathlib import Path


WEATHERS = ("Clear", "Cloudy", "Overcast", "Rain", "Downpour", "Storm", "Hurricane", "Calm")
CONDITIONS = ("day", "golden", "squall", "night", "twilight", "overcast-dusk")
MODES = {"target30": 0, "native": 1, "target60": 2}
VIEWS = (
    "first-playable", "pier-waterline", "island-market", "island-houses", "grove", "meridian-facade",
    "sail-orbit", "merchant-wake", "shore-walk", "shallow-dive",
)


def gpu_passes(log, output):
    """Rank the GPU scopes from this launch, including zero-cost frames."""
    locations = {}
    for line in log.read_text(errors="replace").splitlines():
        for key in ("Base Directory: ", "Capture started. CSV ID: ", "Writing CSV to file : "):
            if key in line:
                locations[key] = line.split(key, 1)[1].strip()
    capture = Path(locations["Base Directory: "]) / locations["Writing CSV to file : "]
    # UE records the boot event stream in a single large field. New columns
    # can appear during capture, so the complete header is at the end.
    csv.field_size_limit(16 * 1024 * 1024)
    with capture.open(newline="") as stream:
        rows = list(csv.reader(stream))
    metadata = dict(zip(rows[-1][::2], rows[-1][1::2]))
    if metadata.get("[csvid]") != locations["Capture started. CSV ID: "]:
        raise ValueError(f"GPU capture ID does not match {log}")
    header = rows[-2]
    samples = rows[150:225]
    if len(samples) != 75 or "GPUTime" not in header or not any(k.startswith("GPU/") for k in header):
        raise ValueError(f"Incomplete GPU counters in {capture}")
    timings = []
    for i, key in enumerate(header):
        if key == "GPUTime" or key.startswith("GPU/"):
            times = sorted(float(row[i]) if i < len(row) else 0. for row in samples)
            timings.append((key, statistics.mean(times), statistics.median(times), times[math.ceil(.95*len(times))-1]))
    timings.sort(key=lambda t: -t[1])
    with output.open("w", newline="") as stream:
        writer = csv.writer(stream)
        writer.writerow(("scope", "mean_ms", "median_ms", "p95_ms"))
        for key, *stats in timings:
            writer.writerow([key, *(f"{value:.3f}" for value in stats)])
    print("  ".join(f"{key} {avg:.2f} ms" for key, avg, *_ in timings[:5]), flush=True)


def measure(app, output, view, weather, frames, mode, fullscreen, profile_gpu=False):
    info = json.loads(subprocess.check_output(["plutil", "-convert", "json", "-o", "-", app / "Contents/Info.plist"]))
    exe = app / "Contents/MacOS" / info["CFBundleExecutable"]
    editor = exe.name == "UnrealEditor"
    if profile_gpu and not editor:
        raise ValueError("--gpu-passes requires UnrealEditor.app with the CSV profiler enabled")
    scratch = output if editor else Path.home() / "Library/Containers" / info["CFBundleIdentifier"] / "Data/tmp"
    scratch.mkdir(parents=True, exist_ok=True)
    stem = f"{view}-{weather.lower()}-{mode}"
    with tempfile.TemporaryDirectory(dir=scratch, prefix="sailing-4k-") as folder:
        profile = Path(folder)
        settings = profile / "Saved/Config/Mac/GameUserSettings.ini"
        settings.parent.mkdir(parents=True)
        settings.write_text(
            "[/Script/Engine.GameUserSettings]\nVersion=5\nFullscreenMode=1\nLastConfirmedFullscreenMode=1\n"
            "ResolutionSizeX=3840\nResolutionSizeY=2160\n\n[Sailing.World]\nRenderResolution=X=3840 Y=2160\n"
            f"FrameLimit=0\nShadingMode={MODES[mode]}\n"
        )
        launch = [exe]
        if editor:
            project = Path(__file__).resolve().parents[1] / "SailingSimulatorDesktop.uproject"
            binaries = project.parent / "Binaries/Mac"
            modules = binaries / "UnrealEditor.modules"
            if not modules.is_file() or not (binaries / json.loads(modules.read_text())["Modules"][project.stem]).is_file():
                raise FileNotFoundError("Build SailingSimulatorDesktopEditor for Mac before measuring the game")
            launch.extend([project, "-game", "-NoSaveConfig", f"-GAMEUSERSETTINGSINI={settings}",
                           f"-abslog={output / stem}.log"])
            if profile_gpu:
                launch.extend(["-csvCaptureFrames=226", "-csvGpuStats", "-csvCompression=0"])
        else:
            launch.append(f"-UserDir={profile}")
        report = profile / "run.csv"
        subprocess.run([
            *launch, "/Game/Maps/CoralPass", "-unattended", "-NoSplash", "-NoTrace", "-nocrashreports",
            *(["-fullscreen"] if fullscreen else ["-RenderOffscreen", "-ForceRes", "-windowed"]),
            "-ResX=3840", "-ResY=2160",
            "-SailingMeridianVolatile", "-SailingGraphics=4", f"-SailingWaterView={view}",
            f"-SailingWeather={weather}", f"-SailingShading={MODES[mode]}", f"-SailingBenchmark={report}",
            f"-SailingBenchmarkFrames={frames}", "-SailingFrameTrace",
        ], check=True, timeout=max(360, frames * 2), stdout=subprocess.DEVNULL, stderr=subprocess.STDOUT)
        with report.open() as stream:
            row = next(csv.DictReader(stream))
        features = dict(line.split("=", 1) for line in (profile / "run.csv.features.txt").read_text().splitlines())
        if (row["width"], row["height"], int(row["frames"])) != ("3840", "2160", frames):
            raise ValueError(f"Unexpected frame output: {row}")
        detailed = mode != "target60"
        expected = {"RHI": "Metal", "ShadingMode": str(MODES[mode]), "FrameLimit": "0",
                    "AA": "4" if detailed else "2", "VirtualShadowMaps": "1" if detailed else "0",
                    "ReflectionDownsample": "1" if detailed else "2"}
        if not expected.items() <= features.items():
            raise ValueError(f"Unexpected renderer: {features}")
        for file in profile.glob("run.csv*"):
            shutil.copyfile(file, output / (stem + file.name.removeprefix("run")))
        with (output / (stem + ".csv.features.txt")).open("a") as stream:
            stream.write(f"Presentation={'Fullscreen' if fullscreen else 'Offscreen'}\n")
        if profile_gpu:
            gpu_passes(output / (stem + ".log"), output / (stem + ".gpu.csv"))
    print(f'{stem}  {row["average_fps"]} fps, p95 {row["p95_frame_ms"]} ms, p99 {row["p99_frame_ms"]} ms, '
          f'max {row["max_frame_ms"]} ms, {row["frames_over_16_67_ms"]}/{frames} late', flush=True)
    return {"view": view, "weather": weather, "mode": mode, **row}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("app", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--frames", type=int, default=360, choices=range(120, 18001), metavar="120..18000")
    parser.add_argument("--views", nargs="+", default=VIEWS)
    parser.add_argument("--weather", nargs="+", default=WEATHERS, type=str.lower,
                        choices=[w.lower() for w in WEATHERS + CONDITIONS])
    modes = parser.add_mutually_exclusive_group()
    modes.add_argument("--mode", choices=MODES, default="target30", help="default to detailed adaptive Ultra")
    modes.add_argument("--native", dest="mode", action="store_const", const="native", help="alias for --mode native")
    parser.add_argument("--fullscreen", action="store_true", help="measure on the physical UHD display")
    parser.add_argument("--gpu-passes", action="store_true", help="rank GPU passes on capture frames 150–224 (editor only)")
    parser.add_argument("--require-60", action="store_true", help="exit with a failure if a measured frame takes over 1/60 s")
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    late = 0
    for view in args.views:
        for weather in args.weather:
            row = measure(args.app.resolve(), args.output.resolve(), view, weather, args.frames,
                          args.mode, args.fullscreen, args.gpu_passes)
            late += int(row["frames_over_16_67_ms"])
    rows = []
    for mode in MODES:
        for file in sorted(args.output.glob(f"*-{mode}.csv")):
            scene = file.stem.removesuffix(f"-{mode}")
            weather = "overcast-dusk" if scene.endswith("-overcast-dusk") else scene.rsplit("-", 1)[1]
            view = scene.removesuffix(f"-{weather}")
            with file.open() as stream:
                rows.append({"view": view, "weather": weather, "mode": mode, **next(csv.DictReader(stream))})
    summary = args.output / "summary.csv"
    temporary = summary.with_suffix(".tmp")
    with temporary.open("w", newline="") as stream:
        writer = csv.DictWriter(stream, fieldnames=rows[0])
        writer.writeheader()
        writer.writerows(rows)
    temporary.replace(summary)
    if args.require_60 and late:
        raise SystemExit(f"{late} measured frames exceeded the 60 Hz budget")


if __name__ == "__main__":
    main()
