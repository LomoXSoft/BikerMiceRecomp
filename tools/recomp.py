#!/usr/bin/env python3
"""Static recompiler: 65816 machine code from a LoROM image -> C.

Code is discovered by following control flow from the interrupt vectors, the
hint file and every call/jump whose target is known, while tracking the M and X
register-width flags. Each (address, m, x) state is translated separately, so
operand widths are constants in the generated C.

Whatever cannot be resolved statically (indirect jumps, PLP, returns) goes back
to the dispatcher in src/core/exec.c, which picks the block for the actual
machine state and falls back to the interpreter when there is none. Missing
coverage therefore costs speed, never correctness.

    recomp.py ROM --hints FILE [--live FILE] [--hooks FILE] --tag usa --out DIR [--shards N]
    recomp.py ROM --hints FILE --learn COVERAGE     add seeds from a coverage dump
"""
import argparse
import hashlib
import sys
from pathlib import Path

# ---- instruction set ---------------------------------------------------------
# Operand kinds: 0 none, 1/2/3 bytes, 'm'/'x' width follows the flag, 'r'/'R' relative 8/16
OPS = {}


def _alu(base, name):
    for off, mode, size in ((0x01, 'inx', 1), (0x03, 'sr', 1), (0x05, 'dp', 1), (0x07, 'inl', 1), (0x0D, 'abs', 2),
                            (0x0F, 'lng', 3), (0x11, 'iny', 1), (0x12, 'ind', 1), (0x13, 'siy', 1), (0x15, 'dpx', 1),
                            (0x17, 'ily', 1), (0x19, 'aby', 2), (0x1D, 'abx', 2), (0x1F, 'lnx', 3)):
        OPS[base + off] = (f'{name}_{mode}', size)
    if name != 'STA':
        OPS[base + 0x09] = (f'{name}_imm', 'm')


for _b, _n in ((0x00, 'ORA'), (0x20, 'AND'), (0x40, 'EOR'), (0x60, 'ADC'), (0x80, 'STA'), (0xA0, 'LDA'), (0xC0, 'CMP'), (0xE0, 'SBC')):
    _alu(_b, _n)
for _b, _n in ((0x00, 'ASL'), (0x20, 'ROL'), (0x40, 'LSR'), (0x60, 'ROR'), (0xC0, 'DEC'), (0xE0, 'INC')):
    OPS[_b + 0x06] = (_n + '_dp', 1)
    OPS[_b + 0x0E] = (_n + '_abs', 2)
    OPS[_b + 0x16] = (_n + '_dpx', 1)
    OPS[_b + 0x1E] = (_n + '_abx', 2)
