"""Golden vectors for the MSL math routines: runs the DOL's own instructions.

    py tools/msl_golden.py DOL FUNCTION COUNT [SEED]   -> lines "x y result" (hex bit patterns)
    py tools/msl_golden.py DOL --check FILE            -> runs every "name x y" line of FILE

A small interpreter for the PowerPC (Gekko) integer and floating point
instructions the MSL math library of Digimon World 4 (GDJEB2, main.dol from
the player's own disc) uses, __kernel_rem_pio2's table reduction of the
largest arguments included (stmw / lmw, CTR loops, integer division). Every floating point instruction rounds its exact
result once (fmadd and friends through math.fma, Python 3.13), as the Gekko
does in double precision and as Dolphin models it. The vectors it prints are
results of the original code, so `src/msl_math.cpp` (a transcription) can be
checked against them (`tests/msl_math_tests.cpp` keeps a selection).

Needs capstone (`pip install capstone`) for the decoding.
"""
import math
import random
import struct
import sys

import capstone

R2 = 0x8056E220   # SDA2 base, __init_registers 8000539C
R13 = 0x80564F00  # SDA base
STACK_TOP = 0x817F0000
RETURN = 0xDEAD0000

FUNCTIONS = {
    # name: (address, argument count)
    "sin": (0x800A2AE4, 1), "cos": (0x800A257C, 1), "tan": (0x800A2BBC, 1),
    "asin": (0x800A2C54, 1), "acos": (0x800A2C34, 1), "atan": (0x800A21F8, 1),
    "atan2": (0x800A2C74, 2), "exp": (0x800A2C94, 1), "log": (0x800A2CD4, 1),
    "log10": (0x800A2CF4, 1), "pow": (0x800A2D14, 2), "sqrt": (0x800A2D34, 1),
}


def d2b(x):
    return struct.unpack(">Q", struct.pack(">d", x))[0]


def b2d(b):
    return struct.unpack(">d", struct.pack(">Q", b & 0xFFFFFFFFFFFFFFFF))[0]


def s32(v):
    v &= 0xFFFFFFFF
    return v - (1 << 32) if v & 0x80000000 else v


class Memory:
    def __init__(self, dol_bytes):
        self.dol = dol_bytes
        offs = struct.unpack(">18I", dol_bytes[0:72])
        addrs = struct.unpack(">18I", dol_bytes[72:144])
        sizes = struct.unpack(">18I", dol_bytes[144:216])
        self.sections = [(a, s, o) for o, a, s in zip(offs, addrs, sizes) if s]
        self.overlay = {}

    def byte(self, addr):
        if addr in self.overlay:
            return self.overlay[addr]
        for a, s, o in self.sections:
            if a <= addr < a + s:
                return self.dol[o + addr - a]
        return 0

    def read(self, addr, n):
        return bytes(self.byte(addr + i) for i in range(n))

    def write(self, addr, data):
        for i, v in enumerate(data):
            self.overlay[addr + i] = v

    def u32(self, addr):
        return struct.unpack(">I", self.read(addr, 4))[0]

    def put32(self, addr, v):
        self.write(addr, struct.pack(">I", v & 0xFFFFFFFF))

    def f64(self, addr):
        return struct.unpack(">d", self.read(addr, 8))[0]

    def put64(self, addr, x):
        self.write(addr, struct.pack(">d", x))


def fdiv(a, b):
    try:
        return a / b
    except ZeroDivisionError:
        if a != a or a == 0:
            return math.nan
        neg = (math.copysign(1.0, a) < 0) != (math.copysign(1.0, b) < 0)
        return -math.inf if neg else math.inf


def fma(a, c, b):
    try:
        return math.fma(a, c, b)
    except (OverflowError, ValueError):
        return a * c + b  # only reached for overflow / invalid; the vectors avoid them


