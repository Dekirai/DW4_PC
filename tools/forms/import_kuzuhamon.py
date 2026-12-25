"""Bake a local chr566 FBX and its textures into a DW4FORM1 file."""

import argparse
from collections import defaultdict
from io import BytesIO
from pathlib import Path
import re
import struct
import tempfile
import zlib

import numpy as np
from PIL import Image

from fbx import Reader, require
from weapon_motion import add_weapon_takes


TICKS = 46_186_158_000
TAKES = {"ba01", "ba02", "bb01", "bd01", "bd02", "bd03",
         "bg01", "bn01", "br01", "bs01", "bv01", "fe01"}
VERTEX = np.dtype([("xyz", "<3f"), ("normal", "<3f"), ("uv", "<2f"),
                   ("weight", "<2f"), ("bone", "<2I")])


def read_file(path, limit):
    with path.open("rb") as source:
        data = source.read(limit + 1)
    require(0 < len(data) <= limit, f"Empty or oversized input: {path.name}")
    return data


def texture(path):
    data = read_file(path, 8 << 20)
    with Image.open(BytesIO(data), formats=["PNG"]) as image:
        require(max(image.size) <= 2048 and image.mode in ("RGB", "RGBA"),
                "Expected RGB or RGBA PNG up to 2048 pixels per side")
        image.verify()
    with Image.open(BytesIO(data), formats=["PNG"]) as image:
        image.load()
    return data


def array(node, key, kind="f"):
    value = node.value(key)
    require(isinstance(value, np.ndarray) and value.dtype.kind == kind
            and value.size and np.isfinite(value).all(), f"Invalid {key} array")
    return value


def vertices(geometry):
    positions = array(geometry, "Vertices").reshape(-1, 3)
    require(0 < len(positions) <= 100_000, "Invalid vertex count")
    out = np.zeros(len(positions), dtype=VERTEX)
    out["xyz"] = positions
    for layer, key, field, width in [("Normal", "Normals", "normal", 3), ("UV", "UV", "uv", 2)]:
        node = geometry.one("LayerElement" + layer)
        require(node.value("MappingInformationType") == "ByVertice"
                and node.value("ReferenceInformationType") == "Direct",
                f"Expected direct per-vertex {key}")
        values = array(node, key).reshape(-1, width)
        require(len(values) == len(out), f"Invalid {key} count")
        out[field] = values
    lengths = np.linalg.norm(out["normal"], axis=1)
    require(np.all(lengths > 1e-6), "Invalid normal")
    out["normal"] /= lengths[:, None]
    out["uv"][:, 1] = 1 - out["uv"][:, 1]
    return out


def parts(geometry, mesh, weapon):
    raw = array(geometry, "PolygonVertexIndex", "i")
    require(len(raw) <= 600_000, "Too many triangles")
    faces = raw.reshape(-1, 3).copy()
    require((faces[:, :2] >= 0).all() and (faces[:, 2] < 0).all(),
            "Expected triangulated geometry")
    faces[:, 2] = ~faces[:, 2]
    require(faces.max() < len(mesh), "Invalid triangle index")
    layer = geometry.one("LayerElementMaterial")
    material = array(layer, "Materials", "i")
    require(layer.value("MappingInformationType") == "ByPolygon"
            and layer.value("ReferenceInformationType") == "IndexToDirect"
            and len(material) == len(faces) and set(material) == {0, 1},
            "Expected two materials mapped per triangle")
    rigid = ((mesh["bone"][:, 0] == weapon) & (mesh["weight"][:, 1] == 0))
    staff = rigid[faces].all(axis=1)
    require(staff.any() and not staff.all(), "Expected distinct staff and body triangles")
    for flag in (0, 1):
        for index in (0, 1):
            group = faces[(staff == flag) & (material == index)]
            if group.size:
                used, remap = np.unique(group.ravel(), return_inverse=True)
                yield flag, index, mesh[used], remap.astype("<u4")


def rotations(degrees):
    # FBX XYZ Euler rotation, applied to column vectors.
    angles = np.deg2rad(degrees.T)
    a, b, c = np.cos(angles)
    x, y, z = np.sin(angles)
    return np.array([[c*b, c*y*x-z*a, c*y*a+z*x],
                     [z*b, z*y*x+c*a, z*y*a-c*x],
                     [-y, b*x, b*a]]).transpose(2, 0, 1)


