"""Body-relative longitudinal sections, transverse envelopes and silhouettes.

Execute with Blender -b -P. Each subject is sampled on its own triangles and matched
by joint name and bend direction. No source indices are shared between characters.
Area means convex envelope of a section, never enclosed soft-tissue volume. Garments
weighted to a limb are included. The contact proxy is the fraction of the inner-arm
or leg samples near the other segment, not a signed penetration or pressure.
"""
import argparse
from pathlib import Path
import re
import sys

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
from measure import save
from samples import Samples, angle, norm, unit

ARM = r"upperarm|lowerarm|shoulder|bicep|elbow|radius|pronation|flexor|arm_margin|wrist|delt"
LEG = r"thigh|knee|shin|calf|quad|soleus|adductor|ham_|hip_partial|inner_full|achilles"
LAYERS = ("raw", "helpers", "base", "live", "full")


def section(triangles, origin, normal, right, up):
    """Return the actual line segments, including separate folds and open edges."""
    triangles = triangles-origin
    signed = triangles @ normal
    hit = (signed.min(axis=1) < 0) & (signed.max(axis=1) >= 0)
    tri, dist = triangles[hit], signed[hit]
    inside = dist < 0
    edge = np.logical_xor(inside, np.roll(inside, -1, axis=1))
    i, j = np.where(edge)
    a, b = tri[i, j], tri[i, (j+1) % 3]
    t = dist[i, j] / (dist[i, j] - dist[i, (j+1) % 3])
    points = a + (b-a) * t[:, None]
    return (points @ np.stack((right, up)).T).reshape(-1, 2, 2)


def convex_area(points):
    """Monotone chain. Ignore duplicated render corners."""
    points = sorted(set(map(tuple, np.round(points.reshape(-1, 2), 6).tolist())))
    if len(points) < 3:
        return 0.

    def half(order):
        chain = []
        for p in order:
            while len(chain) > 1:
                x, y = chain[-2]
                u, v = chain[-1]
                if (u-x)*(p[1]-y) > (v-y)*(p[0]-x):
                    break
                chain.pop()
            chain.append(p)
        return chain[:-1]
    hull = np.array(half(points)+half(reversed(points)))
    x, y = hull.T
    return abs(float(x @ np.roll(y, -1) - y @ np.roll(x, -1))) * .5


def resample(lines, interval=.08):
    lengths = norm(lines[:, 1]-lines[:, 0])
    counts = np.maximum(1, np.ceil(lengths / interval).astype(int))
    idx = np.repeat(np.arange(len(lines)), counts)
    t = (np.arange(len(idx)) - np.repeat(np.cumsum(counts)-counts, counts) + .5) / counts[idx]
    return lines[idx, 0]*(1.-t[:, None]) + lines[idx, 1]*t[:, None], lengths[idx]/counts[idx]


