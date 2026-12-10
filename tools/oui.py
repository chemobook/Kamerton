#!/usr/bin/env python3
"""Makes main/oui.bin, the makers of network devices by the first 3 bytes of the MAC address (Cardputer, Network mode).

    curl -o oui.csv https://standards-oui.ieee.org/oui/oui.csv     # about 4 MB, not kept in the repository
    python3 tools/oui.py oui.csv

Format (little endian): "OUI1", u32 entries, u32 blocks, u32 names, u32 offset of the name index, u32 offset of the names;
then per block of 64 entries: u32 first prefix, u32 offset; the entries: varint (prefix - the one before, 0 for the
first of a block), u16 name; the name index: u32 offset of every 32nd name; the names, zero-terminated.
"""
import csv, os, re, struct, sys, unicodedata
DROP = set('''inc co ltd llc corp corporation company limited gmbh ag sa spa srl bv ab oy as plc kg pte pty sas kk nv aps oyj sdn bhd
technology technologies tech electronics electronic international intl group holding holdings industrial industries systems system
communication communications solutions semiconductor semiconductors shanghai shenzhen beijing hangzhou guangdong guangzhou
dongguan zhejiang jiangsu suzhou chengdu nanjing wuhan xiamen fujian taiwan china usa the of and science development
equipment products digital network networks telecommunication telecommunications enterprise manufacturing mfg s a r l p m b h'''.split())
def short(name):
    name = unicodedata.normalize('NFKD', name).encode('ascii', 'ignore').decode().replace('&', ' & ')
    words = [w for w in re.split(r"[^A-Za-z0-9&+.\-]+", name) if w.strip('.-&')]
    if not words: return ''
    good = [w.strip('.') for w in words if w.lower().replace('.', '') not in DROP and w != '&'] or words[:2]
    out = good[0]
    if len(good) > 1 and len(out) < 8 and len(out) + 1 + len(good[1]) <= 16: out += ' ' + good[1]
    if out.isupper() and len(out) > 5: out = out.title()
    return out[:16]
def main(path):
    table = {}
    with open(path, encoding='utf-8', errors='replace', newline='') as f:
        for row in csv.DictReader(f):
            if not re.fullmatch('[0-9A-Fa-f]{6}', row['Assignment']): continue
            org = row['Organization Name'].strip()
            if org.lower() in ('private', 'ieee registration authority'): continue
            s = short(org)
            if s: table.setdefault(int(row['Assignment'], 16), s)
    same = {}                       # one spelling per maker
    for s in sorted(table.values()): same.setdefault(s.lower(), s)
    names = sorted(set(same.values()))
    idx = {s.lower(): i for i, s in enumerate(names)}
    assert len(names) < 65536 and len(table) > 20000, 'is it the IEEE list?'
    keys = sorted(table)
    blocks, body = [], bytearray()
    for i, k in enumerate(keys):
        if i % 64 == 0: blocks.append((k, len(body))); d = 0
        else: d = k - keys[i - 1]
        while d >= 128: body.append(d & 127 | 128); d >>= 7
        body.append(d)
        body += struct.pack('<H', idx[table[k].lower()])
    nidx, nbody = [], bytearray()
    for i, s in enumerate(names):
        if i % 32 == 0: nidx.append(len(nbody))
        nbody += s.encode() + b'\0'
    start = 24 + 8 * len(blocks); off_i = start + len(body); off_n = off_i + 4 * len(nidx)
    out = b'OUI1' + struct.pack('<5I', len(keys), len(blocks), len(names), off_i, off_n)
    out += b''.join(struct.pack('<2I', k, start + o) for k, o in blocks) + body + b''.join(struct.pack('<I', o) for o in nidx) + nbody
    dst = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'main', 'oui.bin')
    open(dst, 'wb').write(out)
    print(len(keys), 'prefixes,', len(names), 'names,', len(out), 'bytes')
main(sys.argv[1])
