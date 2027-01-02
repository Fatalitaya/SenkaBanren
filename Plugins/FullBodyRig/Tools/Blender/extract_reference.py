"""Blender 5.3.1. Sample the open file in memory. Never remap a v028 vertex onto another character."""
import argparse
from pathlib import Path
import sys
from types import SimpleNamespace

import bpy
import numpy as np
from mathutils import Vector

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--skill", required=True, type=Path)
parser.add_argument("--out", required=True, type=Path)
args = parser.parse_args(sys.argv[sys.argv.index("--") + 1:])
sys.path.insert(0, str(args.skill / "scripts"))
import bl_check as bc

scene = bpy.context.scene
scene.frame_set(1)
arm = bc.find_armature(None)
body = bc.find_mesh(None)
scale = bc.unit_mm() / 10
# UE component space faces +Y. All measurements below are in centimetres.
axes = np.array((1., -1., 1.)) * scale
names = [b.name for b in arm.data.bones]
deform = {b.name for b in arm.data.bones if b.use_deform}
weights = {g.index: g.name for g in body.vertex_groups if g.name in deform}
groups = [max(((item.weight, weights[item.group]) for item in v.groups if item.group in weights),
              default=(0., ""))[1] for v in body.data.vertices]
initial = {b.name: b.matrix_basis.copy() for b in arm.pose.bones}
samples, vertices, bones = [], [], []


def sample(key):
    bpy.context.view_layer.update()
    points, faces, _ = bc.evaluated_arrays(body, subsurf=False)
    assert len(points) == len(groups), (len(points), len(groups))
    vertices.append((points * axes).astype("f"))
    evaluated = arm.evaluated_get(bpy.context.evaluated_depsgraph_get())
    xyz = np.array([evaluated.matrix_world @ evaluated.pose.bones[name].head for name in names])
    bones.append((xyz * axes).astype("f"))
    samples.append(key)
    return faces


def flexion(side, arm_chain, angle):
    """Set the angle of the two actual segments, accounting for rest flexion and arm abduction."""
    chain = ("upperarm", "lowerarm", "hand") if arm_chain else ("thigh", "calf", "foot")
    upper, lower, end = [arm.data.bones[part+"_"+side] for part in chain]
    a, b, c = [arm.matrix_world @ bone.head_local for bone in (upper, lower, end)]
    direction = (b-a).normalized()
    toward = Vector((0., -1. if arm_chain else 1., 0.))
    bend = (toward - direction * toward.dot(direction)).normalized()
    target = direction * np.cos(np.deg2rad(angle)) + bend * np.sin(np.deg2rad(angle))
    turn = (c-b).normalized().rotation_difference(target).to_matrix()
    base = (arm.matrix_world @ lower.matrix_local).to_3x3().normalized()
    return (base.transposed() @ turn @ base).to_quaternion()


triangles = sample("rest:0")
for side in ("l", "r"):
    for kind, preset in (("shoulder", f"shoulder:upperarm_{side}"), ("hip", f"hip:thigh_{side},calf_{side}")):
        poses = bc.preset_poses(SimpleNamespace(preset=preset, facing="-y"), arm)
        for index, (_, pose) in enumerate(poses, 1):
            for name, quat in pose.items():
                if name.startswith("calf_"):
                    _, _, _, bend, both = bc.HIP_POSES[(index-1)//3]
                    if name[-1] == side or both:
                        quat = flexion(name[-1], False, bend)
                bc.set_bone_rotation(arm, name, quat)
            sample(f"{kind}_{side}:{index}")
        for name in {name for _, pose in poses for name in pose}:
            arm.pose.bones[name].matrix_basis = initial[name]
        bpy.context.view_layer.update()
    for kind, joint in (("knee", "calf_"), ("elbow", "lowerarm_")):
        name = joint + side
        for angle in (0, 90, 110, 130, 150, 160):
            bc.set_bone_rotation(arm, name, flexion(side, kind=="elbow", angle))
            sample(f"{kind}_{side}:{angle // 5}")
        arm.pose.bones[name].matrix_basis = initial[name]
        bpy.context.view_layer.update()
args.out.parent.mkdir(parents=True, exist_ok=True)
np.savez(args.out, vertices=np.array(vertices), bones=np.array(bones), names=np.array(names),
         samples=np.array(samples), groups=np.array(groups), triangles=triangles.astype("i"))
print("PoseLab Blender survey", body.name, len(vertices), len(groups), arm.name)
