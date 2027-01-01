"""Restore large resident meshes for Unreal or repack one edited mesh."""
import argparse
import hashlib
import lzma
from pathlib import Path
from tempfile import NamedTemporaryFile

DESKTOP = Path(__file__).resolve().parents[1]
ARCHIVES = DESKTOP / "ResidentMeshes"
CONTENT = DESKTOP / "Content/MegaIsland/People/Island"
CACHE = DESKTOP / "Saved/ResidentMeshes"


def save(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    with NamedTemporaryFile(dir=path.parent, delete=False) as tmp:
        tmp.write(data)
    Path(tmp.name).replace(path)


def digest(data):
    return hashlib.sha256(data).hexdigest()


def sync(archive, pack):
    mesh = CONTENT / archive.stem
    stamp = CACHE / (archive.stem + ".sha256")
    previous = stamp.read_text().split() if stamp.exists() else []
    packed = archive.read_bytes()
    key = digest(packed)
    if pack:
        data = mesh.read_bytes()
        if previous and key != previous[0]:
            raise SystemExit(f"{archive.name} changed upstream. Reconcile your edits before repacking.")
        if data == lzma.decompress(packed):
            return
        packed = lzma.compress(data, preset=2)
        if len(packed) >= 100 * 1024**2:
            raise SystemExit(f"{archive.name} exceeds the GitHub file limit.")
        save(archive, packed)
        key = digest(packed)
    else:
        # Keep local Unreal edits until explicitly repacked, even across builds.
        if mesh.exists() and previous and previous[0] == key:
            return
        data = lzma.decompress(packed)
        current = digest(mesh.read_bytes()) if mesh.exists() else None
        if current != digest(data):
            if current and current not in previous[1:]:
                raise SystemExit(f"Local edits in {mesh}. Back them up and move the file before restoring.")
            print(f"Restoring {mesh.name}", flush=True)
            save(mesh, data)
    save(stamp, f"{key} {digest(data)}\n".encode())


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--pack", metavar="SK_Name.uasset", help="Update one archive from Content")
    args = parser.parse_args()
    archives = sorted(ARCHIVES.glob("SK_*.uasset.xz"))
    if len(archives) != 18:
        parser.error("Expected all 18 resident mesh archives in desktop/ResidentMeshes")
    if args.pack:
        archives = [path for path in archives if path.stem == args.pack]
        if not archives:
            parser.error(f"Unknown mesh {args.pack}")
    for path in archives:
        sync(path, bool(args.pack))