OPS.update({
    0x0A: ('ASL_acc', 0), 0x2A: ('ROL_acc', 0), 0x4A: ('LSR_acc', 0), 0x6A: ('ROR_acc', 0), 0x1A: ('INC_acc', 0), 0x3A: ('DEC_acc', 0),
    0x04: ('TSB_dp', 1), 0x0C: ('TSB_abs', 2), 0x14: ('TRB_dp', 1), 0x1C: ('TRB_abs', 2),
    0x24: ('BIT_dp', 1), 0x2C: ('BIT_abs', 2), 0x34: ('BIT_dpx', 1), 0x3C: ('BIT_abx', 2), 0x89: ('BIT_imm', 'm'),
    0x64: ('STZ_dp', 1), 0x74: ('STZ_dpx', 1), 0x9C: ('STZ_abs', 2), 0x9E: ('STZ_abx', 2),
    0x84: ('STY_dp', 1), 0x8C: ('STY_abs', 2), 0x94: ('STY_dpx', 1), 0x86: ('STX_dp', 1), 0x8E: ('STX_abs', 2), 0x96: ('STX_dpy', 1),
    0xA0: ('LDY_imm', 'x'), 0xA4: ('LDY_dp', 1), 0xAC: ('LDY_abs', 2), 0xB4: ('LDY_dpx', 1), 0xBC: ('LDY_abx', 2),
    0xA2: ('LDX_imm', 'x'), 0xA6: ('LDX_dp', 1), 0xAE: ('LDX_abs', 2), 0xB6: ('LDX_dpy', 1), 0xBE: ('LDX_aby', 2),
    0xC0: ('CPY_imm', 'x'), 0xC4: ('CPY_dp', 1), 0xCC: ('CPY_abs', 2), 0xE0: ('CPX_imm', 'x'), 0xE4: ('CPX_dp', 1), 0xEC: ('CPX_abs', 2),
    0xF4: ('PEA_abs', 2), 0xD4: ('PEI_dp', 1), 0x62: ('PER_imm', 'R'), 0xC2: ('REP_imm', 1), 0xE2: ('SEP_imm', 1), 0x42: ('WDM_imm', 1),
    0x10: ('BPL', 'r'), 0x30: ('BMI', 'r'), 0x50: ('BVC', 'r'), 0x70: ('BVS', 'r'), 0x90: ('BCC', 'r'), 0xB0: ('BCS', 'r'),
    0xD0: ('BNE', 'r'), 0xF0: ('BEQ', 'r'), 0x80: ('BRA', 'r'), 0x82: ('BRL', 'R'),
    0x4C: ('JMP', 2), 0x5C: ('JML', 3), 0x6C: ('JMP_ind', 2), 0x7C: ('JMP_iax', 2), 0xDC: ('JML_ind', 2),
    0x20: ('JSR', 2), 0xFC: ('JSR_iax', 2), 0x22: ('JSL', 3), 0x60: ('RTS', 0), 0x6B: ('RTL', 0), 0x40: ('RTI', 0),
    0x54: ('MVN', 2), 0x44: ('MVP', 2), 0x00: ('BRK', 1), 0x02: ('COP', 1), 0xDB: ('STP', 0),
})
for _c, _n in {0x18: 'CLC', 0x38: 'SEC', 0x58: 'CLI', 0x78: 'SEI', 0xB8: 'CLV', 0xD8: 'CLD', 0xF8: 'SED', 0x88: 'DEY', 0xC8: 'INY',
               0xCA: 'DEX', 0xE8: 'INX', 0xEA: 'NOP', 0xEB: 'XBA', 0xFB: 'XCE', 0x8A: 'TXA', 0x98: 'TYA', 0x9A: 'TXS', 0x9B: 'TXY',
               0xA8: 'TAY', 0xAA: 'TAX', 0xBA: 'TSX', 0xBB: 'TYX', 0x1B: 'TCS', 0x3B: 'TSC', 0x5B: 'TCD', 0x7B: 'TDC', 0x08: 'PHP',
               0x28: 'PLP', 0x48: 'PHA', 0x68: 'PLA', 0xDA: 'PHX', 0xFA: 'PLX', 0x5A: 'PHY', 0x7A: 'PLY', 0x8B: 'PHB', 0xAB: 'PLB',
               0x0B: 'PHD', 0x2B: 'PLD', 0x4B: 'PHK', 0xCB: 'WAI'}.items():
    OPS[_c] = (_n, 0)
assert len(OPS) == 256

COND = {'BPL': '!g.fn', 'BMI': 'g.fn', 'BVC': '!g.fv', 'BVS': 'g.fv', 'BCC': '!g.fc', 'BCS': 'g.fc', 'BNE': 'g.z != 0', 'BEQ': 'g.z == 0'}
CALLS = {'JSR', 'JSL', 'JSR_iax'}
INTERPRETED = {'BRK', 'COP', 'STP'}  # left to the interpreter


class Insn:
    __slots__ = ('pc', 'mx', 'name', 'size', 'arg', 'last', 'next')


