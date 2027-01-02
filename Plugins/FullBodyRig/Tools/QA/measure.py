"""Compare saved UE layers, Blender exports and repeat runs. Requires NumPy.

All values named *_mm are millimetres. Foot motion near the floor is a slip candidate,
not a foot lock instruction. The source animation is included as the control group.
"""
import argparse
import csv
from itertools import product
import json
from pathlib import Path

import numpy as np

from samples import Samples, angle, norm

CLIPS = ("Capoeira", "TwoHandedSwordDeath")
CLOTH = ("Skirt", "Tail", "Cape", "SleeveL", "SleeveR", "Hair")
LAYERS = ("raw", "helpers", "base", "live", "fast", "full")


def save(path, rows):
    if not rows:
        return
    with path.open("w", encoding="utf-8", newline="") as stream:
        keys = dict.fromkeys(k for row in rows for k in row)
        writer = csv.DictWriter(stream, fieldnames=list(keys))
        writer.writeheader()
        for row in rows:
            writer.writerow({k: round(float(v), 7) if isinstance(v, (float, np.floating)) else v
                             for k, v in row.items()})


def distribution(values):
    return dict(zip(("min", "median", "p95", "max"),
                    map(float, np.percentile(values, (0, 50, 95, 100)))))


def vertex_map(a, ref, distance=.003):
    """Rest-space weld clusters and incident faces resolve split render vertices.

    A UV split can introduce extra render vertices. Reuse the authoring vertex for
    those additional corners only. The pose being assessed never enters the match.
    """
    src = ref["vertices"][0].astype("d")
    joined = np.vstack((src, a.rest))
    cells, centres, labels = {}, [], []
    offsets = np.array(list(product((-1, 0, 1), repeat=3)))
    n = len(src)
    for p in joined:
        key = np.floor(p/distance).astype(int)
        candidates = cells.get(tuple(key), [])
        best = next((i for i in candidates if np.sum((centres[i]-p)**2) <= distance**2), None)
        if best is None:
            near = [i for cell in (key+offsets) for i in cells.get(tuple(cell), [])
                    if np.sum((centres[i]-p)**2) <= distance**2]
            best = min(near, key=lambda i: np.sum((centres[i]-p)**2)) if near else len(centres)
            if best == len(centres):
                centres.append(p)
                cells.setdefault(tuple(key), []).append(best)
        labels.append(best)

    def adjacency(faces, weld):
        corners = [set() for _ in weld]
        buckets = {}
        for i, cluster in enumerate(weld):
            buckets.setdefault(cluster, []).append(i)
        for tri in faces.tolist():
            for k, i in enumerate(tri):
                # Preserve winding to distinguish two-sided fabric at identical coordinates.
                corners[i].add((weld[tri[(k+1) % 3]], weld[tri[(k+2) % 3]]))
        return buckets, corners

    targets, bc = adjacency(ref["triangles"], labels[:n])
    sources, ac = adjacency(a.faces, labels[n:])
    result = np.full(len(a.rest), -1)
    ties = 0
    no_common_face = 0
    for cluster, indices in sources.items():
        candidates = targets.get(cluster, [])
        if not candidates:
            continue
        # Sort by incident-face agreement, then by dominant group and rest distance.
        possible = []
        for u in indices:
            for b in candidates:
                shared = len(ac[u] & bc[b])
                possible.append((shared/max(1, len(ac[u] | bc[b])), shared,
                                 int(a.dominant[u]==ref["groups"][b]), -np.sum((a.rest[u]-src[b])**2), u, b))
        possible.sort(reverse=True)
        taken = set()
        for reuse in (False, True):
            for frac, count, group, error, u, b in possible:
                if result[u] >= 0 or (not reuse and b in taken) or (not count and not reuse):
                    continue
                taken.add(b)
                result[u] = b
                if count == 0:
                    no_common_face += 1
                if sum(1 for s in possible if s[4] == u and s[:3] == (frac, count, group)) > 1:
                    ties += 1
    return result, ties, no_common_face


