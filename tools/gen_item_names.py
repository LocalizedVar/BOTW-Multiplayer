"""python -I tools/gen_item_names.py <the game's romfs> <datagen folder of BOTW-Randomizer> : makes mod/item_names.inc, English names of all that lies in chests"""
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
DATAGEN = os.path.abspath(sys.argv[2])
sys.path.insert(0, DATAGEN)
from shuffle import english_names  # noqa: E402

items = {c['drop_actor'] for f in ('chests_190.json', 'chests_dlc.json') for c in json.load(open(os.path.join(DATAGEN, 'out', f), encoding='utf-8')) if c.get('drop_actor')}
names = {'Obj_AncientArrow_A_01': 'Ancient Arrow', 'Obj_BombArrow_A_01': 'Bomb Arrow', **english_names(sys.argv[1])}     # single ones have no name of their own
rows, without = [], []
for i in sorted(items):
    name = names.get(i, '').strip()
    if name:
        rows.append(f'{{"{i}", "{name}"}},\n')
    else:
        without.append(i)
with open(os.path.join(HERE, '..', 'mod', 'item_names.inc'), 'w', encoding='utf-8', newline='\n') as f:
    f.write('// Made by gen_item_names.py: all that lies in chests, and what the game calls it.\n' + ''.join(rows))
print(len(rows), 'names; without one:', without, '; not plain:', [r for r in rows if not re.fullmatch(r'[ -~\n]*', r)][:5])