class Program:
    def __init__(self, rom):
        self.rom = rom
        self.insns = {}    # (pc, mx) -> Insn
        self.leaders = set()
        self.entries = []  # function entries in discovery order
        self.entry_set = set()
        self.callers = {}  # function entry -> [(return pc)]
        self.exits = {}    # function entry -> set of mx at its returns
        self.queue = []

    def offset(self, pc):
        bank, lo = pc >> 16, pc & 0xFFFF
        if lo < 0x8000 or bank & 0x7F in (0x7E, 0x7F):
            return None
        return ((bank & 0x7F) << 15 | lo & 0x7FFF) & (len(self.rom) - 1)

    def byte(self, pc):
        o = self.offset(pc)
        return None if o is None else self.rom[o]

    def word(self, pc):
        return self.byte(pc) | self.byte(pc & 0xFF0000 | (pc + 1) & 0xFFFF) << 8

    def decode(self, pc, mx):
        key = (pc, mx)
        if key in self.insns:
            return self.insns[key]
        if self.offset(pc) is None:
            return None
        name, kind = OPS[self.byte(pc)]
        size = {'m': 1 if mx & 2 else 2, 'x': 1 if mx & 1 else 2, 'r': 1, 'R': 2}.get(kind, kind)
        bank = pc & 0xFF0000
        if (pc & 0xFFFF) + size > 0xFFFF:
            return None
        raw = [self.byte(pc + 1 + i) for i in range(size)]
        i = Insn()
        i.pc, i.mx, i.name, i.size = pc, mx, name, size + 1
        i.arg = int.from_bytes(bytes(raw), 'little')
        i.last = raw[-1] if raw else self.byte(pc)
        i.next = bank | (pc + size + 1) & 0xFFFF
        if kind == 'r':
            i.arg = bank | (i.next + i.arg - (i.arg & 0x80) * 2) & 0xFFFF
        elif kind == 'R':
            i.arg = bank | (i.next + i.arg) & 0xFFFF
        elif name in ('JMP', 'JSR'):
            i.arg |= bank
        self.insns[key] = i
        return i

    # ---- discovery -----------------------------------------------------------
    def add_entry(self, pc, mx):
        if self.offset(pc) is None or (pc, mx) in self.entry_set:
            return
        self.entry_set.add((pc, mx))
        self.entries.append((pc, mx))
        self.leaders.add((pc, mx))
        self.queue.append(((pc, mx), pc, mx, ()))

    def jump_table(self, insn):
        """Targets of JMP/JSR (table,X): read words until something is clearly not a pointer into this bank."""
        bank, out, p = insn.pc & 0xFF0000, [], bank_addr(insn.pc, insn.arg)
        limit = 0x10000
        while len(out) < 128 and (p & 0xFFFF) < min(limit, 0xFFFE) and self.offset(p) is not None:
            t = self.word(p)
            if t < 0x8000 or t == 0xFFFF:
                break
            if t > (insn.arg & 0xFFFF):
                limit = min(limit, t)
            out.append(bank | t)
            p += 2
        return out

    def run(self):
        """Flood fill. A path carries the function it belongs to and the widths saved by PHP."""
        visited = set()
        while self.queue:
            owner, pc, mx, saved = self.queue.pop()
            while True:
                if (owner, pc, mx) in visited:
                    break
                visited.add((owner, pc, mx))
                i = self.decode(pc, mx)
                if i is None or i.name in INTERPRETED:
                    break
                n = i.name
                if n == 'REP_imm':
                    mx &= ~(i.arg >> 4 & 3)
                elif n == 'SEP_imm':
                    mx |= i.arg >> 4 & 3
                elif n == 'PHP':
                    saved = saved[-7:] + (mx,)
                elif n == 'PLP':
                    if saved:
                        mx, saved = saved[-1], saved[:-1]
                    self.leaders.add((i.next, mx))
                elif n in COND:
                    self.leaders.add((i.arg, mx))
                    self.leaders.add((i.next, mx))
                    self.queue.append((owner, i.arg, mx, saved))
                elif n in ('BRA', 'BRL', 'JMP'):
                    self.leaders.add((i.arg, mx))
                    pc = i.arg
                    continue
                elif n == 'JML':
                    self.add_entry(i.arg, mx)
                    break
                elif n in ('JSR', 'JSL'):
                    self.add_entry(i.arg, mx)
                    self.on_return((i.arg, mx), owner, i.next, mx, saved)
                    break
                elif n in ('JSR_iax', 'JMP_iax'):
                    for t in self.jump_table(i):
                        self.add_entry(t, mx)
                    if n == 'JMP_iax':
                        break
                    self.leaders.add((i.next, mx))
                elif n in ('RTS', 'RTL', 'RTI'):
                    self.on_exit(owner, mx)
                    break
                elif n in ('JMP_ind', 'JML_ind'):
                    break
                elif n in ('MVN', 'MVP'):
                    self.leaders.add((pc, mx))
                    self.leaders.add((i.next, mx))
                elif n in ('WAI', 'XCE'):
                    self.leaders.add((i.next, mx))
                pc = i.next

    def on_return(self, callee, owner, pc, mx, saved):
        self.callers.setdefault(callee, []).append((owner, pc, saved))
        for e in self.exits.get(callee, ()):
            self.leaders.add((pc, e))
            self.queue.append((owner, pc, e, saved))

    def on_exit(self, owner, mx):
        known = self.exits.setdefault(owner, set())
        if mx in known:
            return
        known.add(mx)
        for caller, pc, saved in self.callers.get(owner, ()):
            self.leaders.add((pc, mx))
            self.queue.append((caller, pc, mx, saved))

    def discover(self, seeds):
        for v in (0xFFEA, 0xFFEE):
            for mx in range(4):
                self.add_entry(self.word(v), mx)
        for pc, mx in seeds:
            self.add_entry(pc, mx)
        self.run()

    # ---- grouping into C functions ---------------------------------------------
    def successors(self, i):
        """(pc, mx) reachable without leaving the C function; None marks dynamic control flow."""
        n, mx = i.name, i.mx
        if n == 'REP_imm':
            return [(i.next, mx & ~(i.arg >> 4 & 3))]
        if n == 'SEP_imm':
            return [(i.next, mx | i.arg >> 4 & 3)]
        if n in COND:
            return [(i.next, mx), (i.arg, mx)]
        if n in ('BRA', 'BRL', 'JMP'):
            return [(i.arg, mx)]
        if n in CALLS or n in ('JML', 'JMP_ind', 'JMP_iax', 'JML_ind', 'RTS', 'RTL', 'RTI', 'PLP', 'XCE', 'WAI'):
            return []
        return [(i.next, mx)]

    def usable(self, key):
        i = self.insns.get(key)
        return i is not None and i.name not in INTERPRETED

    def functions(self, max_insns=1500):
        """Assign every leader's block to exactly one C function."""
        owner, funcs = {}, []
        order = self.entries + sorted(self.leaders - self.entry_set)
        for root in order:
            if root in owner or not self.usable(root):
                continue
            body, stack, size = [], [root], 0
            idx = len(funcs)
            while stack:
                lead = stack.pop()
                if lead in owner or not self.usable(lead) or size > max_insns:
                    continue
                owner[lead] = idx
                block, key = [], lead
                while True:
                    i = self.insns[key]
                    block.append(i)
                    succ = self.successors(i)
                    if len(succ) == 1 and succ[0] == (i.next, succ[0][1]) and succ[0] not in self.leaders and self.usable(succ[0]) \
                            and i.name not in ('BRA', 'BRL', 'JMP'):
                        key = succ[0]
                        continue
                    stack.extend(s for s in reversed(succ) if s in self.leaders)
                    if i.name in CALLS or i.name in ('PLP', 'WAI', 'XCE'):
                        stack.extend((i.next, m) for m in range(4) if (i.next, m) in self.leaders)
                    break
                size += len(block)
                body.append((lead, block))
            funcs.append((root, body))
        return owner, funcs


