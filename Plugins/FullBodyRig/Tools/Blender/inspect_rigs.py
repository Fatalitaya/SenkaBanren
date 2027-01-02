"""Run character-rig-craft on the saved source meshes. No changes to Blender preferences or files."""
import argparse
import os
from pathlib import Path
import subprocess
import sys

FIXTURES = Path(__file__).resolve().parent / "Fixtures"


def inspect(args, name, source, setup):
    root = args.out.resolve() / name
    root.mkdir(parents=True, exist_ok=True)
    env = dict(os.environ, PYTHONUTF8="1", LOCALAPPDATA=str(root / "cache"))

    def run(label, tool, *options, blend=source):
        log = root / (label + ".log")
        command = [args.blender, "-b", "--factory-startup", "-t", "4", "-Y", blend,
                   "--python-exit-code", "3", *setup, "-P", args.skill / "scripts" / (tool + ".py"),
                   "--", *options, "--out", root / label]
        print(name, label, flush=True)
        with log.open("wb") as output:
            result = subprocess.run(command, stdout=output, stderr=subprocess.STDOUT, env=env)
        if result.returncode or "Traceback (most recent call last)" in log.read_text("utf-8", errors="replace"):
            sys.exit(f"Blender failed. See {log}")

    run("list", "bl_check", "list", "--match", "thigh|calf|upperarm|lowerarm|hand|foot|half")
    if args.shots and name != "v028":
        run("rest", "bl_check", "shots", "--views", "front,back,left,145:-35",
            "--modes", "clay", "--res", "500", "--frames", "1")
    if args.rest_only:
        return
    run("islands", "bl_scan", "islands", "--only", "thigh|calf|arm|half|hand|foot|spine")
    run("mirror", "bl_scan", "mirror", "--only", "thigh|calf|arm|half|hand|foot", "--shots", "0")
    for side in ("l", "r"):
        for group, preset in (("shoulder", "shoulder:upperarm_" + side),
                              ("hip", f"hip:thigh_{side},calf_{side}")):
            run(group + "_" + side, "bl_scan", "scan", "--preset", preset, "--shots", "0")
    if name == "v028":
        return
    run("spin", "bl_scan", "scan", "--cone", "upperarm_l:30,60,90:12:-40,0,40", "--shots", "0")
    run("modes", "bl_check", "modes", "--sweep", "upperarm_l:z:60:120:30")
    run("weights", "bl_check", "weights", "--bone", "calf_l", "--radius-mm", "90",
        "--expect", "calf|knee|thigh|hiza", "--frames", "1")
    for clip in ("Capoeira", "TwoHandedSwordDeath"):
        run(clip, "bl_scan", "motion", "--action", clip, blend=FIXTURES / f"{name}_{clip}.blend")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--blender", required=True, type=Path)
    parser.add_argument("--skill", required=True, type=Path)
    parser.add_argument("--v028", type=Path, help="Path to the optional original blend file")
    parser.add_argument("--session", type=Path, help="Original session28.py for the v028 run")
    parser.add_argument("--out", required=True, type=Path)
    parser.add_argument("--shots", action="store_true")
    parser.add_argument("--rest-only", action="store_true")
    parser.add_argument("--characters", nargs="+", default=["Sphene", "Yshtola", "v028"],
                        choices=["Sphene", "Yshtola", "v028"])
    options = parser.parse_args()
    for character in options.characters:
        if character == "v028":
            if options.v028:
                inspect(options, character, options.v028, ["-P", options.session] if options.session else [])
        else:
            inspect(options, character, FIXTURES / f"{character}_rig.blend", [])
