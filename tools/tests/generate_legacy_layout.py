"""Freeze an audited registry export into an explicit display map.

Input is produced by legacy_crafting_runtime_check, not the Wii U asset manifest.
The emitted TSV is reviewable evidence, and the C++ table is its compiled form.
Unobserved vertical positions are deliberately labelled provisional.
"""
import csv
from pathlib import Path
import sys

root = Path(__file__).resolve().parents[2]
rows = list(csv.DictReader(Path(sys.argv[1]).open(), delimiter='\t'))
rows = [r for r in rows if 0 <= int(r['tab']) < 7]
bases = [
    {50:0,48:1,14:2,13:3,30:4,36:5,58:6,29:7,47:8,6:9,16:10,22:11},
    {3:0,2:1,4:2,5:3,28:4,37:5,24:6,1:7,26:9,23:10,25:11},
    {38:0,39:1,33:4}, {7:0,8:1,9:2,10:3,60:4},
    {56:0,61:1,45:2,59:4,51:7,35:8,15:9,27:11},
    {12:0,51:5,55:6},
    {42:0,32:1,41:2,57:3,18:4,40:5,49:6,53:7,34:8,54:8,46:10,31:11},
]
overrides = {1109:(0,1),1107:(1,10),1095:(1,9),1094:(0,5),1161:(0,4),174:(6,1),
             1163:(0,4),1164:(0,4),442:(1,8),474:(6,10),287:(6,11),198:(6,9),
             357:(2,2),103:(2,3),400:(2,5),376:(2,6),377:(2,7),378:(2,8),354:(2,9),353:(2,10),297:(2,11),
             76:(4,3),151:(4,5),426:(4,6),218:(4,10),328:(5,1),342:(5,2),343:(5,3),407:(5,4)}
for i in range(1081,1087): overrides[i]=(0,0)
for i in range(1101,1107): overrides[i]=(0,0)
for i in range(1123,1137): overrides[i]=(0,10)
for i in range(1137,1157): overrides[i]=(0,7)
for i in [1157,1158]: overrides[i]=(0,11)
for i in range(469,474): overrides[i]=(6,8)
# Initial icons seen in C/E; first values of the remaining families come from B.
first = [[(5,0),(280,0),(155,0),(24,0),(58,0),(54,0),(355,0),(85,0),(107,2),(324,0),(53,3),(44,3)],
         [(270,0),(269,0),(271,0),(290,0),(359,0),(346,0),(261,0),(268,0),(442,0),(325,0),(50,5),(347,0)],
         [(322,0),(282,0),(357,0),(103,0),(362,0),(400,0),(376,0),(377,0),(378,0),(354,0),(353,0),(297,0)],
         [(298,0),(299,0),(300,0),(301,0),(453,0)],
         [(123,0),(138,0),(69,4),(76,5),(356,0),(151,0),(426,0),(154,0),(77,4),(72,0),(218,3),(33,1)],
         [(66,0),(328,0),(342,0),(343,0),(407,0),(408,0),(333,0)],
         [(102,0),(201,0),(159,15),(252,15),(351,11),(171,0),(35,0),(390,0),(416,0),(198,1),(339,0),(458,0)]]
# Explicit item sequences transcribed from the Crafting Layout where the table
# names individual results. Within a named set of colours/species the registry
# order is provisional unless a frame shows the neighbouring entries.
documented = {
    (0,1): [280,65,1109],
    (0,4): [58,61,1098,1097,1092,1161,116,145,1164,1093,379,1163,1096,1089,1087],
    (0,5): [54,146,130,1094,1100],
    (0,7): [85,189,188,190,192,191,113,139,*range(1137,1157),101],
    (1,9): [325,281,374,380,1095],
    (1,10): [50,1107,89,169,385,91],
    (6,1): [201,213,214,1037,174,1041,41,42,57,133,22,152,173,170,165],
    (6,10): [339,340,386,47,474],
    (6,11): [458,266,265,264,388,331,263,296,341,287,371,452],
}
documented_aux = {
    (6,4): [11,1,15,9,14,10,8,7,12,6,5,13,16,18,19,17,4],
}
families = {}
for row in rows:
    row.update({k:int(row[k]) for k in ['index','id','aux','count','tab','base','visible']})
    tab, col = overrides.get(row['id'], (row['tab'], bases[row['tab']].get(row['base'], -1)))
    if col < 0: raise ValueError(f'Unmapped result: {row}')
    row['display_tab'],row['family'] = tab,col
    families.setdefault((tab,col),[]).append(row)