def bank_addr(pc, a):
    return pc & 0xFF0000 | a & 0xFFFF


# ---- C output --------------------------------------------------------------------
def label(key):
    return f'L_{key[0]:06X}_{key[1]}'


def emit_insn(i, goto, live=(), hooks=()):
    is_live = i.pc in live
    last = f'live8(0x{i.pc + i.size - 1:06X})' if is_live else f'0x{i.last:02X}'
    fetch = f'{"FETCH_FAST" if i.pc & 0x800000 else "FETCH_SLOW"}({i.size}, {last});'
    if i.pc in hooks:  # the host may look at the machine, and change it, before this instruction
        fetch = f'HOOK(0x{i.pc:06X}); {fetch}'
    m, x, n, nxt = i.mx >> 1, i.mx & 1, i.name, i.next & 0xFFFF
    if n in COND:
        return f'{fetch} if ({COND[n]}) {{ IO(); {goto(i.arg, i.mx)} }}', True
    if n in ('BRA', 'BRL'):
        return f'{fetch} IO(); {goto(i.arg, i.mx)}', False
    if n == 'JMP':
        return f'{fetch} {goto(i.arg, i.mx)}', False
    if n == 'JML':
        return f'{fetch} JML(0x{i.arg:06X});', False
    if n in ('JSR', 'JSL'):
        return f'{fetch} {n}(0x{i.arg:06X}, 0x{(nxt - 1) & 0xFFFF:04X});', False
    if n == 'JSR_iax':
        return f'{fetch} JSR_iax(0x{i.arg:04X}, 0x{(nxt - 1) & 0xFFFF:04X});', False
    if n in ('JMP_iax', 'JMP_ind', 'JML_ind'):
        return f'{fetch} {n}(0x{i.arg:04X});', False
    if n in ('RTS', 'RTL', 'RTI'):
        return f'{fetch} {n}();', False
    if n in ('PLP', 'XCE', 'WAI'):
        return f'{fetch} {n}(0, {m}, {x}); LEAVE(0x{nxt:04X});', False
    if n in ('MVN', 'MVP'):
        step = 1 if n == 'MVN' else -1
        return f'{fetch} block_move(0x{i.arg:04X}, {step}, {x}); if (g.a != 0xffff) {{ {goto(i.pc, i.mx)} }}', True
    arg = '0' if i.size == 1 else f'0x{i.arg & (0xFFFF if n == "PER_imm" else 0xFFFFFF):0{(i.size - 1) * 2}X}'
    if is_live:  # a 16-bit immediate, or the address of an absolute operand
        if i.size != 3 or n.split('_')[-1] not in ('imm', 'abs', 'abx', 'aby'):
            sys.exit(f'{i.pc:06X}: only 16-bit immediates and absolute addresses can be live operands')
        arg = f'live16(0x{i.pc + 1:06X})'
    return f'{fetch} {n}({arg}, {m}, {x});', True