def proximity(upper, lower, length):
    # Sample lengths (not a vertex count) 25% or further from the shared fold centre.
    a, w = resample(upper)
    b, _ = resample(lower)
    keep = norm(a) > length*.25
    a, w, b = a[keep], w[keep], b[norm(b) > length*.25]
    if not len(a) or not len(b):
        return {}
    d = np.concatenate([norm(chunk[:, None, :] - b[None, :, :]).min(axis=1)
                        for chunk in np.array_split(a, 1+len(a)//256)])
    return {"near_1mm_fraction": w[d < .1].sum()/max(1.e-8, w.sum()),
            "near_3mm_fraction": w[d < .3].sum()/max(1.e-8, w.sum()),
            "closest_sample_mm": d.min()*10.}


class Segment:
    def __init__(self, names, joints, vertices, faces, dominant, arm, side):
        self.ids = [names.index(b+"_"+side) for b in (("upperarm", "lowerarm", "hand") if arm else ("thigh", "calf", "foot"))]
        self.short = "elbow" if arm else "knee"
        self.arm, self.side = arm, side
        self.joints, self.vertices = joints, vertices
        self.lengths = norm(np.diff(joints[0, self.ids, :3], axis=0))
        match = re.compile("^("+ (ARM if arm else LEG) +r")")
        selected = np.array([bone.endswith("_"+side) and match.search(bone) is not None for bone in dominant])
        self.faces = faces[selected[faces].any(axis=1)]
        a, b, c = joints[0, self.ids, :3]
        p = vertices[0][self.faces].mean(axis=1)-b
        # Classify by rest-space bone distance so that a folded calf never becomes thigh.
        def distance(v):
            return norm(p - np.clip(p @ v/(v @ v), 0., 1.)[:, None] * v)
        self.upper = distance(a-b) <= distance(c-b)
        self.reference = np.array((0., 1. if arm else -1., 0.))
        self.rest_axis = unit(b-a)

    def basis(self, i):
        a, b, c = self.joints[i, self.ids, :3].astype("d")
        u, v = unit(b-a), unit(c-b)
        side = np.cross(u, v)
        if norm(side) < .002:
            side = np.cross(u, self.reference)
        if norm(side) < .002:
            side = np.cross(u, np.array((0., 0., 1.)))
        side = unit(side)
        return a, b, c, u, v, side

    def longitudinal(self, i):
        a, b, c, u, v, side = self.basis(i)
        tri = self.vertices[i, self.faces]
        return [section(tri[mask], b, side, unit(np.cross(side, u)), -u) for mask in (self.upper, ~self.upper)]

    def transverse(self, i, half, fraction):
        a, b, c, u, v, cross = self.basis(i)
        start, end, axis = (a, b, u) if half == 0 else (b, c, v)
        subset = self.upper if half == 0 else ~self.upper
        points = self.vertices[i, self.faces[subset]]
        origin = start*(1-fraction)+end*fraction
        return section(points, origin, axis, cross, np.cross(axis, cross))/self.lengths[half]

    def measure(self, i, case, k, layer):
        a, b, c, u, v, side = self.basis(i)
        length = self.lengths.sum()
        ends = (c-a)/length
        row = {"case": case, "sample": k, "layer": layer, "flex_deg": angle(u, v),
               "aim_x": u[0], "aim_y": u[1], "aim_z": u[2], "end_x": ends[0], "end_y": ends[1], "end_z": ends[2]}
        uv = np.unique(self.faces)
        p = (self.vertices[i, uv]-a)/length
        row["front_envelope"] = convex_area(p[:, (0, 2)])
        row["side_envelope"] = convex_area(p[:, (1, 2)])
        for half, tag in enumerate(("proximal", "distal")):
            for fraction in (.22, .5, .78):
                lines = self.transverse(i, half, fraction)
                if len(lines) < 2:
                    continue
                name = f"{tag}_{round(fraction*100)}"
                row[name+"_area"] = convex_area(lines)
                row[name+"_width"], row[name+"_depth"] = np.ptp(lines.reshape(-1, 2), axis=0)
        if case.startswith(("knee", "elbow")):
            row.update(proximity(*self.longitudinal(i), self.lengths[0]))
        return row


def plot(output, datasets, title):
    """Equal scale in segment-length units, no 2D image warps."""
    n, h = 228, 236
    sheet = bc.canvas(52+4*h, n*len(datasets), (248, 249, 252))
    bc.draw_text(sheet, 10, 10, title+"    UPPER  LOWER  MID  SECTION  78", (24, 39, 55), 2)
    shades = ((31, 91, 180), (178, 56, 28), (36, 119, 76))
    for col, (label, (seg, lookup)) in enumerate(datasets.items()):
        bc.draw_text(sheet, 9+col*n, 32, label, (37, 57, 69), 2)
        for j, deg in enumerate((90, 110, 130, 150)):
            x, y = col*n, 52+j*h
            box = sheet[y:y+h-1, x:x+n-1]
            box[:] = (255, 255, 255)
            bc.draw_text(box, 8, 7, str(deg), (67, 76, 86), 2)
            idx = lookup[(seg.short+"_l", deg//5)]
            _, b, c, u, v, side = seg.basis(idx)
            offset = np.array((n*.36, h*.69))
            scale = .60*n/seg.lengths[0]
            basis = np.array((np.cross(side, u), -u)).T
            for line in (np.array([[0, 0], [0, seg.lengths[0]]]), np.array([[0, 0], (c-b)@basis])):
                bc.draw_polyline(box, line*(scale, -scale)+offset, (178, 193, 209), closed=False)
            for lines, color in zip(seg.longitudinal(idx), shades):
                for line in lines:
                    bc.draw_polyline(box, line*(scale, -scale)+offset, color, closed=False)
            for line in seg.transverse(idx, 0, .78):
                bc.draw_polyline(box, line*(136., -136.) + (.80*n, .83*h), shades[2], closed=False)
    bc.save_png(str(output), sheet)


def sample(name, names, joints, points, faces, dominant, lookup, output, plots):
    data = []
    for arm in (True, False):
        for side in ("l", "r"):
            seg = Segment(names, joints, points, faces, dominant, arm, side)
            cases = ["shoulder", "elbow"] if arm else ["hip", "knee"]
            for layer, ids in lookup.items():
                if side == "l" and (name == "v028" or layer in ("raw", "full")):
                    plots[seg.short][name+" "+layer] = seg, ids
                for case in cases:
                    key = case+"_"+side
                    for pose, k in ids:
                        if pose == key:
                            data.append(seg.measure(ids[(pose, k)], pose, k, layer))
                data.append(seg.measure(ids[("rest", 0)], "rest_"+seg.short+"_"+side, 0, layer))
    save(output/(name+"_sections.csv"), data)
    print("PoseLab sections", name, len(data), flush=True)


def run(args):
    ref = dict(np.load(args.reference/"v028.npz"))
    args.out.mkdir(exist_ok=True, parents=True)
    plots = {"elbow": {}, "knee": {}}
    poses = {(k.split(":")[0], int(k.split(":")[1])): i for i, k in enumerate(ref["samples"])}
    sample("v028", list(ref["names"]), ref["bones"], ref["vertices"], ref["triangles"], ref["groups"],
           {"ref": poses}, args.out, plots)
    for subject in ("Sphene", "Yshtola"):
        a = Samples(args.samples/subject)
        look = {layer: {(case, k): a.frame(case, k, layer) for case, k in poses} for layer in LAYERS}
        sample(subject, a.names, a.bones, a.vertices, a.faces, a.dominant, look, args.out, plots)
    for name, datasets in plots.items():
        plot(args.out/(name+".png"), datasets, name)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("skill", "samples", "out", "reference"):
        parser.add_argument("--"+key, type=Path, required=True)
    args = parser.parse_args(sys.argv[sys.argv.index("--")+1:])
    sys.path.insert(0, str(args.skill/"scripts"))
    import bl_check as bc
    run(args)