for (tab,col), family in families.items():
    ids = documented.get((tab,col), [])
    aux = documented_aux.get((tab,col), [])
    def order(r):
        item = (r['id'],r['aux'])
        rank = ids.index(r['id']) if r['id'] in ids else aux.index(r['aux']) if r['aux'] in aux else 100
        return (0 if item==first[tab][col] else 1, rank, r['index'])
    family.sort(key=order)
    position = 0
    for row in family:
        row['vertical'] = position if row['visible'] else -1
        position += row['visible']
inventory_tabs = [0,1,2,4,5,6]
for tab in inventory_tabs:
    column = 0
    for key in sorted(key for key in families if key[0] == tab):
        eligible = [r for r in families[key] if r['visible'] and r.get('table') == '0']
        if not eligible:
            continue
        for position, row in enumerate(eligible):
            row['tab_2x2'] = inventory_tabs.index(tab)
            row['family_2x2'] = column
            row['vertical_2x2'] = position
        column += 1
target=root/'docs/crafting';target.mkdir(parents=True,exist_ok=True)
fields=['index','id','aux','count','name','visible','mode','display_tab','family','vertical',
        'tab_2x2','family_2x2','vertical_2x2','content_note','source','confidence']
with (target/'ps4-1.95-layout.tsv').open('w',newline='',encoding='utf8') as f:
    w=csv.DictWriter(f,fields,delimiter='\t',extrasaction='ignore');w.writeheader()
    for row in rows:
        row['mode']='3x3' if row.get('table')=='1' else '2x2;3x3'
        tab, col = row['display_tab'],row['family']
        row['source'] = 'B:Crafting/Layout'
        row['confidence'] = 'horizontal documented; vertical provisional'
        row['content_note'] = ''
        if row['id'] in documented.get((tab,col), []) or row['aux'] in documented_aux.get((tab,col), []):
            row['confidence'] = 'documented relative order; exact variant position provisional'
        if (row['id'],row['aux']) == first[row['display_tab']][row['family']]:
            frame = {0:'E:01:01:50',1:'C:08:00',2:'C:07:57',3:'E:03:01:10',6:'E:04:06:30'}.get(tab)
            if frame:
                row['source'] += ' / ' + frame
                row['confidence'] = 'horizontal and initial icon observed'
        if row['id'] in range(1101,1107) or (row['id'] == 35 and row['aux'] != 0):
            row['content_note'] = 'project placement; presence in this PS4 menu unconfirmed'
            row['confidence'] = 'vertical provisional'
        if row['id'] == 174:
            row['content_note'] = 'PS4 packed ice restored from 1.83'
        if row['id'] == 474:
            row['source'] += ' / E:04:06:35'
            row['confidence'] = 'paper family observed; exact vertical position provisional'
        if not row['visible']:
            row['content_note'] = 'registry entry outside the ordinary assisted menu'
            row['confidence'] = 'no ordinary menu position'
        w.writerow(row)
with (root/'source/game/item/LegacyCraftingLayout.inc').open('w',encoding='utf8') as f:
    f.write('// Generated from docs/crafting/ps4-1.95-layout.tsv. Registry IDs are NOT display order.\n')
    for r in rows:
        f.write('{%d, %d, %d, %d, %d, %d}, // %s\n' % (r['index'],r['id'],r['aux'],r['display_tab'],r['family'],r['vertical'],r['name']))