def generate(prog, tag, out, shards, sha1, live, hooks=()):
    owner, funcs = prog.functions()
    table = []
    files = [[] for _ in range(shards)]
    load = [0] * shards
    for idx, (root, body) in enumerate(funcs):
        shard = load.index(min(load))
        load[shard] += sum(len(b) for _, b in body)
        entry_no = {lead: k for k, (lead, _) in enumerate(body)}
        for lead, k in entry_no.items():
            table.append((lead[0], lead[1], idx, k))

        def goto(pc, mx):
            if owner.get((pc, mx)) == idx:
                return f'SYNC(0x{pc & 0xFFFF:04X}); goto {label((pc, mx))};'
            return f'LEAVE(0x{pc & 0xFFFF:04X});'
        o = [f'void {tag}_{root[0]:06X}_{root[1]}(int entry) {{']
        if len(body) > 1:
            o.append('  switch (entry) {')
            o += [f'    case {k}: goto {label(lead)};' for lead, k in entry_no.items() if k]
            o.append('  }')
        else:
            o.append('  (void)entry;')
        used = set()
        lines = []
        for bi, (lead, block) in enumerate(body):
            lines.append((lead, None))
            for i in block:
                text, falls = emit_insn(i, goto, live, hooks)
                lines.append((None, f'  /* {i.pc:06X} */ {text}' + (f' SYNC(0x{i.next & 0xFFFF:04X});' if falls else '')))
            if falls:
                mx = prog.successors(i)[0][1]
                nk = (i.next, mx)
                follows = bi + 1 < len(body) and body[bi + 1][0] == nk
                if owner.get(nk) == idx:
                    lines.append((None, '' if follows else f'  goto {label(nk)};'))
                else:
                    lines.append((None, f'  LEAVE_SYNCED(0x{nk[0] & 0xFFFF:04X});'))
        text = '\n'.join(t if k is None else f'{label(k)}:;' for k, t in lines if t != '')
        for k, _ in lines:
            if k and f'goto {label(k)};' not in text and not entry_no[k]:
                text = text.replace(f'{label(k)}:;\n', '')
        o.append(text)
        o.append('}\n')
        files[shard].append('\n'.join(o))
    out.mkdir(parents=True, exist_ok=True)
    head = '// Generated by tools/recomp.py from a user-supplied ROM. Do not distribute.\n#include "recomp_rt.h"\n\n'
    for k, f in enumerate(files):
        (out / f'recomp_{tag}_{k}.c').write_text(head + '\n'.join(f))
    names = [f'{tag}_{r[0]:06X}_{r[1]}' for r, _ in funcs]
    with open(out / f'recomp_{tag}.c', 'w') as f:
        f.write(head)
        f.writelines(f'void {n}(int);\n' for n in names)
        f.write('static const RecompFn k_fns[] = {\n' + ''.join(f'  {n},\n' for n in names) + '};\n')
        f.write('static const RecompEntry k_entries[] = {\n')
        f.writelines(f'  {{0x{pc:06X}, {mx}, {fn}, {k}}},\n' for pc, mx, fn, k in sorted(table))
        f.write('};\n')
        f.write(f'const RecompImage g_recomp_{tag} = {{"{sha1}", k_fns, k_entries, {len(table)}}};\n')
    print(f'{tag}: {sum(load)} instructions, {len(table)} entry points, {len(funcs)} functions')