def correspondence(a, ref, out):
    ref = dict(np.load(ref))
    index, ties, no_common_face = vertex_map(a, ref)
    mask = index >= 0
    mapped = index[mask]
    if mask.mean() < .99:
        raise ValueError(f"Incompatible Blender reference, {mask.sum()} matches out of {len(index)}")
    errors = norm(a.rest[mask]-ref["vertices"][0, mapped])*10.
    np.save(out / "rest_to_blender.npy", index)
    report = {"render_vertices": len(index), "matched": int(mask.sum()), "ties": ties,
              "unique_source_points": len(np.unique(mapped)), "source_vertices": len(ref["vertices"][0]),
              "rest_distance_mm": distribution(errors), "no_common_face": no_common_face}
    # A split UV seam can correspond to several coincident authoring vertices.
    names = list(ref["names"])
    main = [a.ids[r["bone"]] for r in a.skeleton if r["role"] == "main" and r["bone"] in names]
    helper = [a.ids[r["bone"]] for r in a.skeleton if r["role"] == "helper" and r["bone"] in names]
    core = np.isin(a.zones[mask], ("UpperArmL", "UpperArmR", "ForearmL", "ForearmR", "CalfL", "CalfR", "ThighL", "ThighR"))
    rows = []
    for j, key in enumerate(ref["samples"]):
        case, k = key.split(":")
        for layer in LAYERS:
            f = a.labels.get((case, int(k), layer))
            if f is None:
                continue
            row = dict(case=case, sample=k, layer=layer)
            for label, ids in (("main", main), ("helper", helper)):
                group = [names.index(a.names[i]) for i in ids]
                diff = norm(a.bones[f, ids, :3] - ref["bones"][j, group])*10.
                row[label+"_peak_mm"] = np.max(diff)
                row[label+"_mean_mm"] = np.mean(diff)
                row[label+"_worst"] = a.names[ids[np.argmax(diff)]]
            delta = norm(a.vertices[f, mask]-ref["vertices"][j, mapped])*10.
            row.update(surface_mean_mm=delta.mean(), surface_p95_mm=np.percentile(delta, 95),
                       surface_max_mm=delta.max(), limb_mean_mm=delta[core].mean(),
                       limb_p95_mm=np.percentile(delta[core], 95), worst_zone=a.zones[mask][delta.argmax()])
            rows.append(row)
    save(out / "pointwise.csv", rows)
    for layer in ("raw", "full"):
        layer_rows = [r for r in rows if r["layer"] == layer]
        report[layer] = {key: distribution([r[key] for r in layer_rows]) for key in layer_rows[0] if key.endswith("_mm")}
    return report


def anatomy(a, out):
    idx = a.frame("rest")
    p = a.bones[idx, :, :3]
    pairs = [(a.ids[bone], a.ids[bone[:-1]+"r"]) for bone in a.names
             if bone.endswith("_l") and bone[:-1]+"r" in a.ids]
    reflect = np.array([-1., 1., 1.])
    mirror = [dict(left=a.names[l], right=a.names[r], gap_mm=10*norm(p[l]*reflect-p[r]),
                   left_weight=a.weights[:, l].sum(), right_weight=a.weights[:, r].sum())
              for l, r in pairs]
    save(out/"symmetry.csv", mirror)
    checks = {"joints": len(a.names), "weights_total_error": float(np.max(np.abs(a.weights.sum(axis=1)-1))),
              "unweighted": int((a.weights.sum(axis=1) < .001).sum()),
              "max_influences": int((a.weights > 0).sum(axis=1).max()),
              "mirror_gap_mm": distribution([r["gap_mm"] for r in mirror])}
    # Mixed left/right seam weights within the central 2 cm are not side leakage.
    for side, sign in (("_l", 1.), ("_r", -1.)):
        ids = [i for i, r in enumerate(a.skeleton) if r["role"] in ("main", "helper") and a.names[i].endswith(side)]
        weight = a.weights[:, ids].sum(axis=1)
        distant = (a.rest[:, 0] * sign < -2) & (weight > .01)
        checks["opposite"+side] = int(distant.sum())
    main = [a.ids[r["bone"]] for r in a.skeleton if r["role"] == "main"]
    frames = [i for i, r in enumerate(a.frames) if r["case"] not in CLIPS and r["layer"] == "full"]
    lengths = []
    for side in "lr":
        for arm in [True, False]:
            ids = [a.ids[b] for b in a.chain(side, arm)]
            seg = norm(np.diff(a.bones[frames][:, ids, :3], axis=1))
            lengths.append(np.abs(seg-norm(np.diff(p[ids], axis=0)))*10.)
    checks["max_length_change_mm"] = float(np.max(lengths))
    checks["main"] = len(main)
    return checks


