"""Build an engine-neutral map folder using the native AssetExporter and the legacy client."""
import argparse
import configparser
from concurrent.futures import ThreadPoolExecutor
import json
from pathlib import Path
import re
import shutil
import struct
import subprocess
import tempfile
import zlib


def clean(path):
    text = re.sub(r'//[^\n]*', '', path.read_text(encoding='latin1'))
    return re.sub(r'/\*.*?\*/', '', text, flags=re.S)


def asset(root, name):
    path = (root / name.replace('\\', '/')).resolve()
    path.relative_to(root.resolve())
    return path


def number(expr, index):
    expr = expr.replace(' ', '').replace('\t', '')
    if re.fullmatch(r'cnt([+-]\d+)?', expr):
        return index + int(expr[3:] or 0)
    return int(expr)


def fields(source):
    text = clean(source / 'field.cpp')
    text = re.sub(r'#ifdef\s+(?:WORLDCUP_FIELD|_LANGUAGE_(?:ENGLISH|CHINESE)_FIELDLEVEL)\b.*?#endif',
                  '', text, flags=re.S)
    levels = re.search(r'#ifdef\s+_LANGUAGE_BRAZIL_FIELDLEVEL.*?FieldLimitLevel_Table.*?{(.*?)}', text, re.S)
    limits = list(map(int, re.findall(r'\d+', levels[1]))) if levels else []
    text = text[text.index('sField[cnt].SetName('):].split('sField[cnt].SetName(smConfig')[0]
    maps, links = {}, []
    for i, block in enumerate(re.split(r'cnt\s*\+\+\s*;', text)):
        match = re.search(r'SetName\(\s*"([^"]+)"', block)
        if not match:
            continue
        name = Path(match[1].replace('\\\\', '/')).with_suffix('.smd').as_posix()
        m = maps[i] = dict(id=i, file=name, objects=[], skinned=[], gates=[], warps=[], sounds=[],
                           environment=dict(startsXZ=[], sky={}), warnings=[])
        constants = dict(re.findall(r'#define\s+(\w+)\s+(-?\d+)', block))
        env = m['environment']
        for key, value in re.findall(r'\.(State|BackImageCode\[\d\]|BackMusicCode|ServerCode)\s*=\s*([^;]+);', block):
            if key.startswith('BackImageCode'):
                env['sky'][key[-2]] = value.strip()
            else:
                env[key] = value.strip()
        for call in re.finditer(r'\.(Add\w+|SetCenterPos)\s*\(([^;]*)\)\s*;|\.(SpecialEffect|LimitLevel)\s*=\s*([^;]+);', block):
            fn, args, prop, value = call.groups()
            try:
                if prop:
                    statement = block[block.rfind(';', 0, call.start())+1:call.start()]
                    warp = m['warps'][-1] if 'WarpGate[' in statement else env
                    value = value.strip()
                    if value.startswith('FieldLimitLevel_Table['):
                        warp[prop] = limits[number(value.split('[')[1].rstrip(']'), i)]
                    else:
                        warp[prop] = int(value)
                    continue
                parts = [p.strip() for p in args.split(',')]
                if fn == 'AddStageObject':
                    if len(parts) > 1 and int(parts[1]):
                        m['skinned'].append(len(m['objects']))
                    obj = Path(parts[0].strip('"').replace('\\\\', '/')).with_suffix('.smd')
                    m['objects'].append(obj.as_posix())
                    continue
                if fn in ('AddGate', 'AddWarpOutGate'):
                    dest = number(re.fullmatch(r'&\s*sField\[(.*?)\]', parts.pop(0))[1], i)
                nums = [int(constants.get(s, s), 0) for s in parts]
                nums = [v - 2**32 if v >= 2**31 else v for v in nums]
                if fn == 'AddAmbientPos':
                    x, y, z, radius, code = nums
                    m['sounds'].append(dict(position=[x, y, -z], radius=radius, code=code))
                elif fn in ('SetCenterPos', 'AddStartPoint'):
                    x, z = nums
                    if fn == 'SetCenterPos':
                        env['centerXZ'] = [x, -z]
                    else:
                        env['startsXZ'].append([x, -z])
                else:
                    x, z, y = nums[:3]
                    pos = [x, y, -z]
                    if fn == 'AddGate':
                        links.append((i, dest, pos))
                    elif fn == 'AddWarpGate':
                        m['warps'].append(dict(position=pos, radius=nums[3], height=nums[4],
                                               exits=[], SpecialEffect=0, LimitLevel=0))
                    elif fn == 'AddWarpOutGate':
                        m['warps'][-1]['exits'].append(dict(field=dest, position=pos))
                    else:
                        raise ValueError
            except (ValueError, IndexError, TypeError):
                m['warnings'].append('Unsupported field statement: ' + call[0])
    for a, b, pos in links:
        for src, dst in ((a, b), (b, a)):
            if src in maps:
                maps[src]['gates'].append(dict(field=dst, position=pos))
    if not maps:
        raise ValueError('No field definitions')
    return maps


