#!/usr/bin/env python3
"""Finds where the party mode (three to six players in one race) reaches into the game's code.

The game keeps what belongs to a player, not to a rider, in small tables of two entries, one for
each of its two players, indexed by the player's number times two. With more players the entries
of the others have to live somewhere else: every instruction that indexes such a table gets its
address read from the ROM image at run time (config/*.live), and src/core/party.c points it at a
window with room for six. The same goes for what names the first player's rider: each view of a
party follows another one.

This writes the part of config/eur.live and config/usa.live that lists those instructions,
config/*.hooks, and src/core/party_addr.h. It is run by hand when the lists below change:

    party_sites.py EUR_ROM USA_ROM
"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).parent))
from recomp import Program, seeds_of  # noqa: E402

ROOT = Path(__file__).resolve().parent.parent
MARK = '# Party: tables of two players, moved to where six have room; whom the view follows.\n'

# Tables of the two players in the work memory. Whatever indexes them indexes them by player.
TABLES = [0x00C4, 0x1AD0, 0x1AD4, 0x1AD8, 0x1ADC, 0x1B38, 0x1B3C, 0x1B40, 0x1B46, 0x1B5A, 0x1BB8,
          0x1BDC, 0x1BE0, 0x1BE4, 0x1BE8, 0x1BEC, 0x1BF2, 0x1BF6, 0x1BFA]
# The buttons held and those just pressed. The same addresses, indexed by a rider, are fields of
# that rider, so here the instructions are named one by one, as they are in the European game.
PADS = {0x0028: [0x8092F0, 0x838412, 0x83842A, 0x838432], 0x0030: [0x838404, 0x838438]}
CAMERA = 0x83C97F  # LDX #rider: whom the first view follows
# The counters of the first player name their rider, or a field of that rider, outright; so does the
# map, for the dot that stands out. In a view they are the followed rider's.
RIDER = {0x8294E3: 0x17C4, 0x829507: 0x0700, 0x82952C: 0x0928, 0x829546: 0x0700, 0x829275: 0x0700}
FIRST = {0x829511: 0x1ADC}  # and this is the first player's entry of a table, without an index
VIEW = 0x180       # so many bytes of code after it work out the view: what they index is the followed player's
# Where party.c looks at the machine, changes it or goes on elsewhere.
HOOKS = {
    # the menus and the choice of the riders
    'HOME': 0x80DCDC,    # the title menu is set up
    'MOVE': 0x80DD2B,    # after its cursor was moved: carry and Y
    'START': 0x80DD3F,   # after its start button: carry
    'MODES': 0x80DDCC,   # the menu of the kinds of race was set up
    'HANDS': 0x80D28D,   # each frame of the rider choice, before the players' buttons
    'CHOICE': 0x80D382,  # the buttons of one of the game's own two players there
    'HAND': 0x84933C,    # what moves the hand of a player, X
    'CHOSEN': 0x80D340,  # everybody has a rider
    # from screen to screen
    'TURN': (0x80BC85, 0x80BB63),  # each frame of a championship: which step it is in; a table that differs is next to it
    'DEAL': 0x80936E,    # the six riders get their characters
    'PASSED': 0x80C087,  # Y is how many players are among the first three
    'BEST': 0x82C1FC,    # the result of a round: X is the better placed of the two players
    'AWARD': 0x80C1E8,   # LDX players: how many get something for their place in it
    'FINALE': 0x82F3B2,  # the ending: X is the player who got more of that
    # the race
    'SETUP': 0x8380C3,   # after LDY players: how many riders the start of a race sets up as players
    'CENTRE': (0x80BEB8, 0x80BD96),  # before the start: Z if the picture has glided to the first rider
    'HEIGHT': 0x838205,  # A is how far down its picture rider Y / 2 is, from a table for two
    'PARTS': 0x838188,   # Y is the player whose bought parts the rider gets
    'BOUND': 0x83848A,   # after LDA players: how many riders the loop of the players takes
    'ALONE': 0x838495,   # BNE past the loop of the computer's riders: taken when no rider is left for it
    'SOUND': 0x839D22,   # A is players * 2 + player: which of a sound's versions is played
    'SPIN': 0x83C285,    # A is player * 5 + step: a row of numbers for each of the two players
    'LAP': 0x829C81,     # the time of a lap of rider X is written down
    'OVER': 0x80BFFE,    # BMI to the end of the race: taken when the first player has finished, or both of two
}
# Code and tables of the game that party.c makes use of.
PLACES = {
    'CHIME': 0x80E059,    # JSR: the sound of a choice in the menus
    'DRAW': 0x80D3D9,     # JSR: A, a place in the row of riders, is shown in panel X
    'DRAWN': 0x80D294,    # where that comes back to
    'NOTHING': 0x80D440,  # a player did nothing: CLC, RTS
    'PLAY': 0x80958D,     # JSL: sound A
    'SPEAK': 0x80962A,    # JSL: voice A
    'VOICES': 0x81A83A,   # the voice of each character
    'CHOSEN_END': 0x80D36C,
    'IDLE': 0x80BCB6,     # RTL
    'AWARD_LOOP': 0x80C1EA,
    'LAP_END': 0x829CA4,  # PLX, RTS
}

def code_of(path, hints):
    rom = Path(path).read_bytes()
    rom = rom[512:] if len(rom) % 0x8000 == 512 else rom
    prog = Program(rom)
    prog.discover(seeds_of(hints))
    return rom, {i.pc: i for i in prog.insns.values()}


def offset(pc):
    return (pc >> 16 & 0x7F) << 15 | pc & 0x7FFF


def across(eur, usa, pc):
    """The same instruction in the USA game, a little before or after, by what surrounds it."""
    o, best = offset(pc), []
    for d in range(-0x400, 0x401):
        if usa[o + d] == eur[o]:
            best.append((sum(eur[o + k] == usa[o + d + k] for k in range(-24, 28)), d))
    best.sort(reverse=True)
    if not best or best[0][0] < 28 or (len(best) > 1 and best[1][0] > best[0][0] - 8):
        return 0
    return pc + best[0][1]


def main():
    eur, eur_code = code_of(sys.argv[1], ROOT / 'config/eur.hints')
    usa, usa_code = code_of(sys.argv[2], ROOT / 'config/usa.hints')
    rows = sorted(PADS) + TABLES
    camera = (CAMERA, across(eur, usa, CAMERA))
    riders = [(pc, across(eur, usa, pc)) for pc in [CAMERA] + sorted(RIDER)]
    assert all(all(v) for v in riders), 'a place of the European game was not found in the USA game'
    hooks, places = [{name: pc if isinstance(pc, tuple) else (pc, across(eur, usa, pc)) for name, pc in d.items()} for d in (HOOKS, PLACES)]
    lost = [name for name, v in (hooks | places).items() if not all(v)]
    assert all(camera) and not lost, f'not found in the USA game: {lost}'
    text = ['// Made by tools/party_sites.py: where the party mode reaches into the code of each game.\n',
            'static const u16 k_table[] = {%s};\n' % ', '.join(f'0x{t:04X}' for t in rows),
            'typedef struct { u32 pc; u8 row, view; } Site;\n']
    for g, (tag, rom, code) in enumerate((('eur', eur, eur_code), ('usa', usa, usa_code))):
        sites = {}
        for pc, i in code.items():
            if i.size == 3 and i.name.split('_')[-1] in ('abx', 'aby'):
                for t in TABLES:
                    if t <= i.arg < t + 4:
                        sites[pc] = (rows.index(t), camera[g] < pc < camera[g] + VIEW)
        for t, pcs in PADS.items():
            for pc in pcs:
                at = across(eur, usa, pc) if g else pc
                assert at in code and code[at].arg == t, f'{pc:06X}: not found in the {tag} game'
                sites[at] = (rows.index(t), False)
        for pc, t in FIRST.items():
            at = across(eur, usa, pc) if g else pc
            assert at in code and code[at].arg == t, f'{pc:06X}: not found in the {tag} game'
            sites[at] = (rows.index(t), True)
        for pc, arg in RIDER.items():
            at = dict(riders)[pc] if g else pc
            assert at in code and code[at].arg == arg, f'{pc:06X}: not found in the {tag} game'
        live = Path(ROOT / f'config/{tag}.live')
        kept = live.read_text().split(MARK)[0].rstrip('\n') + '\n'
        live.write_text(kept + MARK + ''.join(f'{pc:06x}\n' for pc in sorted(set(sites) | {v[g] for v in riders})), newline='\n')
        Path(ROOT / f'config/{tag}.hooks').write_text(
            '# Party: where src/core/party.c looks at the game, changes it or goes on elsewhere.\n'
            + ''.join(f'{v[g]:06x}\n' for v in hooks.values()), newline='\n')
        text.append(f'static const Site k_sites_{tag}[] = {{\n')
        line = []
        for pc in sorted(sites):
            line.append(f'{{0x{pc:06X}, {sites[pc][0]}, {int(sites[pc][1])}}},')
            if len(line) == 6:
                text.append('  ' + ' '.join(line) + '\n')
                line = []
        text.append(('  ' + ' '.join(line) + '\n' if line else '') + '};\n')
        print(tag, len(sites), 'instructions,', sum(v for _, v in sites.values()), 'of the view')
    text.append('// What names a rider: the view first, then the counters and the map. USA, Europe.\n')
    text.append('enum { RIDER_SITES = %d };\n' % len(riders))
    text.append('static const u32 k_rider[2][RIDER_SITES] = {{%s}, {%s}};\n' % tuple(
        ', '.join(f'0x{v[g]:06X}' for v in riders) for g in (1, 0)))
    text.append('enum { %s, HOOKS };\n' % ', '.join(hooks))
    text.append('static const u32 k_hook[2][HOOKS] = {{%s}, {%s}};\n' % tuple(
        ', '.join(f'0x{v[g]:06X}' for v in hooks.values()) for g in (1, 0)))
    text.append('enum { %s, PLACES };\n' % ', '.join(places))
    text.append('static const u32 k_place[2][PLACES] = {{%s}, {%s}};\n' % tuple(
        ', '.join(f'0x{v[g]:06X}' for v in places.values()) for g in (1, 0)))
    Path(ROOT / 'src/core/party_addr.h').write_text(''.join(text), newline='\n')


if __name__ == '__main__':
    main()