def layers(a, out):
    rows = []
    zones = {z: np.flatnonzero(a.zones == z) for z in np.unique(a.zones)}
    helper = [i for i, r in enumerate(a.skeleton) if r["role"] == "helper"]
    main = [i for i, r in enumerate(a.skeleton) if r["role"] == "main"]
    for i, record in enumerate(a.frames):
        if record["layer"] != "full":
            continue
        case, k = record["case"], int(record["sample"])
        ids = {label: a.labels.get((case, k, label)) for label in LAYERS}
        row = dict(case=case, sample=k, time_s=record["time_s"])
        if ids["raw"] is not None:
            for name, joint_ids in (("helper", helper), ("main", main)):
                # Angular motion is measurable even when both heads remain coincident.
                start = a.bones[ids["raw"], joint_ids].astype("d")
                end = a.bones[i, joint_ids].astype("d")
                row[name+"_travel_mm"] = np.max(norm(start[:, :3]-end[:, :3]))*10.
                deg = angle(start[:, 3:7], end[:, 3:7])
                row[name+"_turn_deg"] = np.min(np.stack((deg, 180.-deg)), axis=0).max()*2
        for x, y in (("raw", "helpers"), ("helpers", "base"), ("base", "live"), ("live", "fast"),
                     ("live", "full"), ("fast", "full")):
            if ids[x] is None or ids[y] is None:
                continue
            d = norm(a.vertices[ids[x]]-a.vertices[ids[y]])*10.
            key = x+"_to_"+y
            row[key+"_peak_mm"] = d.max()
            row[key+"_changed"] = int((d > .01).sum())
            row[key+"_region"] = a.zones[d.argmax()] if d.max() > .01 else ""
            if key == "live_to_full":
                for zone, v in zones.items():
                    row[zone+"_mm"] = d[v].max()
                    row[zone+"_vertices"] = int((d[v] > .01).sum())
        rows.append(row)
    save(out/"layers.csv", rows)
    return {case: {"peak_mm": max(float(r["live_to_full_peak_mm"]) for r in rows if r["case"] == case),
                   "changed": max(int(r["live_to_full_changed"]) for r in rows if r["case"] == case)}
            for case in sorted(set(r["case"] for r in rows))}


def sweeps(a, out):
    """Find short-lived artefacts missed by a handful of posed stills."""
    records, report = [], {}
    for case in sorted({r["case"] for r in a.frames if r["case"].endswith("_fine")}):
        run = a.series(case)
        live = a.series(case, "live")
        steps = np.array([int(a.frames[i]["sample"]) for i in run])
        assert np.array_equal(steps, np.arange(len(run))) and len(run) == len(live)
        values = a.vertices[run] * 10.
        offsets = values - a.vertices[live] * 10.
        mm = norm(offsets).max(axis=1)
        summary = {"samples": len(run), "peak_mm": float(mm.max()),
                   "first_0_01mm": int(np.argmax(mm > .01)) if max(mm) > .01 else None}
        table = [dict(case=case, sample=k, compression_mm=m) for k, m in zip(steps, mm)]
        for label, points in (("surface", values), ("contact", offsets)):
            for order, suffix in ((1, "step"), (2, "jump")):
                delta = norm(np.diff(points, n=order, axis=0))
                peak = delta.max(axis=1)
                ids = delta.argmax(axis=1)
                key = label + "_" + suffix
                for k, i, v in zip(steps[1:], ids, peak):
                    table[k].update({key + "_mm": v, key + "_vertex": int(i), key + "_zone": a.zones[i]})
                at = int(peak.argmax())
                summary[key + "_mm"] = dict(distribution(peak), worst_sample=at+1,
                                              vertex=int(ids[at]), zone=str(a.zones[ids[at]]))
        report[case] = summary
        records.extend(table)
    save(out / "sweeps.csv", records)
    return report


