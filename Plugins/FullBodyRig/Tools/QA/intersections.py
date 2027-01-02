"""Blender background check of non-adjacent triangle hits on recorded LODs.

Reports the number of intersecting triangle pairs, not depth or volume. Each shell is
classified by majority vertex zone. UV seams and neighbours at rest are excluded.
Compare the same mesh and case with and without contact. A boot appearing under an
open hem is not by itself a hit. The fabric on each character has different topology.
"""
import argparse
import csv
from pathlib import Path
import sys

import numpy as np
from mathutils.bvhtree import BVHTree

sys.path.insert(0, str(Path(__file__).resolve().parent))
from samples import Samples, norm


REGIONS = {
    "cape": ["Cape"], "arms": ["UpperArmL", "UpperArmR", "ForearmL", "ForearmR", "SleeveL", "SleeveR"],
    "skirt": ["Skirt"], "tail": ["Tail"],
    "boots": ["BootL", "BootR"], "lower": ["CalfL", "CalfR"], "upper": ["ThighL", "ThighR"],
    "chest": ["Trunk"], "palml": ["PalmL"], "palmr": ["PalmR"],
    "digitsl": ["FingersL"], "digitsr": ["FingersR"], "thumbl": ["ThumbL"], "thumbr": ["ThumbR"]
}
for side, key in zip("LR", "lr"):
    REGIONS["hand"+key] = ["Palm"+side, "Fingers"+side, "Thumb"+side]
    REGIONS["arm"+key] = ["UpperArm"+side, "Forearm"+side, "Sleeve"+side]
    REGIONS["thigh"+key] = ["Thigh"+side]
    REGIONS["calf"+key] = ["Calf"+side, "Boot"+side]
GARMENTS = ["skirt_boots", "skirt_lower", "skirt_upper", "tail_skirt", "cape_arms"]
HANDS = ["digitsl_palml", "digitsr_palmr", "thumbl_digitsl", "thumbr_digitsr"]
HUG = ["handl_armr", "handr_arml", "handl_chest", "handr_chest", "arml_chest", "armr_chest", "arml_armr"]
LEGS = ["thighl_calfl", "thighr_calfr"]


def pierce(edges, target):
    """Locations at which a triangle edge passes strictly through the other face."""
    a, b, c = np.split(target, 3, axis=1)
    ab, ac = b-a, c-a
    line = np.roll(edges, -1, axis=1)-edges
    start = edges-a
    p, q = np.cross(line, ac), np.cross(start, ab)
    def dot(x, y):
        return np.sum(x*y, axis=-1)
    det = dot(ab, p)
    inv = np.divide(1., det, out=np.zeros_like(det), where=np.abs(det) > 1.e-10)
    u, v, t = dot(start, p)*inv, dot(line, q)*inv, dot(ac, q)*inv
    e = 1.e-5
    interior = (u > e) & (v > e) & (u+v < 1.-e) & (t > e) & (t < 1.-e)
    return edges+line*t[..., None], interior


class Probe:
    def __init__(self, stream, strict):
        self.stream = stream
        self.strict = strict
        self.faces = {}
        self.tests = {}
        for name, zones in REGIONS.items():
            keep = np.isin(stream.zones, zones)[stream.faces].sum(axis=1) >= (3 if strict else 2)
            faces = stream.faces[keep]
            if not len(faces):
                continue
            indices, local = np.unique(faces.ravel(), return_inverse=True)
            self.faces[name] = indices, local.reshape(-1, 3).tolist(), faces

    def nonlocal_hits(self, pair, hits, coords):
        # Ignore adjacent triangles even if the exporter split their corner IDs.
        a, b = pair.split("_")
        ia, ib = np.array(hits).T
        va = self.faces[a][2][ia]
        vb = self.faces[b][2][ib]
        distance = norm(self.stream.rest[va][:, :, None, :] - self.stream.rest[vb][:, None, :, :])
        near = distance.min(axis=(1, 2))
        if not self.strict:
            return (near > .001).sum()
        keep = near > (.20 if pair in HANDS else 1.)
        if not keep.any():
            return 0
        x, y = coords[va[keep]].astype(float), coords[vb[keep]].astype(float)
        p, s = pierce(x, y)
        q, t = pierce(y, x)
        mask = np.concatenate([s,t], axis=1)
        valid = mask.sum(1) == 2
        ends = np.concatenate([p,q], axis=1)[valid][mask[valid]].reshape(-1, 2, 3)
        return (norm(ends[:, 0]-ends[:, 1]) > .01).sum()

    def measure(self, i, pairs):
        result = {}
        coords = self.stream.vertices[i]
        trees = {}
        for pair in pairs:
            a, b = pair.split("_")
            if a not in self.faces or b not in self.faces:
                continue
            for key in (a, b):
                if key not in trees:
                    indices, faces, _ = self.faces[key]
                    trees[key] = BVHTree.FromPolygons(coords[indices].tolist(), faces, all_triangles=True)
            hits = trees[a].overlap(trees[b])
            result[pair] = self.nonlocal_hits(pair, hits, coords) if hits else 0
        return result


def process(src, out, layers, strict):
    stream = Samples(src)
    probe = Probe(stream, strict)
    path = out / (src.name+("_crossings.csv" if strict else "_hits.csv"))
    with path.open("w", encoding="utf-8", newline="") as output:
        writer = csv.DictWriter(output, fieldnames=["case", "sample", "layer", *GARMENTS, *HANDS, *HUG, *LEGS])
        writer.writeheader()
        for i, frame in enumerate(stream.frames):
            case = frame["case"]
            if frame["layer"] not in layers:
                continue
            if case in ("rest", "release"):
                pairs = GARMENTS + HANDS + HUG + LEGS
            elif case.startswith("grip") or case == "finger":
                pairs = HANDS
            elif case.startswith(("embrace", "grasp", "shoulder", "circle")):
                pairs = HUG + ["cape_arms"]
            elif case.startswith(("step", "pole", "hip", "knee", "ankle", "Capoeira", "TwoHandedSwordDeath")):
                pairs = GARMENTS + LEGS
            else:
                continue
            writer.writerow({k: frame[k] for k in ("case", "sample", "layer")} | probe.measure(i, pairs))
    print("PoseLab BVH", path)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--samples", required=True, type=Path)
    parser.add_argument("--out", required=True, type=Path)
    parser.add_argument("--strict", action="store_true", help="Interior crossings >0.1 mm, omit adjacent rest shells")
    parser.add_argument("--layers", nargs="+", default=["live", "full", "source", "swing", "play24", "play60"])
    args = parser.parse_args(sys.argv[sys.argv.index("--") + 1:])
    args.out.mkdir(parents=True, exist_ok=True)
    for subject in ("Sphene", "Yshtola"):
        process(args.samples/subject, args.out, args.layers, args.strict)
