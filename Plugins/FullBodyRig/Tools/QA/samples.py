"""UE pose lab binary sample reader. Positions are component space in centimetres."""
import csv
from pathlib import Path

import numpy as np


def rows(path):
    with path.open(encoding="utf-8-sig", newline="") as stream:
        return list(csv.DictReader(stream))


def norm(points):
    return np.linalg.norm(points, axis=-1)


def unit(vector):
    return vector / np.maximum(1e-12, norm(vector)[..., None])


def angle(a, b):
    return np.degrees(np.arccos(np.clip(np.sum(unit(a)*unit(b), axis=-1), -1., 1.)))


class Samples:
    def __init__(self, root):
        self.path = root = Path(root)
        self.frames = rows(root / "frames.csv")
        self.labels = {(r["case"], int(r["sample"]), r["layer"]): i for i, r in enumerate(self.frames)}
        self.skeleton = rows(root / "skeleton.csv")
        self.names = [r["bone"] for r in self.skeleton]
        self.ids = {name: i for i, name in enumerate(self.names)}
        self.skin = sorted(rows(root / "skin.csv"), key=lambda r: int(r["index"]))
        self.rest = np.array([[r[k] for k in "xyz"] for r in self.skin], dtype="f")
        self.zones = np.array([r["zone"] for r in self.skin])
        self.material = np.array([r["material"] for r in self.skin], dtype="i")
        self.weights = np.zeros((len(self.skin), len(self.names)), dtype="f")
        for i, r in enumerate(self.skin):
            assert int(r["index"]) == i
            for pair in r["influences"].split():
                index, weight = map(int, pair.split("="))
                self.weights[i, index] += weight / 65535.
        self.dominant = np.array(self.names)[np.argmax(self.weights, axis=1)]
        self.faces = np.fromfile(root / "triangles.u32", dtype="<u4").reshape((-1, 3))
        self.vertices = np.memmap(root / "vertices.f32", dtype="<f4", mode="r",
                                  shape=(len(self.frames), len(self.skin), 3))
        self.bones = np.memmap(root / "bones.f32", dtype="<f4", mode="r",
                               shape=(len(self.frames), len(self.names), 10))
        assert self.faces.max() < len(self.skin)
        assert self.vertices.nbytes == (root / "vertices.f32").stat().st_size
        assert self.bones.nbytes == (root / "bones.f32").stat().st_size
        # Random seeks intentionally revisit some frame indices.
        assert all(r["layer"] == "seek" or i == self.labels[(r["case"], int(r["sample"]), r["layer"])]
                   for i, r in enumerate(self.frames))

    def frame(self, name, sample=0, layer="full"):
        return self.labels[(name, sample, layer)]

    def series(self, name, layer="full"):
        return np.array([i for i, r in enumerate(self.frames) if r["case"] == name and r["layer"] == layer], dtype=int)

    def joint(self, frame, name):
        return self.bones[frame, self.ids[name], :3]

    def chain(self, side, arm=True):
        return [(x + "_" + side) for x in (("upperarm", "lowerarm", "hand") if arm else ("thigh", "calf", "foot"))]
