"""Compile the converter's index and supplemental resources from a verified desktop conversion."""
import argparse
import hashlib
from pathlib import Path
import struct
import sys
import zlib


def crc(path):
    checksum = 0
    with path.open('rb') as source:
        while block := source.read(1048576):
            checksum = zlib.crc32(block, checksum)
    return checksum


def directory6(path):
    from pbg3_archive import Bits
    data = path.read_bytes()
    header = Bits(data, 4)
    count, end = header.integer(), header.integer()
    bits = Bits(data, end)
    entries = []
    for _ in range(count):
        _, _, _, offset, size = (bits.integer() for _ in range(5))
        name = bytearray()
        while value := bits.read(8):
            name.append(value)
        entries.append((offset, size, name.decode('ascii').lower()))
    return entries, end


def directory7(path):
    from archive import Archive
    arc = Archive(path)
    entries = sorted((pos, size, name) for name, (pos, size) in arc.entries.items())
    return entries, struct.unpack_from('<I', arc.data, 8)[0]


def music_index(game, assets, original):
    if game == 6:
        return
    if game == 7:
        from archive import Archive
        fmt = Archive(original / 'th07.dat').read('thbgm.fmt')
    else:
        fmt = (assets / 'thbgm.fmt').read_bytes()
    for pos in range(0, len(fmt)-51, 52):
        if not fmt[pos]:
            break
        name, offset, _, loop, size = struct.unpack_from('<16s4I', fmt, pos)
        yield name.split(b'\0')[0].decode().lower()[:-4], (offset, loop//4, size//4)


def wave_start(path):
    with path.open('rb') as f:
        f.seek(12)
        while True:
            tag, n = struct.unpack('<4sI', f.read(8))
            if tag == b'data':
                return f.tell()
            f.seek(n + (n & 1), 1)


def build(args, out):
    game, root, assets = args.game, args.original, args.assets
    sys.path.insert(0, str(args.tools))
    tracks = dict(music_index(game, assets, root))
    music_dir = 'music' if game == 8 else 'audio'
    music = sorted((assets / music_dir).glob('*.ndsp'))
    if len(music) != {6: 17, 7: 20, 8: 21}[game]:
        raise ValueError('Incomplete desktop conversion')
    classic = game == 6 and (root/'th06CM.dat').is_file()
    if classic:
        from pkgl_archive import unpack as unpack_classic, key_from_seed
        from classic_anm import normalize as map_sprites
        if args.output.name != 'classic.bin':
            raise ValueError('Use classic.bin alongside converter.bin for Steam Classic')
        common = args.output.with_name('converter.bin').read_bytes()
        inputs = [root/f'th06{suffix}.dat' for suffix in ('CM','ED','FN','IN','MD','ST','TL')]
        inputs.extend(root/'bgm'/f'{track.stem}.wav' for track in music)
    elif game == 6:
        from pbg3_archive import archives, unpack
        inputs = list(archives(root))
        if len(inputs) != 6:
            raise ValueError('Expected all six original PBG3 archives')
        inputs.extend(root / 'bgm' / f'{track.stem}.wav' for track in music)
    else:
        inputs = [root / f'th0{game}.dat', root / 'thbgm.dat']

    def line(*values):
        out.write(('\t'.join(map(str, values))+'\n').encode('utf8'))

    line('CTR1', game)
    for path in inputs:
        line('input', path.relative_to(root).as_posix(), path.stat().st_size, crc(path))
    if classic:
        original = {}
        for index, path in enumerate(inputs[:7]):
            directory = {}
            original.update(unpack_classic(path, index=directory))
            for name, (offset, length, size, flags, seed) in directory.items():
                line('classic', name, index, offset, length, size, flags, key_from_seed(seed).hex())
        # Reuse the desktop mapper for sprite IDs, rounding and removed slots.
        sheets = {p.name:p.read_bytes() for p in (assets/'data').glob('*.png')}
        mappings = {}
        map_sprites({**original, **sheets}, args.tools/'converter/resources', mappings=mappings)
    elif game in (6, 7):
        for index, path in enumerate(inputs[:6 if game == 6 else 1]):
            entries, end = (directory6 if game == 6 else directory7)(path)
            for i, (offset, size, name) in enumerate(entries):
                next_offset = entries[i+1][0] if i+1 < len(entries) else end
                line('entry', name, index, offset, next_offset-offset, size)
    for item in sorted(assets.iterdir()):
        size = item.stat().st_size if item.is_file() else sum(f.stat().st_size for f in item.rglob('*') if f.is_file())
        line('output', item.name, size)
    for path in sorted(assets.rglob('*')):
        if path.is_file() and path.name != 'asset-version.txt':
            line('check', path.relative_to(assets).as_posix(), path.stat().st_size, crc(path))
    line('begin')
    if game == 6:
        if not classic:
            original = {}
            for archive in inputs[:6]:
                original.update({k.lower():v for k,v in unpack(archive).items()})
        for path in sorted((assets/'data').iterdir()):
            data = path.read_bytes()
            if classic and path.suffix in ('.png', '.jpg'):
                width, height = struct.unpack_from('>II', data, 16)
                compressed = bytearray()
                pos = 8
                while pos < len(data):
                    size, tag = struct.unpack_from('>I4s', data, pos)
                    if tag == b'IDAT':
                        compressed.extend(data[pos+8:pos+8+size])
                    pos += 12 + size
                filters = zlib.decompress(compressed)[::width*4+1]
                if len(filters) != height:
                    raise ValueError(path)
                rects = mappings.get(path.name, [])
                line('dds', path.name, width, height, len(rects))
                out.write(filters)
                for rect in rects:
                    out.write(struct.pack('<8i', *rect))
                original[path.name] = data
                continue
            old = original[path.name.lower()]
            if data != old:
                if path.suffix != '.std' and not (classic and path.suffix in ('.anm', '.end')):
                    raise ValueError(f'Unexpected retail edit {path}')
                compressor = zlib.compressobj(zdict=old)
                patch = compressor.compress(data) + compressor.flush()
                line('stage', path.name, len(data), len(patch))
                out.write(patch)
            else:
                line('raw', path.name)
        fitted = {p.stem+'.jpg' for p in (args.tools/'converter/resources/backgrounds').glob('*.png')}
        fitted.update(p.stem for p in (args.tools/'converter/resources/bundled-assets/textures').glob('*.bin'))
        for path in sorted((assets/'textures').glob('*.bin')):
            if path.stem in original and path.stem not in fitted:
                line('texture', path.stem)
    elif game == 7:
        line('pack')
        for old in sorted((assets/'variants').glob('*-old/textures/*.anm')):
            new = Path(str(old).replace('-old', '-new'))
            original = old.read_bytes()[-131072:]
            modern = new.read_bytes()
            at = modern.index(original)
            extra = modern[:at] + modern[at+len(original):]
            packed = zlib.compress(extra)
            line('player', old.name, old.relative_to(assets).as_posix(), new.relative_to(assets).as_posix(),
                 at, len(extra), len(packed))
            out.write(packed)
    else:
        for path in sorted(assets.glob('*.anm')):
            data, pos, index = path.read_bytes(), 0, 0
            keys = []
            while True:
                advance = struct.unpack_from('<I', data, pos+56)[0]
                keys.append(hashlib.sha256(f'{path.name}:{index}'.encode()).hexdigest()[:16])
                if not advance:
                    break
                pos += advance
                index += 1
            line('animation', path.name, *keys)
        for path in sorted(assets.iterdir()):
            if path.suffix == '.p8t':
                line('image', path.stem)
            elif path.suffix in ('.ecl','.end','.std','.sht','.rpy','.txt','.dat','.fmt','.ver') and path.name != 'asset-version.txt':
                line('raw', path.name)
        line('soundtrack')
    for path in sorted((assets if game == 8 else assets/'audio').glob('*.pcm')):
        line('effect', path.stem)
    for index, path in enumerate(music):
        with path.open('rb') as f:
            header = f.read(92)
        if game == 6:
            file = len(inputs) - len(music) + index
            start = wave_start(inputs[file])
            loop, frames = struct.unpack('<II', (assets/'data'/f'{path.stem}.pos').read_bytes()[:8])
        else:
            file = 1
            start, loop, frames = tracks[path.stem]
        if header[:4] != b'NDSP' or struct.unpack_from('<I', header, 24)[0] != frames:
            raise ValueError(path)
        gain = {6:92, 7:91, 8:93}[game]
        line('track', path.relative_to(assets).as_posix(), file, start, loop, gain)
        out.write(header)
    for path in sorted(assets.rglob('*')):
        if not path.is_file():
            continue
        name = path.relative_to(assets).as_posix()
        if game == 6:
            if name.startswith(('data/', 'audio/', 'variants/sound-Original/audio/')):
                continue
            if name.startswith('textures/') and path.stem in original and path.stem not in fitted:
                continue
            if not name.startswith(('textures/', 'variants/', 'ui/')) and path.suffix not in ('.ttf','.otf'):
                continue
        elif game == 7:
            if name.startswith(('audio/', 'th07.pack', 'th07.dat','thbgm.dat','variants/')) or path.suffix not in ('.bin','.tex','.pack','.ttc'):
                continue
        else:
            continue
        data = path.read_bytes()
        packed = zlib.compress(data, 3)
        if classic:
            offset = common.find(packed)
            if offset >= 0:
                line('shared', name, len(data), len(packed), offset)
                continue
        line('resource', name, len(data), len(packed))
        out.write(packed)
    line('version', (assets/'asset-version.txt').read_text().strip())


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('game', type=int, choices=(6,7,8))
    for arg in ('tools','original','assets','output'):
        parser.add_argument(arg, type=Path)
    args = parser.parse_args()
    args.output.parent.mkdir(exist_ok=True)
    with args.output.open('wb') as out:
        build(args, out)
