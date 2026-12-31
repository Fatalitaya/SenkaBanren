"""Run in Blender with hero_body28 registered. Pose one joint, then call
bake("Elbow_L", "JOINT") or bake("Press_L", "CONTACT", mask="PressMask").
The optional mask names a vertex group on the source. Calls append keys to one copy.
Export the copy and armature with linear skinning, shape keys and vertex colors.
Avoid driving a contact key and live collision for the same indentation.
"""

import bpy
import numpy as np
from hero_body28 import contact, live, pose, rig


def _export_copy(source):
    name = source.name + "_UE"
    target = bpy.data.objects.get(name)
    if target:
        if target.get("v028_bake_source") != source.name or target.data == source.data:
            raise ValueError(f"{name} already exists and is not the export copy")
        return target

    target = source.copy()
    target.data = source.data.copy()
    target.name = name
    del target["hero_body_version"]
    target["v028_bake_source"] = source.name
    target.animation_data_clear()
    target.data.shape_keys.animation_data_clear()
    for key in target.data.shape_keys.key_blocks:
        key.value = 0
    for mod in list(target.modifiers):
        if mod.type != "ARMATURE":
            target.modifiers.remove(mod)
        else:
            mod.use_deform_preserve_volume = False
    # Export as linear vertex colours. The UE runtime consumes the render vertex order,
    # so UV seam splits and vertex reordering during import require no index table.
    materials = np.asarray(contact.read_materials(source), dtype=np.float32)
    rgba = np.ones((len(materials), 4), dtype=np.float32)
    rgba[:, :3] = materials / [1, 1, 50]
    colors = target.data.color_attributes
    layer = colors.new(name="V028Contact", type="FLOAT_COLOR", domain="POINT")
    layer.data.foreach_set("color", rgba.ravel())
    colors.active_color = layer
    colors.render_color_index = colors.find(layer.name)
    bpy.context.collection.objects.link(target)
    return target


def bake(name, layer, mask=None):
    """Bake one corrective and return the export mesh and peak displacement in mm."""
    if not name or layer not in ("JOINT", "CONTACT"):
        raise ValueError("Specify a key name and either JOINT or CONTACT")
    body = live.character(bpy.context.scene)
    arm = live.validate(body)
    if body.mode != "OBJECT" or arm.data.pose_position != "POSE":
        raise ValueError("Use object mode and set the armature to pose position")
    reader = pose.Reader(arm)
    inputs = reader.read(arm.evaluated_get(bpy.context.evaluated_depsgraph_get()), body)
    motion = rig.Motion(native=False)
    base, posed, prior = motion.solve(*inputs, edits=reader.edits)
    if layer == "CONTACT":
        delta = contact.make_solver(body).solve(posed, prior)
    else:
        delta = posed - base
    if mask:
        index = body.vertex_groups[mask].index
        weights = [next((g.weight for g in v.groups if g.group == index), 0.0)
                   for v in body.data.vertices]
        delta *= np.asarray(weights)[:, None]
    peak = float(np.linalg.norm(delta, axis=1).max())
    if peak < 1e-4:
        raise ValueError("No displacement in the current pose and mask")

    # Undo linear skinning on the displacement only. UE applies morphs before skinning.
    ref = motion.reference
    linear = np.einsum("nk,nkij->nij", ref.weight, inputs[1][ref.bone, :, :3])
    local = np.linalg.solve(linear, delta[..., None])[..., 0] * live.factor
    if not np.isfinite(local).all():
        raise ValueError("Could not recover local offsets from this pose")

    target = _export_copy(body)
    keys = target.data.shape_keys.key_blocks
    if name in keys or len(target.data.vertices) != len(local):
        raise ValueError("Duplicate key name or changed export vertex count")
    coords = np.empty((len(local), 3), dtype=np.float32)
    keys[0].data.foreach_get("co", coords.ravel())
    coords += local
    key = target.shape_key_add(name=name, from_mix=False)
    key.data.foreach_set("co", coords.ravel())
    key.value = 0
    target.data.update()
    return target, peak