def motion(a, out):
    rows, summaries = [], {}
    masks = {"fabric": np.isin(a.zones, CLOTH), "rigid": ~np.isin(a.zones, CLOTH),
             "left": a.zones=="BootL", "right": a.zones=="BootR"}
    masks.update({z: a.zones==z for z in CLOTH if z in a.zones})
    for case in CLIPS:
        for layer in ("source", "swing", "live", "full", "play24", "play60", "loop24", "loop60"):
            frames = a.series(case, layer)
            if not len(frames):
                continue
            t = np.array([float(a.frames[i]["time_s"]) for i in frames])
            if len(t) > 1 and t[-1] == t[-2]:  # Legacy samples repeated a float-rounded end point.
                t, frames = t[:-1], frames[:-1]
            k = np.array([int(a.frames[i]["sample"]) for i in frames])
            assert (np.diff(t) > 0).all()
            # Decompose jumps into source motion, corrections and incremental contact.
            values = a.vertices[frames]
            series = {}
            for label, mask in masks.items():
                series[label+"_z_mm"] = values[:, mask, 2].min(axis=1)*10.
            for side, key in zip("lr", ("left", "right")):
                boot = values[:, masks[key], :]
                foot = a.joint(frames, "foot_"+side)
                # Track the same vertices during each interval to avoid spurious 'slip'
                # when the lowest index changes as the shoe rolls on the floor.
                low = (boot[1:, :, 2] <= .75) & (boot[:-1, :, 2] <= .75)
                travel = norm(np.diff(boot[:, :, :2], axis=0))*10.
                speed = (low*travel).sum(axis=1)/np.maximum(1, low.sum(axis=1))/np.diff(t)
                series[key+"_near_floor_mm_s"] = np.r_[0., speed]
                series[key+"_low_vertices"] = np.r_[0, low.sum(axis=1)]
                series[key+"_ankle_mm_s"] = np.r_[0., norm(np.diff(foot[:, :2], axis=0))*10./np.diff(t)]
            series["min_z_mm"] = values[:, :, 2].min(axis=1)*10.
            diffs = {"surface": values}
            if layer == "full":
                diffs["contact"] = values - a.vertices[a.series(case, "live")]
            if layer == "live":
                diffs["live_minus_swing"] = values - a.vertices[a.series(case, "swing")]
            for label, array in diffs.items():
                v = np.diff(array, axis=0)
                series[label+"_step_mm"] = np.r_[0., norm(v).max(axis=1)*10.]
                j = norm(np.diff(v, axis=0))*10.
                series[label+"_jump_mm"] = np.r_[0., j.max(axis=1), 0.]
                series[label+"_worst_vertex"] = np.r_[-1, j.argmax(axis=1), -1]
            for j, f in enumerate(frames):
                row = dict(case=case, sample=k[j], layer=layer, time_s=t[j])
                row.update({key: array[j] for key, array in series.items()})
                row["floor_zone"] = a.zones[values[j, :, 2].argmin()]
                if 0 < j < len(frames)-1:
                    row["jump_zone"] = a.zones[row["surface_worst_vertex"]]
                rows.append(row)
            summary = {"samples": len(frames), "duration": float(t[-1]),
                       "both_boot_clear_7_5mm": int(((series["left_z_mm"] > 7.5) & (series["right_z_mm"] > 7.5)).sum()),
                       "floor_penetration": int((series["min_z_mm"] < -.01).sum()),
                       "cloth_below": int((series["fabric_z_mm"] < -.01).sum())}
            for label, array in series.items():
                if label.endswith("_vertex"):
                    continue
                ix = np.argmin(array) if label.endswith("_z_mm") else np.argmax(array)
                summary[label] = dict(distribution(array), worst_sample=int(k[ix]))
            for label, tex in (("first_last", values), ("root_aligned", values-a.joint(frames, "pelvis")[:, None, :])):
                summary[label+"_mm"] = distribution(norm(tex[0]-tex[-1])*10.)
            # The death is not a loop. Retain its boundary distance for comparison only.
            summaries[case+"_"+layer] = summary
    save(out/"motion.csv", rows)
    return summaries