class Scene:
    def __init__(self, root):
        objects = root.one("Objects")
        self.geometry = objects.one("Geometry")
        self.stacks = objects.all("AnimationStack")
        require(len(self.stacks) <= 64, "Too many animation stacks")
        lookup = {o.fields[0]: o for o in objects.children}
        require(len(lookup) == len(objects.children), "Duplicate object ID")
        self.down = defaultdict(list)
        self.up = defaultdict(list)
        for link in root.one("Connections").all("C"):
            kind, child, parent, *attr = link.fields
            require((kind == "OO" and not attr) or (kind == "OP" and len(attr) == 1),
                    "Unsupported FBX connection type")
            if parent:
                self.down[parent].append((lookup[child], attr))
                self.up[child].append((lookup[parent], attr))
        models = objects.all("Model")
        self.bones = {m.label: m for m in models if m.fields[2] == "LimbNode"}
        require(0 < len(self.bones) <= 256 and len(self.bones) + 1 == len(models),
                "Expected one skeleton with unique joint names and one mesh")
        model, = [m for m in models if m.fields[2] == "Mesh"]
        materials = [m.label for m, _ in self.down[model.fields[0]] if m.name == "Material"]
        require(materials == ["chr566a01", "chr566a02"], "Unexpected material order")
        self.defaults = {}
        self.parents = {}
        for name, bone in self.bones.items():
            props = {p.fields[0]: p.fields[4:] for p in bone.one("Properties70").all("P")}
            require(props.get("RotationOrder", [0]) == [0] and
                    not {"PreRotation", "PostRotation", "RotationPivot", "ScalingPivot"} & props.keys(),
                    "Unsupported bone rotation or pivot")
            self.defaults[name] = props
            parents = [n.label for n, _ in self.up[bone.fields[0]] if n.name == "Model"]
            require(len(parents) <= 1, "Multiple bone parents")
            self.parents[name] = parents[0] if parents else None

    def skin(self, mesh):
        skin, = [s for s, _ in self.down[self.geometry.fields[0]] if s.name == "Deformer"]
        clusters = self.down[skin.fields[0]]
        require(0 < len(clusters) <= 128, "Invalid skin size")
        names, offsets = [], []
        slots = np.zeros(len(mesh), dtype=int)
        for index, (cluster, _) in enumerate(clusters):
            joint, = [n for n, _ in self.down[cluster.fields[0]] if n.name == "Model"]
            require(joint.label in self.bones and joint.label not in names, "Invalid skin joint")
            names.append(joint.label)
            ids = array(cluster, "Indexes", "i")
            weights = array(cluster, "Weights")
            require(ids.min() >= 0 and ids.max() < len(mesh) and len(ids) == len(weights)
                    and len(np.unique(ids)) == len(ids) and weights.min() > 0
                    and slots[ids].max() < 2, "Invalid skin influences")
            mesh["weight"][ids, slots[ids]] = weights
            mesh["bone"][ids, slots[ids]] = index
            slots[ids] += 1
            # In this export Transform is already inverse(joint bind) @ mesh bind.
            # Check this against TransformLink before baking it into every sample.
            offset = array(cluster, "Transform").reshape(4, 4).T
            link = array(cluster, "TransformLink").reshape(4, 4).T
            for matrix in (offset, link):
                require(np.allclose(matrix[3], [0, 0, 0, 1]) and
                        abs(np.linalg.det(matrix[:3, :3])) > 1e-10, "Invalid bind matrix")
            if not offsets:
                mesh_bind = link @ offset
            require(np.allclose(link @ offset, mesh_bind, atol=1e-5), "Inconsistent bind pose")
            offsets.append(offset)
        total = mesh["weight"].sum(axis=1)
        require(np.allclose(total, 1.0, atol=1e-4), "Unweighted or invalid vertex")
        mesh["weight"] /= total[:, None]
        return names, np.stack(offsets)

    def curves(self, stack):
        result = {}
        layers = self.down[stack.fields[0]]
        require(len(layers) <= 1, "Blending animation layers is unsupported")
        for layer, _ in layers:
            nodes = self.down[layer.fields[0]]
            require(layer.name == "AnimationLayer" and len(nodes) <= len(self.bones) * 3,
                    "Invalid animation layer")
            for node, _ in nodes:
                model, prop = next(((p, a) for p, a in self.up[node.fields[0]]
                                    if p.name == "Model"), (None, []))
                require(node.name == "AnimationCurveNode" and model and model.label in self.bones
                        and prop and prop[0] in {"Lcl Translation", "Lcl Rotation", "Lcl Scaling"},
                        "Invalid animation target")
                for curve, axis in self.down[node.fields[0]]:
                    require(curve.name == "AnimationCurve" and axis and axis[0] in {"d|X", "d|Y", "d|Z"},
                            "Invalid curve axis")
                    key = (model.label, prop[0], axis[0][-1])
                    time = array(curve, "KeyTime", "i")
                    values = array(curve, "KeyValueFloat")
                    require(key not in result and len(time) == len(values)
                            and (time[1:] > time[:-1]).all(), "Invalid animation keys")
                    result[key] = time, values
        return result

    def evaluate(self, keys, time, names, offsets):
        poses, visiting = {}, set()

        def world(name):
            if name in poses:
                return poses[name]
            require(name not in visiting, "Cycle in bone hierarchy")
            visiting.add(name)

            def sample(prop, default=0.0):
                values = self.defaults[name].get(prop, [default] * 3)
                result = np.empty((len(time), 3))
                for i, axis in enumerate("XYZ"):
                    curve = keys.get((name, prop, axis))
                    result[:, i] = np.interp(time, *curve) if curve else values[i]
                return result

            pose = np.zeros((len(time), 4, 4))
            pose[:, 3, 3] = 1
            pose[:, :3, 3] = sample("Lcl Translation")
            pose[:, :3, :3] = rotations(sample("Lcl Rotation")) * sample("Lcl Scaling", 1)[:, None, :]
            if self.parents[name]:
                pose = world(self.parents[name]) @ pose
            visiting.remove(name)
            poses[name] = pose
            return pose

        skin = np.stack([world(name) for name in names], axis=1) @ offsets
        root = world("J_root")
        for axis in (0, 2):
            skin[:, :, axis, 3] -= root[:, None, axis, 3]
        return skin[:, :, :3]

    def clips(self, names, offsets):
        clips = {}
        budget = 32 << 20
        for stack in self.stacks:
            keys = self.curves(stack)
            if not keys:
                continue
            match = re.fullmatch(r"chr\d+_([a-z0-9]{1,7})_rd", stack.label)
            require(match and match[1] in TAKES and match[1] not in clips, "Invalid take name")
            start = min(int(t[0]) for t, _ in keys.values())
            stop = max(int(t[-1]) for t, _ in keys.values())
            duration = (stop - start) / TICKS
            frames = 1 + round(duration * 30)
            budget -= frames * len(names) * 12 * 8
            require(2 <= frames <= 901 and budget >= 0, "Excessive or empty animation")
            samples = self.evaluate(keys, np.linspace(start, stop, frames), names, offsets)
            clips[match[1]] = duration, samples
        require(TAKES == clips.keys(), f"Missing takes: {sorted(TAKES - clips.keys())}")
        return clips


