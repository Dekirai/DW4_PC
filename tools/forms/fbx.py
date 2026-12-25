"""Bounded reader for the binary FBX 7500 subset used by the form importer."""

from dataclasses import dataclass
import struct
import zlib

import numpy as np


def require(condition, message):
    if not condition:
        raise ValueError(message)


@dataclass(slots=True)
class Node:
    name: str
    fields: list
    children: list

    def all(self, name):
        return [n for n in self.children if n.name == name]

    def one(self, name):
        matches = self.all(name)
        require(len(matches) == 1, f"Expected one {name} in {self.name}")
        return matches[0]

    def value(self, name):
        fields = self.one(name).fields
        require(len(fields) == 1, f"Expected a single {name} property")
        return fields[0]

    @property
    def label(self):
        return self.fields[1].split("\0\1", 1)[0]


class Reader:
    def __init__(self, data):
        self.data = memoryview(data)
        self.offset = 0
        self.nodes = 200_000
        self.fields = 500_000
        self.array_bytes = 64 << 20

    def take(self, size, end):
        start = self.offset
        require(start + size <= end, "FBX field exceeds enclosing record")
        self.offset += size
        return self.data[start:self.offset]

    def unpack(self, fmt, end):
        record = struct.Struct("<" + fmt)
        return record.unpack(self.take(record.size, end))

    def field(self, end):
        tag = bytes(self.take(1, end)).decode("ascii")
        if tag in "YCILDF":
            fmt = dict(Y="h", C="?", I="i", L="q", D="d", F="f")[tag]
            return self.unpack(fmt, end)[0]
        if tag in "SR":
            raw = self.take(self.unpack("I", end)[0], end)
            return bytes(raw).decode("utf-8", "replace") if tag == "S" else raw
        require(tag in "fdlibc", f"Unsupported FBX field {tag!r}")
        count, encoding, length = self.unpack("III", end)
        dtype = np.dtype("<" + {"l": "q", "c": "B"}.get(tag, tag))
        size = count * dtype.itemsize
        self.array_bytes -= size
        require(self.array_bytes >= 0, "FBX arrays exceed size limit")
        raw = self.take(length, end)
        if encoding == 1:
            stream = zlib.decompressobj()
            raw = stream.decompress(raw, size + 1)
            require(stream.eof and not stream.unused_data, "Invalid compressed array")
        else:
            require(encoding == 0, "Unsupported array encoding")
        require(len(raw) == size, "Incorrect FBX array size")
        return np.frombuffer(raw, dtype=dtype)

    def tree(self, end, depth=0):
        require(depth < 40, "Excessive FBX nesting")
        nodes = []
        while self.offset < end:
            finish, count, size, length = self.unpack("QQQB", end)
            if finish == 0:
                # The root terminator precedes an opaque footer.
                require(count == size == length == 0 and (depth == 0 or self.offset == end),
                        "Misplaced FBX terminator")
                break
            self.nodes -= 1
            self.fields -= count
            require(self.nodes >= 0 and self.fields >= 0, "Too many FBX records")
            require(self.offset + length + size <= finish <= end, "Invalid FBX node range")
            name = bytes(self.take(length, finish)).decode("utf-8")
            fields_end = self.offset + size
            fields = [self.field(fields_end) for _ in range(count)]
            require(self.offset == fields_end, "FBX property length mismatch")
            nodes.append(Node(name, fields, self.tree(finish, depth + 1)))
        else:
            require(depth > 0, "Missing FBX root terminator")
        return nodes

    def parse(self):
        end = len(self.data)
        require(bytes(self.take(23, end)) == b"Kaydara FBX Binary  \0\x1a\0"
                and self.unpack("I", end)[0] == 7500, "Expected binary FBX 7500")
        return Node("Root", [], self.tree(end))