def audio(m, source, client, out):
    text = clean(source / 'effectsnd.cpp')
    def table(suffix):
        data = re.search(r'szAmbientSound' + suffix + r'\[\]\s*=\s*{(.*?)}', text, re.S)[1]
        return re.findall(r'"([^"]+)"', data)

    def copy(names, code):
        if 0 <= code < len(names):
            path = asset(client, names[code])
            if path.is_file() and path.suffix.lower() == '.wav':
                target = out / 'audio' / path.name
                shutil.copyfile(path, target)
                return target.relative_to(out).as_posix()
        m['warnings'].append(f'Missing ambient sound {code}')

    local = table('2')
    for sound in m['sounds']:
        sound['file'] = copy(local, sound['code'])
    state = m['environment'].get('State', '').removeprefix('FIELD_STATE_')
    codes = dict(VILLAGE=[0], FOREST=[1, 2], RUIN=[3], DESERT=[4], IRON=[9], ICE=[12], ROOM=[])
    i = m['id']
    codes['DUNGEON'] = [5 if i <= 16 or i == 32 else 6 if i <= 23 else 7 if i <= 25 else 8] if i <= 26 or i == 32 else []
    if state not in codes:
        m['warnings'].append('Unknown ambient state ' + state)
    beds = [copy(table(''), c) for c in codes.get(state, [])]
    return dict(emitters=m['sounds'], day=beds[0] if beds else None, night=beds[-1] if beds else None)


def sprite(path, target):
    # Bandi sprites are uncompressed BGRA, bottom row first.
    data = bytearray(path.read_bytes())
    if data[:2] == b'G8':
        data[:18] = bytes(2) + bytes((data[i] - i*i) % 256 for i in range(2, 18))
    w, h, depth, flags = struct.unpack_from('<HHBB', data, 12)
    if data[:3] != b'\0\0\2' or depth != 32 or flags & 48 or len(data) < 18 + w*h*4:
        raise ValueError(f'Unsupported particle sprite: {path}')
    pixels = data[18:18+w*h*4]
    pixels[::4], pixels[2::4] = pixels[2::4], pixels[::4]
    rows = b''.join(b'\0' + pixels[y*w*4:(y+1)*w*4] for y in reversed(range(h)))

    def chunk(key, body):
        return struct.pack('>I', len(body)) + key + body + struct.pack('>I', zlib.crc32(key + body))

    target.write_bytes(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w,h,8,6,0,0,0))
                       + chunk(b'IDAT', zlib.compress(rows)) + chunk(b'IEND', b''))


def effects(m, client, out):
    events = []
    for i, warp in enumerate(m['warps']):
        flag = warp.get('SpecialEffect')
        if flag == 2:
            events.append(dict(warp=i, action='selectDestination'))
        elif flag:
            events.append(dict(warp=i, action='EFFECT_RETURN1', offset=[0, 48, 0], sound='SKILL_SOUND_LEARN'))
            m['warnings'].append('EFFECT_RETURN1 needs a client-side particle system')
    if m['environment'].get('State') == 'FIELD_STATE_FOREST':
        ini = configparser.ConfigParser()
        ini.read(client / 'Effect/AnimationData/BanDi1.ini')
        anim = ini['ANIMATION']
        ini.read(asset(client / 'Effect/ImageData', anim['DataFile']))
        base = asset(client, ini['IMAGE']['Name'])
        frames = []
        for n in range(1, ini['IMAGE'].getint('Count') + 1):
            name = f'particles/bandi{n}.png'
            sprite(base.with_name(f'{base.stem}{n}.tga'), out / name)
            frames.append(name)
        seq = {key: list(map(int, anim[key].split(','))) for key in ('ImageNum', 'Delay', 'BlendValue')}
        events.append(dict(action='EFFECT_BANDI1', anchor='player', nightOnly=True,
                           counterMask=511, timeMsMask=8, count=20, size=[3, 3],
                           randomModulus=10000, offset=[-5000, 0, -5000], scale=[22/256, 3/256, -22/256],
                           frames=frames, blend=anim.getint('BlendType'), startBlend=anim.getint('StartBlendValue'), **seq))
    return events


def read_glb(path):
    data = path.read_bytes()
    size = struct.unpack_from('<I', data, 12)[0]
    return json.loads(data[20:20+size]), bytearray(data[28+size:])