# ---- hint files ---------------------------------------------------------------------
def read_pairs(path):
    out = []
    if path and Path(path).exists():
        for line in Path(path).read_text().splitlines():
            line = line.split('#')[0].split()
            if line:
                out.append((int(line[0], 16), int(line[1], 16) if len(line) > 1 else 0))
    return out


def seeds_of(path):
    return [(pc, mx) for pc, mask in read_pairs(path) for mx in range(4) if mask >> mx & 1]


def learn(prog, hints, coverage):
    """Extend the hint file with executed code that discovery does not reach."""
    seeds = seeds_of(hints)
    prog.discover(seeds)
    executed = [(pc, mx) for pc, mask in read_pairs(coverage) for mx in range(4) if mask >> mx & 1]
    executed = [k for k in executed if prog.offset(k[0]) is not None]
    before = sum(k in prog.insns for k in executed)
    added = 0
    for key in executed:
        if key not in prog.insns:
            seeds.append(key)
            prog.add_entry(*key)
            prog.run()
            added += 1
    masks = {}
    for pc, mx in seeds:
        masks[pc] = masks.get(pc, 0) | 1 << mx
    text = '# Code entry points that static analysis cannot find on its own.\n# address, bit mask of (m << 1 | x) states\n'
    Path(hints).write_text(text + ''.join(f'{pc:06x} {m:x}\n' for pc, m in sorted(masks.items())))
    print(f'{len(executed)} executed states, {before} already known, {added} seeds added, {len(prog.insns)} instructions total')


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('rom')
    ap.add_argument('--hints')
    ap.add_argument('--live', help='instructions whose immediate is read from the ROM image at run time')
    ap.add_argument('--hooks', dest='hook_file', help='instructions before which the host is asked, if it wants to be')
    ap.add_argument('--tag', default='usa')
    ap.add_argument('--out', type=Path)
    ap.add_argument('--shards', type=int, default=8)
    ap.add_argument('--sha1', help='refuse to run on any other ROM')
    ap.add_argument('--learn', metavar='COVERAGE')
    a = ap.parse_args()
    rom = Path(a.rom).read_bytes()
    if len(rom) % 0x8000 == 512:
        rom = rom[512:]
    sha1 = hashlib.sha1(rom).hexdigest()
    if a.sha1 and sha1 != a.sha1:
        sys.exit(f'{a.rom}: unexpected SHA-1 {sha1}, need {a.sha1}')
    prog = Program(rom)
    if a.learn:
        learn(prog, a.hints, a.learn)
    else:
        prog.discover(seeds_of(a.hints))
        generate(prog, a.tag, a.out, a.shards, sha1, {pc for pc, _ in read_pairs(a.live)},
                 {pc for pc, _ in read_pairs(a.hook_file)})


if __name__ == '__main__':
    main()
