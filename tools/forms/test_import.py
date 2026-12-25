"""Asset-free tests for binary FBX validation and model-space baking."""

import struct
import unittest
import zlib

import numpy as np

from fbx import Node, Reader
from import_kuzuhamon import Scene, VERTEX, parts, standing_height, vertices
from weapon_motion import directions, swing


HEADER = b"Kaydara FBX Binary  \0\x1a\0" + struct.pack("<I", 7500)


def binary_array(count, encoding, data):
    field = b"i" + struct.pack("<III", count, encoding, len(data)) + data
    end = len(HEADER) + 25 + 4 + len(field)
    return HEADER + struct.pack("<QQQB", end, 1, len(field), 4) + b"Ints" + field + bytes(25)


def field(key, value):
    return Node(key, [value], [])


def layer(name, key, values, mapping="ByVertice", reference="Direct"):
    return Node("LayerElement" + name, [], [
        field("MappingInformationType", mapping),
        field("ReferenceInformationType", reference),
        field(key, np.asarray(values)),
    ])


def geometry():
    return Node("Geometry", [], [
        field("Vertices", np.array([0., 0, 0, 1, 0, 0, 1, 2, 0, 0, 50, 0])),
        layer("Normal", "Normals", [0., 2., 0.] * 4),
        layer("UV", "UV", [0., 0.25] * 4),
        layer("Material", "Materials", [0, 1], "ByPolygon", "IndexToDirect"),
        field("PolygonVertexIndex", np.array([0, 1, ~2, 1, 2, ~3], dtype="<i4")),
    ])


class ReaderTests(unittest.TestCase):
    def test_integer_array(self):
        data = struct.pack("<ii", 123, -1)
        for encoding, raw in [(0, data), (1, zlib.compress(data))]:
            root = Reader(binary_array(2, encoding, raw)).parse()
            np.testing.assert_array_equal(root.value("Ints"), [123, -1])

    def test_bad_ranges(self):
        good = binary_array(1, 0, bytes(4))
        for invalid in [b"", good[:-26], good[:-25], good[:27] + bytes([255]) * 8 + good[35:],
                        binary_array(1, 0, bytes(3)), binary_array(2**30, 0, b""),
                        binary_array(1, 1, zlib.compress(bytes(4096))),
                        binary_array(1, 1, zlib.compress(bytes(4))[:-1]),
                        binary_array(1, 2, bytes(4))]:
            with self.subTest(length=len(invalid)), self.assertRaises(ValueError):
                Reader(invalid).parse()


class BakingTests(unittest.TestCase):
    def test_groups_and_standing_height(self):
        g = geometry()
        mesh = vertices(g)
        self.assertEqual(VERTEX.itemsize, struct.calcsize("<10fII"))
        np.testing.assert_allclose(mesh["uv"][0], [0, 0.75])
        np.testing.assert_allclose(mesh["normal"][0], [0, 1, 0])
        mesh["weight"][:, 0] = 1
        mesh["bone"][1:, 0] = 1
        groups = list(parts(g, mesh, 1))
        self.assertEqual([(flag, tex) for flag, tex, _, _ in groups], [(0, 0), (1, 1)])
        np.testing.assert_array_equal(groups[1][3], [0, 1, 2])
        pose = np.stack([np.eye(4)[:3]] * 2)
        pose[:, 1, 3] = 1.5
        self.assertEqual(standing_height(groups, pose), (1.5, 2))

    def test_bad_triangle(self):
        for index in [0, ~4]:
            g = geometry()
            g.value("PolygonVertexIndex")[2] = index
            with self.assertRaisesRegex(ValueError, "triangulated|triangle index"):
                list(parts(g, vertices(g), 1))

    def test_animated_hierarchy(self):
        scene = Scene.__new__(Scene)
        scene.parents = {"J_root": None, "hand": "J_root"}
        scene.defaults = {"J_root": {"Lcl Translation": [5, 2, 7]},
                          "hand": {"Lcl Translation": [1, 0, 0]}}
        keys = {("hand", "Lcl Rotation", "Z"): ([0, 2], [0, 180]),
                ("J_root", "Lcl Translation", "X"): ([0, 2], [5, 10])}
        offset = np.eye(4)
        offset[0, 3] = -1
        poses = scene.evaluate(keys, np.arange(3), ["hand"], offset[None])
        actual = poses[:, 0] @ np.array([2, 0, 0, 1])
        np.testing.assert_allclose(actual, [[2, 2, 0], [1, 3, 0], [0, 2, 0]], atol=1e-7)
        scene.parents["J_root"] = "hand"
        with self.assertRaises(ValueError):
            scene.evaluate(keys, np.arange(3), ["hand"], offset[None])


class WeaponMotionTests(unittest.TestCase):
    def test_swing_preserves_length_even_at_half_turn(self):
        before = np.array([[1., 0, 0], [1., 0, 0], [0, 1., 0]])
        after = np.array([[0, -1., 0], [-1., 0, 0], [0, 1., 0]])
        rotation = swing(before, after)
        np.testing.assert_allclose((rotation @ before[:, :, None])[:, :, 0], after)
        np.testing.assert_allclose(np.linalg.det(rotation), np.ones(3))

    def test_guards_and_attacks(self):
        t = np.linspace(0, 1, 101)
        guards = []
        for skill in range(6):
            idle = directions(skill, False, "i", t)
            guards.append(idle[0])
            for action in "irab":
                v = directions(skill, False, action, t)
                np.testing.assert_allclose(np.linalg.norm(v, axis=-1), 1)
                if action in "ir":
                    np.testing.assert_allclose(v[0], v[-1], atol=1e-8)
                else:
                    # The leading hand changes on the second strike.
                    lead = action == "b"
                    guard = directions(skill, lead, "i", t)
                    contact = directions(skill, lead, action, t)
                    self.assertGreater(np.linalg.norm(contact[45]-guard[45]), .4)
                    np.testing.assert_allclose(v[-1], idle[-1], atol=1e-8)
        for i, a in enumerate(guards):
            for b in guards[:i]:
                self.assertGreater(np.linalg.norm(a-b), .3)

    def test_muzzle_and_recoil(self):
        times = np.array([16/37, .52])
        fire = directions(4, False, "a", times)
        other = directions(4, True, "a", times)
        np.testing.assert_allclose(fire[0, 2], [0, 0, 1], atol=1e-8)
        np.testing.assert_allclose(other[0, 2], fire[0, 2])
        self.assertGreater(fire[1, 2, 1], .2)

    def test_paired_contact_ticks(self):
        for skill, duration, first, second in [(0,44,17,27), (1,32,11,20), (2,27,7,17),
                                                (3,32,11,20), (5,43,17,28)]:
            times = np.array([first, second]) / duration
            right = directions(skill, False, "a", times)
            left = directions(skill, True, "a", times)
            np.testing.assert_allclose(right[0, 2, 1:], left[1, 2, 1:], atol=.01)
            self.assertGreater(np.linalg.norm(left[0]-left[1]), .35)


if __name__ == "__main__":
    unittest.main()