def scroll(form):
    if form == 4 or 6 <= form <= 14:
        return 256, (1 if form == 4 else form - 4) / 256
    if 15 <= form <= 18:
        mask = 65535 >> (22 - form)
        return mask + 1, 1 / mask
    return 0, 0


def animate(path, doc, buf, tracks):
    # Shared loop length keeps all layers on the same legacy millisecond clock.
    period = max(p for _, p, _ in tracks)
    def accessor(values, kind, count):
        start = len(buf)
        buf.extend(struct.pack(f'<{len(values)}f', *values))
        doc['bufferViews'].append(dict(buffer=0, byteOffset=start, byteLength=len(buf)-start))
        acc = dict(bufferView=len(doc['bufferViews'])-1, componentType=5126, count=count, type=kind)
        if kind == 'SCALAR':
            acc.update(min=[0], max=[values[-1]])
        doc['accessors'].append(acc)
        return len(doc['accessors']) - 1

    clock = accessor([i * .064 for i in range(period+1)], 'SCALAR', period+1)
    anim = dict(name='UV_scroll', channels=[], samplers=[], extras=dict(loop=True))
    for ext in ('KHR_texture_transform', 'KHR_animation_pointer'):
        if ext not in doc.setdefault('extensionsUsed', []):
            doc['extensionsUsed'].append(ext)
    for idx, steps, delta in tracks:
        tex = doc['materials'][idx]['pbrMetallicRoughness']['baseColorTexture']
        tex.setdefault('extensions', {})['KHR_texture_transform'] = dict(offset=[0, 0])
        ptr = f'/materials/{idx}/pbrMetallicRoughness/baseColorTexture/extensions/KHR_texture_transform/offset'
        target = dict(path='pointer', extensions=dict(KHR_animation_pointer=dict(pointer=ptr)))
        values = [x for i in range(period+1) for x in ((i % steps)*delta, 0)]
        output = accessor(values, 'VEC2', period+1)
        anim['channels'].append(dict(target=target, sampler=len(anim['samplers'])))
        anim['samplers'].append(dict(input=clock, output=output, interpolation='STEP'))
    doc.setdefault('animations', []).append(anim)
    save_glb(path, doc, buf)


def retime_skin(path, doc, buf):
    # --bones uses 4800 ticks/s. Stage objects advance at 2000 ticks/s.
    inputs = set()
    for anim in doc.get('animations', []):
        anim.setdefault('extras', {})['loop'] = True
        inputs.update(s['input'] for s in anim['samplers'])
    for index in inputs:
        acc = doc['accessors'][index]
        view = doc['bufferViews'][acc['bufferView']]
        start = view.get('byteOffset', 0) + acc.get('byteOffset', 0)
        for i in range(acc['count']):
            pos = start + i * view.get('byteStride', 4)
            time = struct.unpack_from('<f', buf, pos)[0] * 2.4
            struct.pack_into('<f', buf, pos, time)
        for key in ('min', 'max'):
            if key in acc:
                acc[key][0] *= 2.4
    save_glb(path, doc, buf)


def save_glb(path, doc, buf):
    doc['buffers'][0]['byteLength'] = len(buf)
    body = json.dumps(doc, separators=(',', ':')).encode()
    body += b' ' * (-len(body) % 4)
    path.write_bytes(struct.pack('<4sIII4s', b'glTF', 2, 28+len(body)+len(buf), len(body), b'JSON')
                     + body + struct.pack('<I4s', len(buf), b'BIN\0') + buf)


def terrain_data(m, out):
    path = out / 'terrain.glb'
    doc, buf = read_glb(path)
    images, materials, tracks = [], [], []
    for i, image in enumerate(doc.get('images', [])):
        view = doc['bufferViews'][image['bufferView']]
        offset = view.get('byteOffset', 0)
        name = f'textures/{i:04}.png'
        if image['mimeType'] != 'image/png':
            raise ValueError(image['mimeType'])
        (out / name).write_bytes(buf[offset:offset+view['byteLength']])
        images.append(name)
    used = {p.get('material') for mesh in doc['meshes'] for p in mesh['primitives']}
    for i, mat in enumerate(doc.get('materials', [])):
        if i not in used:
            continue
        layers = mat.get('extras', {}).get('legacyUv', [])
        for layer in layers:
            data = dict(material=i, **layer)
            if layer['texture'] < 0:
                m['warnings'].append(f'Material {i} ({mat.get("name")}): missing UV layer {layer["texCoord"]}')
            else:
                data['file'] = images[doc['textures'][layer['texture']]['source']]
                steps, delta = scroll(layer['form'])
                if steps:
                    data.update(stepMs=64, periodSteps=steps, uPerStep=delta)
                    if not layer['texCoord']:
                        tracks.append((i, steps, delta))
                elif layer['form']:
                    m['warnings'].append(f'Material {i}: unsupported form {layer["form"]}')
            materials.append(data)
    if tracks:
        animate(path, doc, buf, tracks)
    lights = doc['scenes'][0].get('extras', {}).get('legacyLights', [])
    return lights, dict(images=images, layers=materials, animatedBaseLayers=len(tracks))


