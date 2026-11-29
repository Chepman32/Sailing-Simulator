"""Run the real Mac player in the city street and the port office, with sound."""

import csv
import json
import subprocess
import sys
import tempfile
from pathlib import Path


def exercise(app):
    info = json.loads(subprocess.check_output([
        "/usr/bin/plutil", "-convert", "json", "-o", "-", app / "Contents/Info.plist",
    ]))
    executable = app / "Contents/MacOS" / info["CFBundleExecutable"]
    sandbox_temp = Path.home() / "Library/Containers" / info["CFBundleIdentifier"] / "Data/tmp"
    sandbox_temp.mkdir(parents=True, exist_ok=True)

    for scene in ("street", "office"):
        with tempfile.TemporaryDirectory(dir=sandbox_temp, prefix="meridian-player-") as folder:
            subprocess.run([
                str(executable), "/Game/Maps/CoralPass", "-unattended", "-nocrashreports",
                "-NoSplash", "-NoTrace", "-RenderOffscreen", "-windowed", "-ForceRes",
                "-ResX=960", "-ResY=600", "-UseFixedTimeStep", "-FPS=30",
                "-SailingMeridianVolatile", "-SailingHideHUD", "-SailingWeather=day",
                f"-SailingWaterView=meridian-{scene}", f"-SailingWaterFrames={folder}",
                "-SailingCaptureNative", "-SailingWaterJpeg", "-SailingWaterFrameCount=12",
            ], check=True, timeout=240)
            capture = Path(folder)
            with (capture / "clock.csv").open(newline="") as stream:
                times = [float(row["world_s"]) for row in csv.DictReader(stream)]
            frames = [p.read_bytes() for p in sorted(capture.glob("*.jpg"))]
            if (len(times) != 12 or any(b <= a for a, b in zip(times, times[1:]))
                    or len(frames) != 12 or frames[0] == frames[-1]
                    or any(not image.startswith(b"\xff\xd8") for image in frames)):
                raise SystemExit(f"The Shipping player did not render twelve advancing frames in {scene}.")
            print(f"Verified twelve game frames with sound enabled in {scene}.", flush=True)


if __name__ == "__main__":
    exercise(Path(sys.argv[1]).resolve())
