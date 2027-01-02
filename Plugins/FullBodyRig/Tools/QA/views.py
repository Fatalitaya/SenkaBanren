"""Render the sampled UE LOD in Blender Workbench via the installed character-rig-craft skill.
Example row: knee_l:30:full:calf_l:38. Lengths in centimetres. Render vertices are never smoothed.
"""
import argparse
from pathlib import Path
import re
import sys

import bpy
import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
from samples import Samples, unit

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--skill", type=Path, required=True)
parser.add_argument("--data", type=Path, required=True)
parser.add_argument("--out", type=Path, required=True)
parser.add_argument("--page", nargs="+", default=["overview"])
parser.add_argument("--rows", nargs="+")
parser.add_argument("--mode", choices=("clay", "wire", "silhouette", "detail"), default="clay")
parser.add_argument("--only", help="Dominant bone regular expression")
parser.add_argument("--fold", action="store_true", help="Align the camera with the limb's bending plane")
parser.add_argument("--size", type=int, default=384, help="Per-tile resolution")
args = parser.parse_args(sys.argv[sys.argv.index("--") + 1:])
sys.path.insert(0, str(args.skill / "scripts"))
import bl_scan as scan
import bl_check as bc

pages = {
    "overview": ["rest:0", "shoulder_l:20", "hip_l:8", "step:30"],
    "shoulder": ["shoulder_l:2:full:upperarm_l:52", "shoulder_l:11:full:upperarm_l:52",
                 "shoulder_l:17:full:upperarm_l:52", "shoulder_l:23:full:upperarm_l:52"],
    "cross": ["shoulder_l:26", "shoulder_l:29", "embrace:16", "embrace:24"],
    "hip": ["hip_l:2", "hip_l:8", "hip_l:14", "hip_l:20"],
    "fold": ["elbow_l:18:full:lowerarm_l:28", "elbow_l:30:full:lowerarm_l:28",
             "knee_l:18:full:calf_l:38", "knee_l:30:full:calf_l:38"],
    "fingers": ["grip:0:full:middle_01_l:21", "grip:10:full:middle_01_l:21",
                "grip:20:full:middle_01_l:21", "finger:1:full:middle_01_l:21"],
    "ends": ["wrist:0:full:hand_l:26", "wrist:4:full:hand_l:26",
             "ankle:-45:full:foot_l:36", "ankle:35:full:foot_l:36"],
    "steps": ["step:10", "step:18", "step:25", "step:30"],
    "poles": ["pole_18:-35", "pole_18:35", "pole_30:-35", "pole_30:35"],
    "twist": ["shoulder_r:28:full:upperarm_r:52", "shoulder_r:30:full:upperarm_r:52",
              "hip_r:10:full:thigh_r:60", "hip_r:12:full:thigh_r:60"],
    "waist": ["waist:0:full:spine_02:70", "waist:6:full:spine_02:70", "waist:12:full:spine_02:70"],
}
views = [(0, 0), (180, 0), (90, 0), (145, -35)]
if args.mode == "detail":
    views = [(35, 14), (155, -27), (90, 0), (90, 0)]
if args.rows:
    assert len(args.page) == 1
    pages[args.page[0]] = args.rows

scene = bpy.context.scene
camera, data = scan.setup_studio(scene, args.size)
args.out.mkdir(parents=True, exist_ok=True)
if args.data.suffix == ".npz":
    ref = np.load(args.data)
    names, frames, points = list(ref["names"]), list(ref["samples"]), ref["vertices"]
    tris, dominant, bones = ref["triangles"], ref["groups"], ref["bones"]
    subject = args.data.stem
else:
    stream = Samples(args.data)
    names, frames, points = stream.names, stream.labels, stream.vertices
    tris, dominant, bones = stream.faces, stream.dominant, stream.bones
    subject = args.data.name
if args.only:
    keep = np.array([bool(re.search(args.only, x, re.I)) for x in dominant])
    tris = tris[keep[tris].any(axis=1)]
    assert len(tris)
mesh = bpy.data.meshes.new("PoseLab_measured")
mesh.from_pydata([(0., 0., 0.)] * points.shape[1], [], tris.tolist())
mesh.update()
obj = bpy.data.objects.new("PoseLab_measured", mesh)
scene.collection.objects.link(obj)
scene.display.render_aa = "8"
n = args.size
for page in args.page:
    rows = pages[page]
    sheet = bc.canvas((n+24)*len(rows), 4*n, (23, 29, 41))
    for row, item in enumerate(rows):
        case, sample, *extra = item.split(":")
        layer, joint, size = (extra + ["full", "", "0"][len(extra):])[:3]
        if isinstance(frames, dict):
            index = frames[(case, int(sample), layer)]
        else:
            index = frames.index(f"{case}:{sample}")
        xyz = np.asarray(points[index])
        if args.fold:
            side = case.split("_")[1]
            chain = ("upperarm", "lowerarm", "hand") if case.startswith("elbow") else ("thigh", "calf", "foot")
            a, b, c = (bones[index, names.index(j + "_" + side), :3] for j in chain)
            z = unit(a-b)
            flex = (c-b) * (1 if chain[0] == "upperarm" else -1)
            if np.linalg.norm(np.cross(flex, z)) < .001:
                flex = (0., 1., 0.)
            x = unit(np.cross(flex, z))
            basis = np.stack([x, np.cross(z, x), z])
            xyz = (xyz - b) @ basis.T
        coords = (xyz * (1, -1, 1)) / 100.
        mesh.vertices.foreach_set("co", coords.astype("f").ravel())
        mesh.update()
        center = (coords.min(axis=0) + coords.max(axis=0)) / 2
        span = np.ptp(coords, axis=0).max() * 1.08
        if joint and joint != "all":
            center = bones[index, names.index(joint), :3] * np.array((1, -1, 1)) / 100.
        if float(size) > 0:
            span = float(size) / 100.
        if args.fold:
            center = np.array((0., 0., span*.21))
        for col, (az, el) in enumerate(views):
            wire = args.mode == "wire" or (args.mode == "detail" and col == 2)
            flat = args.mode == "silhouette" or (args.mode == "detail" and col == 3)
            tile = scan.shoot(scene, camera, data, [obj], center, az, el, span, str(args.out),
                              f"{subject}_{page}_{row}_{col}", wire=wire, flat=flat)
            x, y = n*col, (n+24)*row
            sheet[y+24:y+24+n, x:x+n] = tile
            tag = f"{case} {sample}  {layer}   {az} {el}".replace("_", "-")
            bc.draw_text(sheet, x+8, y+7, tag, (233, 238, 245), scale=2)
    output = args.out / f"{subject}_{page}_{args.mode}.png"
    bc.save_png(str(output), sheet)
    print("PoseLab views", output)
