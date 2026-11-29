"""Measure wall-clock frame times in the macOS Shipping player at 3840 × 2160."""

import argparse
import csv
import json
import shutil
import subprocess
import tempfile
from pathlib import Path


WEATHERS = ("Clear", "Cloudy", "Overcast", "Rain", "Downpour", "Storm", "Hurricane", "Calm")
VIEWS = (
    "meridian-bay", "meridian-street", "meridian-boardwalk", "meridian-yard", "meridian-office",
    "sail-orbit", "merchant-wake", "shore-walk", "shallow-dive",
)


def measure(app, output, view, weather, frames, native, fullscreen):
    info = json.loads(subprocess.check_output(["plutil", "-convert", "json", "-o", "-", app / "Contents/Info.plist"]))
    exe = app / "Contents/MacOS" / info["CFBundleExecutable"]
    scratch = Path.home() / "Library/Containers" / info["CFBundleIdentifier"] / "Data/tmp"
    scratch.mkdir(parents=True, exist_ok=True)
    mode = "native" if native else "target60"
    stem = f"{view}-{weather.lower()}-{mode}"
    with tempfile.TemporaryDirectory(dir=scratch, prefix="sailing-4k-") as folder:
        profile = Path(folder)
        settings = profile / "Saved/Config/Mac/GameUserSettings.ini"
        settings.parent.mkdir(parents=True)
        settings.write_text(
            "[/Script/Engine.GameUserSettings]\nVersion=5\nFullscreenMode=1\nLastConfirmedFullscreenMode=1\n"
            "ResolutionSizeX=3840\nResolutionSizeY=2160\n\n[Sailing.World]\nRenderResolution=X=3840 Y=2160\n"
            + ("ShadingMode=1\n" if native else "")
        )
        report = profile / "run.csv"
        subprocess.run([
            exe, "/Game/Maps/CoralPass", "-unattended", "-NoSplash", "-NoTrace", "-nocrashreports",
            *(["-fullscreen"] if fullscreen else ["-RenderOffscreen", "-ForceRes", "-windowed"]),
            "-ResX=3840", "-ResY=2160",
            "-SailingMeridianVolatile", "-SailingGraphics=4", f"-SailingWaterView={view}",
            f"-SailingWeather={weather}", f"-UserDir={profile}", f"-SailingBenchmark={report}",
            f"-SailingBenchmarkFrames={frames}", "-SailingFrameTrace",
        ], check=True, timeout=max(360, frames * 2), stdout=subprocess.DEVNULL, stderr=subprocess.STDOUT)
        with report.open() as stream:
            row = next(csv.DictReader(stream))
        features = dict(line.split("=", 1) for line in (profile / "run.csv.features.txt").read_text().splitlines())
        if (row["width"], row["height"], int(row["frames"])) != ("3840", "2160", frames):
            raise ValueError(f"Unexpected frame output: {row}")
        if features["RHI"] != "Metal" or features["ShadingMode"] != ("1" if native else "2"):
            raise ValueError(f"Unexpected renderer: {features}")
        for file in profile.glob("run.csv*"):
            shutil.copyfile(file, output / (stem + file.name.removeprefix("run")))
        with (output / (stem + ".csv.features.txt")).open("a") as stream:
            stream.write(f"Presentation={'Fullscreen' if fullscreen else 'Offscreen'}\n")
    print(f'{stem}: {row["average_fps"]} fps, p95 {row["p95_frame_ms"]} ms, p99 {row["p99_frame_ms"]} ms', flush=True)
    return {"view": view, "weather": weather, "mode": mode, **row}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("app", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--frames", type=int, default=360, choices=range(120, 18001), metavar="120..18000")
    parser.add_argument("--views", nargs="+", default=VIEWS)
    parser.add_argument("--weather", nargs="+", default=WEATHERS)
    parser.add_argument("--native", action="store_true")
    parser.add_argument("--fullscreen", action="store_true", help="measure on the physical UHD display")
    parser.add_argument("--require-60", action="store_true", help="exit with a failure if a measured frame takes over 1/60 s")
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    late = 0
    for view in args.views:
        for weather in args.weather:
            row = measure(args.app.resolve(), args.output, view, weather, args.frames, args.native, args.fullscreen)
            late += int(row["frames_over_16_67_ms"])
    rows = []
    for mode in ("native", "target60"):
        for file in sorted(args.output.glob(f"*-{mode}.csv")):
            view, weather, _ = file.stem.rsplit("-", 2)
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