def standing_height(parts, pose):
    ys = []
    for staff, _, mesh, _ in parts:
        if not staff:
            matrices = pose[mesh["bone"], 1]
            points = np.column_stack((mesh["xyz"], np.ones(len(mesh))))
            ys.append(np.einsum("vik,vk,vi->v", matrices, points, mesh["weight"]))
    y = np.concatenate(ys)
    require(np.ptp(y) > 1e-6, "Invalid standing pose")
    return y.min(), np.ptp(y)


def convert(source, output, height):
    with np.errstate(over="raise", invalid="raise", divide="raise"):
        scene = Scene(Reader(read_file(source / "chr566.fbx", 32 << 20)).parse())
        mesh = vertices(scene.geometry)
        names, offsets = scene.skin(mesh)
        require(len(names) > 40 and names[25] == "J_wrist_l" and names[40] == "J_weapon"
                and np.allclose(np.linalg.inv(offsets[40])[:3, 3], [-.07518, .14437, -.00112], atol=1e-5),
                "Unexpected grip layout for the Kuzuhamon weapon sockets")
        groups = list(parts(scene.geometry, mesh, names.index("J_weapon")))
        clips = scene.clips(names, offsets)
        floor, size = standing_height(groups, clips["bn01"][1][0])
        require(len(names) == 59, "Unexpected socket indices")
        names.extend(add_weapon_takes(clips, names, offsets))
        textures = [texture(source / f"chr566a0{i}.png") for i in [1, 2]]
        require(0.1 <= height <= 50, "Invalid height")
        output.parent.mkdir(exist_ok=True, parents=True)
        with tempfile.TemporaryDirectory(dir=output.parent) as temp:
            path = Path(temp) / "form"
            with path.open("wb") as file:
                file.write(struct.pack("<8s4I", b"DW4FORM1", 16, len(names), len(groups), len(clips)))
                for flag, index, points, indices in groups:
                    file.write(struct.pack("<4I", flag, index, len(points), len(indices)))
                    file.write(points.tobytes())
                    file.write(indices.tobytes())
                for png in textures:
                    file.write(struct.pack("<I", len(png)))
                    file.write(png)
                for name, (duration, samples) in clips.items():
                    samples[:, :, 1, 3] -= floor
                    samples *= height / size
                    require(np.isfinite(samples).all(), "Invalid animation matrix")
                    file.write(struct.pack("<8sIf", name.encode("ascii"), len(samples), duration))
                    file.write(samples.astype("<f4").tobytes())
            path.replace(output)
    print(f"{output}: {len(names)} joints, {len(groups)} parts, {len(clips)} clips")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, help="directory containing chr566.fbx and its two PNGs")
    parser.add_argument("output", type=Path, help="destination kuzuhamon.dw4form")
    # Match the mean visible height of WereGarurumon's idle, see docs/EXTRA_DIGIMON.md.
    parser.add_argument("--height", type=float, default=13.965, help="standing height in game units")
    args = parser.parse_args()
    try:
        require(args.output.suffix == ".dw4form", "Use a .dw4form destination")
        convert(args.source, args.output, args.height)
    except (OSError, ValueError, TypeError, KeyError, IndexError, AttributeError, SyntaxError,
            FloatingPointError, zlib.error, Image.DecompressionBombError) as error:
        parser.error(str(error))


if __name__ == "__main__":
    main()
