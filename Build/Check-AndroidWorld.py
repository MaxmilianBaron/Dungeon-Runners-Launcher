"""Run the renderer and zone-routing checks without game files or a phone."""

import os
from pathlib import Path
import shutil
import struct
import subprocess
from tempfile import TemporaryDirectory
import zlib


HERE = Path(__file__).resolve().parents[1] / "runtime" / "android-controls" / "world3d"
CASES = (
    "Pipe", "HudScene", "PanelTransform", "Motion", "Footing", "MeshBank", "VertexBounds", "Projection", "Contact", "Support",
    "Sole", "Crossing", "Attachment", "Focus", "Ramp", "Instance", "Pace", "Stride", "Perspective", "SkinIndex", "Joint", "StrideArc", "RigidArc", "ArmArc",
    "StaticGroups", "SurfaceSpans", "SurfaceIndex", "RoomEvidence", "Border", "Foreground", "Spectral", "SkinMotion", "LampContact", "Waypoint", "ChatCrop", "WorldDamage", "Relief", "SurfaceBudget", "GlesFences",
)


def zone_files(folder: Path) -> None:
    entries = [
        ("town", "Townston", True),
        ("tutorial", "Dew Valley", True),
        ("pvp_start", "Pwnston", True),
        ("dungeon00_level01", "Dew Valley Forest", False),
        ("pvp_hub", "Arena", True),
        ("deathmatch01", "Match", False),
    ]
    signature = bytes(range(16))
    data = bytearray(signature)
    names = bytearray()
    groups = [0] * 21
    groups[16] = len(entries)
    index = bytearray(struct.pack("<21I", *groups))
    for number, (key, title, town) in enumerate(entries):
        raw = f'Label = "{title}"; IsTown = {str(town).lower()};'.encode("ascii")
        compress = number % 2
        part = zlib.compress(raw) if compress else raw
        index.extend(struct.pack("<6I20x", len(names), zlib.adler32(part), len(part),
                                 len(data), len(raw), compress))
        data.extend(part)
        names.extend(key.encode("ascii") + b"\0")
    index.extend(struct.pack("<I", len(names)))
    index.extend(names)
    (folder / "game.pki").write_bytes(bytes(8) + signature + zlib.compress(index))
    (folder / "game.pkg").write_bytes(data)


def run(*command: str | Path) -> None:
    subprocess.run(command, cwd=HERE, check=True, timeout=180)


def main() -> None:
    compiler = os.environ.get("CXX") or shutil.which("g++") or "clang++"
    flags = ["-std=c++17", "-O2", "-Wall", "-Wextra", "-Werror", "-pthread"]
    if os.name == "nt":
        flags.append("-static")
    with TemporaryDirectory(prefix="world-checks-") as path:
        dest = Path(path).resolve()
        for case in CASES:
            exe = dest / (case + (".exe" if os.name == "nt" else ""))
            run(compiler, *flags, f"tests/{case}Test.cpp", "-o", exe)
            run(exe)
        zone_files(dest)
        run("javac", "-encoding", "UTF-8", "-d", dest, "SceneIndex.java", "SceneRoute.java",
            "tests/SceneRouteTest.java", "SceneWarmup.java", "tests/SceneWarmupTest.java")
        run("java", "-ea", "-cp", dest, "com.termux.x11.SceneWarmupTest")
        run("java", "-ea", "-cp", dest, "com.termux.x11.SceneRouteTest", dest, dest)
    print(f"PASS: {len(CASES)} renderer checks and zone transitions.")


if __name__ == "__main__":
    main()