def review_probes(a, subject):
    """Revisit the independent review on the supplied LODs. No runtime dependency."""
    probes = {}
    if subject == "Sphene":
        for case, sample, j, k in ((CLIPS[0], 135, 10063, 10065), (CLIPS[1], 18, 11994, 11997)):
            if (case, sample, "play60") not in a.labels:
                continue
            if k >= len(a.rest) or not ((a.faces == j).any(1) & (a.faces == k).any(1)).any():
                raise ValueError(f"LOD changed. Recheck {subject} sleeve edge {j}–{k}")
            p = a.vertices[a.frame(case, sample, "play60")]
            probes[case] = dict(layer="play60", sample=sample, edge=[j, k],
                                rest_cm=float(norm(a.rest[j]-a.rest[k])), length_cm=float(norm(p[j]-p[k])))
    else:
        for case, layer, sample, v in (("knee_l_fine", "full", 131, 6949),
                                       (CLIPS[0], "play60", 142, 6904), (CLIPS[1], "play60", 125, 8545)):
            frames = a.series(case, layer)
            if not len(frames):
                continue
            if v >= len(a.rest) or a.zones[v] != "Skirt":
                raise ValueError(f"LOD changed. Recheck {subject} skirt vertex {v}")
            i, j = (a.frame(case, t, layer) for t in (sample, sample+1))
            step = norm(np.diff(a.vertices[frames][:, a.zones == "Skirt"], axis=0))
            probes[case] = dict(layer=layer, sample=sample, vertex=v,
                                step_cm=float(norm(a.vertices[j, v]-a.vertices[i, v])),
                                skirt_max_cm=float(step.max()), skirt_max_start=int(step.max(1).argmax()))
    return probes


def repeat_run(a, other):
    assert a.names == other.names and np.array_equal(a.rest, other.rest)
    results = {}
    for i, r in enumerate(a.frames):
        if r["layer"] not in ("full", "live", "raw"):
            continue
        key = (r["case"], int(r["sample"]), r["layer"])
        j = other.labels[key]
        mm = norm(a.vertices[i]-other.vertices[j])*10.
        group = r["layer"]
        entry = results.setdefault(group, {"matches": 0, "peak_mm": 0., "bone_mm": 0.})
        entry["matches"] += 1
        if float(mm.max()) > entry["peak_mm"]:
            entry.update(peak_mm=float(mm.max()), worst=key, vertex=int(mm.argmax()))
        entry["bone_mm"] = max(entry["bone_mm"], float(norm(a.bones[i, :, :3]-other.bones[j, :, :3]).max()*10.))
        # A quaternion and its negation represent the same rotation.
        q, r = a.bones[i, :, 3:7], other.bones[j, :, 3:7]
        delta = float(np.minimum(norm(q-r), norm(q+r)).max())
        entry["bone_deg"] = max(entry.get("bone_deg", 0.), float(np.degrees(4*np.arcsin(min(1., delta*.5)))))
    return results


def inspect(args):
    for subject in ("Sphene", "Yshtola"):
        a = Samples(args.samples / subject)
        out = args.out / subject
        out.mkdir(parents=True, exist_ok=True)
        report = {"subject": subject, "samples": len(a.frames), "anatomy": anatomy(a, out)}
        if args.reference:
            report["mapping"] = correspondence(a, args.reference/(subject+".npz"), out)
        report["contact"] = layers(a, out)
        report["sweeps"] = sweeps(a, out)
        report["motion"] = motion(a, out)
        report["review"] = review_probes(a, subject)
        if args.repeat:
            report["repeat"] = repeat_run(a, Samples(args.repeat/subject))
        with (out/"metrics.json").open("w", encoding="utf-8") as stream:
            json.dump(report, stream, ensure_ascii=False, allow_nan=False, indent=2)
        print(subject, report["anatomy"], "release", report["contact"].get("release", "no pose samples"))
        if "repeat" in report:
            print(report["repeat"])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--samples", required=True, type=Path)
    parser.add_argument("--out", required=True, type=Path)
    parser.add_argument("--reference", type=Path, help="Folder of extract_reference.py NPZs")
    parser.add_argument("--repeat", type=Path, help="Second saved sample set after reopening")
    inspect(parser.parse_args())
