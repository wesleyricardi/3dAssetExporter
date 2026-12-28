"""python tests/check_map_package.py path/to/Mapas (output of --all)."""
from collections import Counter
import json
import math
from pathlib import Path
import struct
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from export_map import read_glb


def read(path):
    return json.loads(path.read_text(encoding='utf8'))


def check_glb(path):
    doc, buf = read_glb(path)
    assert doc['meshes'] and doc['nodes'], path
    assert len(buf) >= doc['buffers'][0]['byteLength'], path
    for view in doc['bufferViews']:
        assert view.get('byteOffset', 0) + view['byteLength'] <= len(buf), path
    for anim in doc.get('animations', []):
        for c in anim['channels']:
            target = c['target']
            if target['path'] != 'pointer':
                assert 0 <= target['node'] < len(doc['nodes']), path
            s = anim['samplers'][c['sampler']]
            acc = doc['accessors'][s['input']]
            start = doc['bufferViews'][acc['bufferView']].get('byteOffset', 0) + acc.get('byteOffset', 0)
            times = struct.unpack_from(f'<{acc["count"]}f', buf, start)
            assert all(math.isfinite(t) for t in times), path
            assert all(a < b for a, b in zip(times, times[1:])), path
    return doc, buf


def check(folder, stats):
    m = read(folder / 'map.json')
    files = {k: read(folder / v) for k, v in m['resources'].items()}
    check_glb(folder / m['collision'])
    terrain, buf = check_glb(folder / m['terrain'])
    mats = files['materials']
    used = {p.get('material') for mesh in terrain['meshes'] for p in mesh['primitives']}
    for image in mats['images']:
        assert (folder / image).read_bytes().startswith(b'\x89PNG'), image
    for layer in mats['layers']:
        assert layer['material'] in used
        if layer['texture'] >= 0:
            assert (folder / layer['file']).is_file()
            for mesh in terrain['meshes']:
                for p in mesh['primitives']:
                    if p.get('material') == layer['material']:
                        assert f'TEXCOORD_{layer["texCoord"]}' in p['attributes']
    for obj in m['objects']:
        doc, _ = check_glb(folder / obj['file'])
        stats['skinned'] += bool(doc.get('skins'))
        stats['clips'] += len(obj['clips'])
        if obj['source'].lower() == 'forest/3ani-02.smd':
            assert {c['target']['node'] for c in doc['animations'][0]['channels']} == set(range(4))
    audio = files['audio']
    for name in [audio['day'], audio['night']] + [s['file'] for s in audio['emitters']]:
        if name:
            assert (folder / name).is_file()
    if m['id'] == 3:
        assert len(files['lights']) == 72 and len(m['objects']) == 14
        assert files['effects'] == [dict(warp=0, action='selectDestination')]
        assert files['portals']['gates'][0]['position'] == [2275, 0, 14828]
        assert mats['animatedBaseLayers'] == 4
        anim = terrain['animations'][0]
        assert len(anim['channels']) == 4
        for c in anim['channels']:
            ptr = c['target']['extensions']['KHR_animation_pointer']['pointer']
            idx = int(ptr.split('/')[2])
            layer = next(l for l in mats['layers'] if l['material'] == idx and l['texCoord'] == 0)
            acc = terrain['accessors'][anim['samplers'][c['sampler']]['output']]
            start = terrain['bufferViews'][acc['bufferView']]['byteOffset']
            u, v = struct.unpack_from('<ff', buf, start+76*8)
            assert math.isclose(u, 76 * layer['uPerStep'], rel_tol=1e-6) and v == 0
    if m['id'] == 0:
        assert len(m['objects']) == 14 and files['portals']['warps'][0]['LimitLevel'] == 55
        effect = files['effects'][0]
        assert effect['action'] == 'EFFECT_BANDI1' and effect['count'] == 20
        assert len(effect['frames']) == 3
        for name in effect['frames']:
            assert (folder / name).read_bytes().startswith(b'\x89PNG')
    stats.update(maps=1, objects=len(m['objects']), lights=len(files['lights']),
                 warnings=len(m['warnings']), uv=mats['animatedBaseLayers'], images=len(mats['images']))


if __name__ == '__main__':
    root = Path(sys.argv[1])
    report = read(root / 'report.json')
    assert {'0', '1', '3'} <= report.keys()
    stats = Counter()
    for key, row in report.items():
        assert not row['error'], row
        check(root / key, stats)
    print(stats)