def write(path, value):
    path.write_text(json.dumps(value, indent=2, ensure_ascii=False) + '\n', encoding='utf8')


def package(args, m, out):
    for folder in ('audio', 'animations', 'textures', 'particles'):
        (out / folder).mkdir()
    field = args.client / 'Field'
    terrain = asset(field, m['file'])
    subprocess.run([args.exe, '--input', terrain, '--output', out / 'terrain.glb',
                    '--collision-output', out / 'collision.glb'], check=True)
    lights, materials = terrain_data(m, out)
    objects = []
    for idx, name in enumerate(m['objects']):
        obj = asset(field, name)
        rel = f'animations/{idx:03}-{obj.stem}.glb'
        if not obj.is_file():
            m['warnings'].append('Missing object ' + name)
            continue
        mode = ['--stage-object']
        if idx in m['skinned']:
            if not obj.with_suffix('.smb').is_file():
                m['warnings'].append('Missing skeleton ' + name)
                continue
            mode = ['--bones', obj.with_suffix('.smb')]
        subprocess.run([args.exe, *mode, '--input', obj, '--output', out / rel], check=True)
        doc, buf = read_glb(out / rel)
        if idx in m['skinned']:
            retime_skin(out / rel, doc, buf)
        objects.append(dict(file=rel, source=name, clips=[a.get('name') for a in doc.get('animations', [])]))
    m['environment'].update(dayHour=4, darknessHour=23)
    files = dict(lights=lights, materials=materials, environment=m['environment'],
                 portals=dict(gates=m['gates'], warps=m['warps']),
                 audio=audio(m, args.source, args.client, out), effects=effects(m, args.client, out))
    for key, data in files.items():
        write(out / (key + '.json'), data)
    if not (out / 'collision.glb').is_file():
        raise ValueError('Missing collision geometry')
    manifest = dict(version=1, id=m['id'], source=m['file'], coordinates='glTF Y-up, legacy (x,y,-z)',
                    terrain='terrain.glb', collision='collision.glb', objects=objects,
                    resources={k: k+'.json' for k in files}, warnings=m['warnings'])
    write(out / 'map.json', manifest)
    print(f'{m["file"]}: {len(objects)} objects, {len(lights)} lights, {len(m["warnings"])} warnings')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path, default=Path('source/src/master'))
    parser.add_argument('--client', type=Path, default=Path('client'))
    parser.add_argument('--exe', type=Path, default=Path(__file__).with_name('AssetExporter.exe'))
    parser.add_argument('--output', type=Path)
    group = parser.add_mutually_exclusive_group(required=True)
    group.add_argument('--list', action='store_true')
    group.add_argument('--map', type=int)
    group.add_argument('--all', action='store_true')
    args = parser.parse_args()
    maps = fields(args.source)
    if args.list:
        for i, m in maps.items():
            print(i, m['file'], len(m['objects']))
        return
    if not args.output or (not args.all and args.map not in maps):
        parser.error('Specify --output and a valid map number from --list or --all')
    if args.output.exists():
        parser.error('Use a new output directory to avoid overwriting previous exports')
    args.output.parent.mkdir(parents=True, exist_ok=True)
    if args.all:
        args.output.mkdir()
    failures = {}
    def build(i):
        target = args.output / str(i) if args.all else args.output
        try:
            with tempfile.TemporaryDirectory(dir=target.parent) as work:
                temp = Path(work) / 'package'
                temp.mkdir()
                package(args, maps[i], temp)
                temp.rename(target)
        except (OSError, ValueError, KeyError, subprocess.CalledProcessError, struct.error) as exc:
            if not args.all:
                raise
            failures[i] = str(exc)
    if not args.all:
        build(args.map)
    else:
        with ThreadPoolExecutor(max_workers=3) as pool:
            list(pool.map(build, maps))
        write(args.output / 'report.json', {i: dict(file=m['file'], error=failures.get(i), warnings=m['warnings'])
                                            for i, m in maps.items()})
        if failures:
            raise SystemExit(f'{len(failures)} maps failed. See report.json')


if __name__ == '__main__':
    main()