class Cpu:
    def __init__(self, mem):
        self.mem = mem
        self.md = capstone.Cs(capstone.CS_ARCH_PPC, capstone.CS_MODE_32 | capstone.CS_MODE_BIG_ENDIAN | getattr(capstone, "CS_MODE_PS", 0))
        self.cache = {}
        self.steps = 0

    def decode(self, pc):
        hit = self.cache.get(pc)
        if hit:
            return hit
        word = self.mem.u32(pc)
        # fcmpo (63/32) is not decoded by capstone's PPC mode: by hand.
        if (word >> 26) == 63 and ((word >> 1) & 0x3FF) == 32:
            hit = ("fcmpo", ["cr%d" % ((word >> 23) & 7), "f%d" % ((word >> 16) & 31), "f%d" % ((word >> 11) & 31)])
        else:
            insn = next(self.md.disasm(struct.pack(">I", word), pc), None)
            if insn is None:
                raise RuntimeError("cannot decode %08x at %08x" % (word, pc))
            ops = [o.strip() for o in insn.op_str.split(",")] if insn.op_str else []
            hit = (insn.mnemonic, ops)
        self.cache[pc] = hit
        return hit

    def reg(self, s):
        return int(s[1:])

    def imm(self, s):
        return int(s, 0)

    def mem_op(self, s):
        off, base = s[:-1].split("(")
        return (s32(self.r[self.reg(base)]) + int(off, 0)) & 0xFFFFFFFF

    def setcr(self, field, a, b, signed=True):
        if signed:
            a, b = s32(a), s32(b)
        else:
            a &= 0xFFFFFFFF
            b &= 0xFFFFFFFF
        self.cr[field] = 8 if a < b else 4 if a > b else 2

    def setcr0(self, v):
        self.setcr(0, v, 0)

    def fcmp(self, field, a, b):
        if a != a or b != b:
            self.cr[field] = 1
        else:
            self.cr[field] = 8 if a < b else 4 if a > b else 2

    def crbit(self, name):
        # cr0lt / cr1eq / 4*cr1+eq style names
        names = {"lt": 0, "gt": 1, "eq": 2, "so": 3, "un": 3}
        field = int(name[2]) if name.startswith("cr") else 0
        return field, names[name[-2:]]

    def call(self, addr, args):
        self.r = [0] * 32
        self.f = [0.0] * 32
        self.cr = [0] * 8
        self.ca = 0
        self.ctr = 0
        self.r[1] = STACK_TOP
        self.r[2] = R2
        self.r[13] = R13
        for i, a in enumerate(args):
            self.f[1 + i] = a
        self.lr = RETURN
        pc = addr
        while pc != RETURN:
            pc = self.step(pc)
            self.steps += 1
            if self.steps > 50_000_000:
                raise RuntimeError("runaway")
        return self.f[1]

    def branch_taken(self, mn, ops):
        cond = mn.rstrip("+-")
        field = 0
        if ops and ops[0].startswith("cr") and len(ops) > 1:
            field = int(ops[0][2])
        bits = self.cr[field]
        lt, gt, eq, so = bits & 8, bits & 4, bits & 2, bits & 1
        return {
            "blt": lt, "bgt": gt, "beq": eq, "bne": not eq, "bge": not lt, "ble": not gt,
            "bso": so, "bns": not so, "bun": so, "bnu": not so,
        }[cond[:3] if cond[:3] in ("blt", "bgt", "beq", "bne", "bge", "ble", "bso", "bns", "bun", "bnu") else cond]

    def step(self, pc):
        mn, ops = self.decode(pc)
        r, f, m = self.r, self.f, self.mem
        nxt = pc + 4
        rec = mn.endswith(".")
        base = mn.rstrip(".")
        R = lambda i: r[self.reg(ops[i])]
        F = lambda i: f[self.reg(ops[i])]
        def setr(v):
            r[self.reg(ops[0])] = v & 0xFFFFFFFF
            if rec:
                self.setcr0(v & 0xFFFFFFFF)
        if base == "li":
            setr(self.imm(ops[1]))
        elif base == "lis":
            setr(self.imm(ops[1]) << 16)
        elif base == "addi":
            setr(s32(R(1)) + self.imm(ops[2]))
        elif base == "addis":
            setr(s32(R(1)) + (self.imm(ops[2]) << 16))
        elif base == "addic":
            v = (R(1) & 0xFFFFFFFF) + (self.imm(ops[2]) & 0xFFFFFFFF)
            self.ca = v >> 32
            setr(v)
        elif base == "add":
            setr(R(1) + R(2))
        elif base == "addc":
            v = (R(1) & 0xFFFFFFFF) + (R(2) & 0xFFFFFFFF)
            self.ca = v >> 32
            setr(v)
        elif base == "adde":
            v = (R(1) & 0xFFFFFFFF) + (R(2) & 0xFFFFFFFF) + self.ca
            self.ca = v >> 32
            setr(v)
        elif base == "addze":
            v = (R(1) & 0xFFFFFFFF) + self.ca
            self.ca = v >> 32
            setr(v)
        elif base == "subf":
            setr(R(2) - R(1))
        elif base == "subfc":
            v = (R(2) & 0xFFFFFFFF) + ((~R(1)) & 0xFFFFFFFF) + 1
            self.ca = v >> 32
            setr(v)
        elif base == "subfe":
            v = (R(2) & 0xFFFFFFFF) + ((~R(1)) & 0xFFFFFFFF) + self.ca
            self.ca = v >> 32
            setr(v)
        elif base == "subfic":
            v = (self.imm(ops[2]) & 0xFFFFFFFF) + ((~R(1)) & 0xFFFFFFFF) + 1
            self.ca = v >> 32
            setr(v)
        elif base == "neg":
            setr(-s32(R(1)))
        elif base == "mullw":
            setr(s32(R(1)) * s32(R(2)))
        elif base == "mr":
            setr(R(1))
        elif base == "or":
            setr(R(1) | R(2))
        elif base == "and":
            setr(R(1) & R(2))
        elif base == "andc":
            setr(R(1) & ~R(2))
        elif base == "xor":
            setr(R(1) ^ R(2))
        elif base == "nor":
            setr(~(R(1) | R(2)))
        elif base == "not":
            setr(~R(1))
        elif base == "ori":
            setr(R(1) | self.imm(ops[2]))
        elif base == "oris":
            setr(R(1) | (self.imm(ops[2]) << 16))
        elif base == "xori":
            setr(R(1) ^ self.imm(ops[2]))
        elif base == "xoris":
            setr(R(1) ^ (self.imm(ops[2]) << 16))
        elif base == "andi":
            r[self.reg(ops[0])] = R(1) & self.imm(ops[2])
            self.setcr0(r[self.reg(ops[0])])
        elif base == "andis":
            r[self.reg(ops[0])] = R(1) & (self.imm(ops[2]) << 16)
            self.setcr0(r[self.reg(ops[0])])
        elif base in ("rlwinm", "rlwimi", "clrlwi", "slwi", "srwi", "rotlwi", "clrrwi"):
            src = R(1) & 0xFFFFFFFF
            if base == "clrlwi":
                sh, mb, me = 0, self.imm(ops[2]), 31
            elif base == "clrrwi":
                sh, mb, me = 0, 0, 31 - self.imm(ops[2])
            elif base == "slwi":
                n = self.imm(ops[2]); sh, mb, me = n, 0, 31 - n
            elif base == "srwi":
                n = self.imm(ops[2]); sh, mb, me = (32 - n) & 31, n, 31
            elif base == "rotlwi":
                sh, mb, me = self.imm(ops[2]), 0, 31
            else:
                sh, mb, me = self.imm(ops[2]), self.imm(ops[3]), self.imm(ops[4])
            rot = ((src << sh) | (src >> (32 - sh))) & 0xFFFFFFFF if sh else src
            if mb <= me:
                mask = ((0xFFFFFFFF >> mb) & (0xFFFFFFFF << (31 - me))) & 0xFFFFFFFF
            else:
                mask = ((0xFFFFFFFF >> mb) | (0xFFFFFFFF << (31 - me))) & 0xFFFFFFFF
            if base == "rlwimi":
                setr((rot & mask) | (r[self.reg(ops[0])] & ~mask))
            else:
                setr(rot & mask)
        elif base == "slw":
            n = R(2) & 0x3F
            setr(0 if n > 31 else R(1) << n)
        elif base == "srw":
            n = R(2) & 0x3F
            setr(0 if n > 31 else (R(1) & 0xFFFFFFFF) >> n)
        elif base in ("sraw", "srawi"):
            n = (R(2) & 0x3F) if base == "sraw" else self.imm(ops[2])
            v = s32(R(1))
            res = v >> min(n, 31)
            self.ca = 1 if v < 0 and (res << min(n, 31)) != v else 0
            setr(res)
        elif base in ("extsh", "extsb"):
            bits = 16 if base == "extsh" else 8
            v = R(1) & ((1 << bits) - 1)
            setr(v - (1 << bits) if v >> (bits - 1) else v)
        elif base in ("cmpw", "cmpwi", "cmplw", "cmplwi"):
            o = ops
            field = 0
            if o[0].startswith("cr") and len(o) == 3:
                field = int(o[0][2])
                o = o[1:]
            a = r[self.reg(o[0])]
            b = self.imm(o[1]) if base.endswith("i") else r[self.reg(o[1])]
            self.setcr(field, a, b, signed=base in ("cmpw", "cmpwi"))
        elif base == "lwz":
            r[self.reg(ops[0])] = m.u32(self.mem_op(ops[1]))
        elif base == "lwzx":
            r[self.reg(ops[0])] = m.u32((R(1) + R(2)) & 0xFFFFFFFF)
        elif base == "stw":
            m.put32(self.mem_op(ops[1]), R(0))
        elif base == "stwx":
            m.put32((R(1) + R(2)) & 0xFFFFFFFF, R(0))
        elif base == "stwu":
            ea = self.mem_op(ops[1])
            m.put32(ea, R(0))
            r[self.reg(ops[1][ops[1].index("(") + 1:-1])] = ea
        elif base == "lfd":
            f[self.reg(ops[0])] = m.f64(self.mem_op(ops[1]))
        elif base == "lfdx":
            f[self.reg(ops[0])] = m.f64((R(1) + R(2)) & 0xFFFFFFFF)
        elif base == "lfs":
            f[self.reg(ops[0])] = struct.unpack(">f", m.read(self.mem_op(ops[1]), 4))[0]
        elif base == "stfd":
            m.put64(self.mem_op(ops[1]), F(0))
        elif base == "stfdx":
            m.put64((R(1) + R(2)) & 0xFFFFFFFF, F(0))
        elif base in ("psq_st", "psq_l"):
            pass  # the paired single half of f31 around the stfd / lfd that keeps its double
        elif base == "mflr":
            r[self.reg(ops[0])] = self.lr
        elif base == "mtlr":
            self.lr = R(0)
        elif base == "mfcr":
            v = 0
            for i in range(8):
                v = (v << 4) | self.cr[i]
            r[self.reg(ops[0])] = v
        elif base == "fmr":
            f[self.reg(ops[0])] = F(1)
        elif base == "fneg":
            f[self.reg(ops[0])] = -F(1)
        elif base == "fabs":
            f[self.reg(ops[0])] = abs(F(1))
        elif base == "fnabs":
            f[self.reg(ops[0])] = -abs(F(1))
        elif base == "fadd":
            f[self.reg(ops[0])] = F(1) + F(2)
        elif base == "fsub":
            f[self.reg(ops[0])] = F(1) - F(2)
        elif base == "fmul":
            f[self.reg(ops[0])] = F(1) * F(2)
        elif base == "fdiv":
            f[self.reg(ops[0])] = fdiv(F(1), F(2))
        elif base == "fmadd":
            f[self.reg(ops[0])] = fma(F(1), F(2), F(3))
        elif base == "fmsub":
            f[self.reg(ops[0])] = fma(F(1), F(2), -F(3))
        elif base == "fnmadd":
            f[self.reg(ops[0])] = -fma(F(1), F(2), F(3))
        elif base == "fnmsub":
            f[self.reg(ops[0])] = -fma(F(1), F(2), -F(3))
        elif base == "frsp":
            f[self.reg(ops[0])] = struct.unpack(">f", struct.pack(">f", F(1)))[0]
        elif base == "fctiwz":
            x = F(1)
            if x != x or x <= -2147483648.0:
                v = 0x80000000
            elif x >= 2147483647.0:
                v = 0x7FFFFFFF
            else:
                v = int(x) & 0xFFFFFFFF
            f[self.reg(ops[0])] = b2d(0xFFF8000000000000 | v)
        elif base in ("fcmpu", "fcmpo"):
            self.fcmp(int(ops[0][2]), F(1), F(2))
        elif base == "cror":
            (fd, bd), (fa, ba), (fb, bb) = (self.crbit(o) for o in ops)
            va = (self.cr[fa] >> (3 - ba)) & 1
            vb = (self.cr[fb] >> (3 - bb)) & 1
            self.cr[fd] = (self.cr[fd] & ~(1 << (3 - bd))) | ((va | vb) << (3 - bd))
        elif base == "b":
            return self.imm(ops[0])
        elif base == "bl":
            self.lr = nxt
            return self.imm(ops[0])
        elif base == "blr":
            return self.lr
        elif base.startswith("b") and base.rstrip("+-") in ("blt", "bgt", "beq", "bne", "bge", "ble", "bso", "bns", "bun", "bnu"):
            if self.branch_taken(base, ops):
                return self.imm(ops[-1])
        elif base.startswith("b") and base.rstrip("+-") in ("bltlr", "bgtlr", "beqlr", "bnelr", "bgelr", "blelr"):
            cond = base.rstrip("+-")[:-2]
            if self.branch_taken(cond, ops):
                return self.lr
        elif base == "nop":
            pass
        # (__kernel_rem_pio2's: register saves, loops, integer division.)
        elif base == "stmw":
            ea = self.mem_op(ops[1])
            for i in range(self.reg(ops[0]), 32):
                m.put32(ea, r[i])
                ea += 4
        elif base == "lmw":
            ea = self.mem_op(ops[1])
            for i in range(self.reg(ops[0]), 32):
                r[i] = m.u32(ea)
                ea += 4
        elif base == "lwzu":
            ea = self.mem_op(ops[1])
            r[self.reg(ops[0])] = m.u32(ea)
            r[self.reg(ops[1][ops[1].index("(") + 1:-1])] = ea
        elif base == "lfdu":
            ea = self.mem_op(ops[1])
            f[self.reg(ops[0])] = m.f64(ea)
            r[self.reg(ops[1][ops[1].index("(") + 1:-1])] = ea
        elif base == "stfdu":
            ea = self.mem_op(ops[1])
            m.put64(ea, F(0))
            r[self.reg(ops[1][ops[1].index("(") + 1:-1])] = ea
        elif base == "divw":
            a, b = s32(R(1)), s32(R(2))
            setr(0 if b == 0 else int(a / b))
        elif base == "divwu":
            a, b = R(1) & 0xFFFFFFFF, R(2) & 0xFFFFFFFF
            setr(0 if b == 0 else a // b)
        elif base == "mulhw":
            setr((s32(R(1)) * s32(R(2))) >> 32)
        elif base == "mulhwu":
            setr(((R(1) & 0xFFFFFFFF) * (R(2) & 0xFFFFFFFF)) >> 32)
        elif base == "mulli":
            setr(s32(R(1)) * self.imm(ops[2]))
        elif base == "cntlzw":
            v = R(1) & 0xFFFFFFFF
            setr(32 - v.bit_length())
        elif base == "mtctr":
            self.ctr = R(0) & 0xFFFFFFFF
        elif base == "mfctr":
            r[self.reg(ops[0])] = self.ctr
        elif base in ("bdnz", "bdz"):
            self.ctr = (self.ctr - 1) & 0xFFFFFFFF
            if (self.ctr != 0) == (base == "bdnz"):
                return self.imm(ops[-1])
        else:
            raise RuntimeError("unhandled %s %s at %08x" % (mn, ops, pc))
        return nxt


def load(dol_path):
    with open(dol_path, "rb") as fh:
        return Cpu(Memory(fh.read()))


def inputs(name, count, rng):
    """Arguments over the ranges the routine's branches split, plus a few
    from the game's own ranges."""
    out = []
    for i in range(count):
        k = i % 4
        if name in ("sin", "cos", "tan"):
            x = [rng.uniform(-0.8, 0.8), rng.uniform(-4, 4), rng.uniform(-40, 40), rng.uniform(-2e5, 2e5)][k]
            out.append((x,))
        elif name in ("asin", "acos"):
            x = [rng.uniform(-0.5, 0.5), rng.uniform(-1, 1), rng.uniform(0.97, 1.0), -rng.uniform(0.97, 1.0)][k]
            out.append((x,))
        elif name == "atan":
            x = [rng.uniform(-0.45, 0.45), rng.uniform(-1.3, 1.3), rng.uniform(-3, 3), rng.uniform(-1e6, 1e6)][k]
            out.append((x,))
        elif name == "atan2":
            out.append((rng.uniform(-100, 100), rng.uniform(-100, 100)))
        elif name == "exp":
            x = [rng.uniform(-0.3, 0.3), rng.uniform(-1.1, 1.1), rng.uniform(-30, 30), rng.uniform(-700, 700)][k]
            out.append((x,))
        elif name in ("log", "log10", "sqrt"):
            x = [rng.uniform(0.5, 2.0), rng.uniform(0, 1), rng.uniform(1, 1e6), 10 ** rng.uniform(-300, 300)][k]
            out.append((x,))
        elif name == "pow":
            if k == 0:
                out.append((10.0, rng.uniform(-6, 6)))  # the game's dB levels: pow(10, x)
            elif k == 1:
                out.append((rng.uniform(0, 10), rng.uniform(-8, 8)))
            elif k == 2:
                out.append((rng.uniform(0.5, 2), rng.uniform(-200, 200)))
            else:
                out.append((-rng.uniform(0, 10), float(rng.randint(-20, 20))))
    return out


def main():
    cpu = load(sys.argv[1])
    if sys.argv[2] == "--check":
        for line in open(sys.argv[3]):
            parts = line.split()
            if not parts or parts[0].startswith("#"):
                continue
            name = parts[0]
            addr, argc = FUNCTIONS[name]
            args = [b2d(int(p, 16)) for p in parts[1:1 + argc]]
            res = cpu.call(addr, args)
            print(name, " ".join("%016x" % d2b(a) for a in args), "%016x" % d2b(res))
        return
    name, count = sys.argv[2], int(sys.argv[3])
    seed = int(sys.argv[4]) if len(sys.argv) > 4 else 1
    rng = random.Random(seed)
    addr, argc = FUNCTIONS[name]
    for args in inputs(name, count, rng):
        res = cpu.call(addr, list(args))
        print(name, " ".join("%016x" % d2b(a) for a in args), "%016x" % d2b(res))


if __name__ == "__main__":
    main()
