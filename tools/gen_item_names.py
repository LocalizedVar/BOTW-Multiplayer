"""python -I tools/gen_item_names.py <the game's romfs> <datagen folder of BOTW-Randomizer>

Makes mod/item_names.inc, English names of all that lies in chests, and for the server known_items.inc, the same without names, and
known_chests.inc, the numbers of all chests on the map: those in the randomizer's lists (with the DLC) and every other TBox_ of the game.
"""
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
DATAGEN = os.path.abspath(sys.argv[2])
sys.path.insert(0, DATAGEN)
from formats import byml_load, yaz0_decompress  # noqa: E402
from scan_maps import units  # noqa: E402
from shuffle import english_names  # noqa: E402

chests = [c for f in ('chests_190.json', 'chests_dlc.json') for c in json.load(open(os.path.join(DATAGEN, 'out', f), encoding='utf-8'))]
items = {c['drop_actor'] for c in chests if c.get('drop_actor')}
numbers = {c['hash_id'] for c in chests}
for _, _, data in units(sys.argv[1]):
    data = yaz0_decompress(data) if data[:4] == b'Yaz0' else data
    if b'TBox_' in data:
        numbers |= {o['HashId'] for o in byml_load(data).get('Objs', []) if o['UnitConfigName'].startswith('TBox_')}


def write(path, about, rows):
    with open(os.path.join(HERE, '..', path), 'w', encoding='utf-8', newline='\n') as f:
        f.write(f'// Made by tools/gen_item_names.py: {about}\n' + ''.join(rows))


numbers = sorted(numbers)
write('server/known_chests.inc', 'the numbers of all chests.', [' '.join(f'{n}u,' for n in numbers[i:i + 10]) + '\n' for i in range(0, len(numbers), 10)])
write('server/known_items.inc', 'all that lies in chests.', [f'"{i}",\n' for i in sorted(items)])
names = {'Obj_AncientArrow_A_01': 'Ancient Arrow', 'Obj_BombArrow_A_01': 'Bomb Arrow', **english_names(sys.argv[1])}     # single ones have no name of their own
rows, without = [], []
for i in sorted(items):
    name = names.get(i, '').strip()
    if name:
        rows.append(f'{{"{i}", "{name}"}},\n')
    else:
        without.append(i)
write('mod/item_names.inc', 'all that lies in chests, and what the game calls it.', rows)
print(len(numbers), 'chests;', len(rows), 'names; without one:', without, '; not plain:', [r for r in rows if not re.fullmatch(r'[ -~\n]*', r)][:5])
