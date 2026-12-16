#!/usr/bin/env python3
"""Build the source-bound Ara resource from a complete, locked source checkout.

This packages the original implementations; it does not fetch dependencies,
change hardware, derive new dependency contracts or modify a frontend JAR.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess


INCLUDE_DIRS = [
    'hardware/include', 'hardware/deps/axi/include',
    'hardware/deps/common_cells/include', 'hardware/deps/apb/include',
    'hardware/deps/cva6/common/local/util',
]


def digest(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def mask(text):
    # Preserve both character offsets and physical source lines. Tool pragmas
    # are retained in the output and ignored only for declaration analysis.
    return re.sub(r'/\*.*?\*/|//[^\n]*|"(?:\\.|[^"\\])*"',
                  lambda m: ''.join('\n' if c == '\n' else ' ' for c in m[0]),
                  text, flags=re.S)


def omit_unused_pads(text):
    masked = mask(text)
    blocks = {}
    opened = None
    for match in re.finditer(r'\b(?:module\s+(?:(?:automatic|static)\s+)?([A-Za-z_$][\w$]*)|endmodule)\b', masked):
        if match[1]:
            if opened is not None:
                raise ValueError('Nested module declaration')
            opened = (match[1], match.start())
        else:
            if opened is None or opened[0] in blocks:
                raise ValueError('Ambiguous module declaration')
            name, start = opened
            blocks[name] = (start, match.end())
            opened = None
    pads = {'pad_functional_pd', 'pad_functional_pu'}
    if opened is not None or not pads <= blocks.keys():
        raise ValueError('Incomplete original pad declarations')
    outside = list(masked)
    for name in pads:
        first, last = blocks[name]
        outside[first:last] = ' ' * (last - first)
    outside = ''.join(outside)
    if any(re.search(r'\b' + name + r'\b', outside) for name in pads):
        raise ValueError('Unsupported legacy pad is referenced by original source')
    result = list(text)
    for name in pads:
        first, last = blocks[name]
        result[first:last] = ['\n' if c == '\n' else ' ' for c in text[first:last]]
    result = ''.join(result)
    if any(result[first:last] != text[first:last]
           for name, (first, last) in blocks.items() if name not in pads):
        raise ValueError('Original hardware body changed')
    return result, len(blocks) - len(pads)


def prepare(source_root, wrapper, filelist, output, verilator, manifest):
    source_root, wrapper, filelist, output = [Path(p).resolve() for p in
                                             [source_root, wrapper, filelist, output]]
    manifest = Path(manifest).resolve()
    expected = json.loads(manifest.read_text())
    if digest(filelist) != expected['original_filelist_sha256']:
        raise ValueError('Original Ara compilation-unit list changed')
    files = {}
    for name, sha in expected['source_files'].items():
        path = wrapper if name == 'AraBlackbox.sv' else source_root / name
        if not path.is_file():
            raise ValueError('Missing locked Ara source: ' + name)
        if digest(path) != sha:
            raise ValueError('Locked Ara source changed: ' + name)
        files[name] = path
    units = filelist.read_text().splitlines()
    if any(name not in files for name in units) or len(units) != len(set(units)):
        raise ValueError('Compilation units are absent or duplicated')
    if output.exists():
        raise ValueError('Choose a new resource output directory')
    output.mkdir(parents=True)
    absolute = output / 'original-files.f'
    absolute.write_text(''.join(str(files[name]) + '\n' for name in units + ['AraBlackbox.sv']))
    pins = {str(p): digest(p) for p in [Path(__file__), manifest, filelist, absolute, *files.values()]}
    profiles = {}
    counts = {}
    commands = {}
    for mode in ['verilator', 'physical']:
        command = [str(verilator), '--pp-comments', *(['-UVERILATOR'] if mode == 'physical' else []),
                   '-E', '-P', '-DSYNTHESIS', '-DCOMMON_CELLS_ASSERTS_OFF',
                   *['-I' + str(source_root / name) for name in INCLUDE_DIRS], '-f', str(absolute)]
        run = subprocess.run(command, capture_output=True, text=True)
        (output / (mode + '-preprocess.log')).write_text(run.stderr)
        if run.returncode:
            raise ValueError('Original ' + mode + ' preprocessing failed; see retained log')
        text, unchanged = omit_unused_pads(run.stdout)
        if 'translate_off' not in text or 'translate_on' not in text:
            raise ValueError('Original synthesis pragmas were lost')
        profiles[mode] = text.encode()
        counts[mode] = unchanged
        commands[mode] = command
    header = ['// Original Ara source closure for FireSim; original per-file notices are retained.',
              '// Both source implementations preserve all original comments and tool pragmas.',
              '// Provenance of original source/include files (original project SRAM patch applied):']
    header += ['// SOURCE ' + name + ' SHA256 ' + sha
               for name, sha in sorted(expected['source_files'].items())]
    body = ('\n'.join(header) + '\n').encode() + b'`ifdef VERILATOR\n' + profiles['verilator']
    body += b'\n`else\n' + profiles['physical'] + b'\n`endif\n'
    sha = hashlib.sha256(body).hexdigest()
    if sha != expected['bundle_sha256']:
        raise ValueError('Generated Ara source identity is unsupported; revalidate the source contracts')
    if not all(digest(p) == h for p, h in pins.items()):
        raise ValueError('Original source changed during preprocessing')
    target = output / 'AraBlackbox.sv'
    target.write_bytes(body)
    record = dict(status='prepared_exact_source_bound_Ara_resource', bundle=str(target),
                  bundle_sha256=sha, input_sha256=pins, commands=commands,
                  unchanged_module_bodies=counts,
                  scope='Exact locked original source bundle with both physical and VERILATOR implementations and original synthesis pragmas. Two unreferenced legacy pad definitions omitted after reference checks. Native target, source dependency, SDK, resource consumer and runtime verification are separate.',
                  full_matrix_complete=False)
    (output / 'verification.json').write_text(json.dumps(record, indent=2) + '\n')
    return record


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source-root', type=Path, required=True)
    parser.add_argument('--wrapper', type=Path, required=True)
    parser.add_argument('--filelist', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--verilator', default='verilator')
    parser.add_argument('--manifest', type=Path, default=Path(__file__).with_name('ara_sources.json'))
    args = parser.parse_args()
    record = prepare(args.source_root, args.wrapper, args.filelist, args.output, args.verilator, args.manifest)
    print(record['status'], record['bundle_sha256'])


if __name__ == '__main__':
    main()
