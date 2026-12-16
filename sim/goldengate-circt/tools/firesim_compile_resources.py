#!/usr/bin/env python3
"""Publish complete FireSim SV, include and DPI resources.

Keep the existing compiler bootstrap API stable for immutable native matrix
runners. This entrypoint replaces only publication/output-cache handling and
delegates compiler builds, CLI parsing and frontend execution to that bootstrap.
"""
import json
from pathlib import Path
import shutil
import firesim_compile as _bootstrap
from firesim_compile import (SUFFIXES, checked_owned, compiler, copy_atomic,
                             digest, installation_identity, locked, matches,
                             record, write_json)
import publication_resources
import verify_blackboxes
import verify_resource_headers

VERSION = 2

def output_names(base, platform):
    names = [base + suffix for suffix in SUFFIXES]
    if platform == 'f2':
        names.append(base + '.f2-cpu-stream-protocol.json')
    names.extend(['post-bridge-extraction.json', base + '.dpi-sources.f'])
    return names

def reusable(receipt, request, output, required, base):
    try:
        old = json.loads(receipt.read_text())
        if (old['version'] != VERSION or old['backend'] != 'circt' or
                old['request'] != request or set(required) - set(old['outputs'])):
            return False
        payload = old['resource_payload']
        if not matches(payload):
            return False
        payload_record = json.loads(Path(payload['path']).read_text())
        payload_names = set(payload_record['outputs']) | {base + '.resource-payload.json'}
        if set(old['payload_outputs']) != payload_names:
            return False
        expected = set(required) | payload_names | {path.name for path in output.glob(base + '.*.ipgen.tcl')}
        protocol = base + '.f2-cpu-stream-protocol.json'
        if (output / protocol).exists():
            expected.add(protocol)
        if set(old['outputs']) != expected:
            return False
        for name, item in old['outputs'].items():
            destination = output / name
            if (Path(name).name != name or destination.is_symlink() or
                    item.get('path') != str(destination) or not matches(item)):
                return False
        listing = output / 'circt-ingestion/firrtl_black_box_resource_files.f'
        current_listing = record(listing) if listing.exists() else None
        if old['resource_listing'] != current_listing:
            return False
        paths = [str(Path(line.strip()).resolve()) for line in listing.read_text().splitlines()
                 if line.strip()] if listing.exists() else []
        if [item['path'] for item in old['resources']] != paths:
            return False
        if any(not matches(item) for item in old['resources']):
            return False
        if old['resource_dependencies'] != payload_record['input_sha256']:
            return False
        if any(digest(Path(path)) != sha for path, sha in old['resource_dependencies'].items()):
            return False
        if set(output.glob(base + '.*.ipgen.tcl')) != {
                output / name for name in old['outputs'] if name.endswith('.ipgen.tcl')}:
            return False
        return True
    except (OSError, KeyError, TypeError, ValueError, AttributeError):
        return False

def compile_design(options):
    output = options.output_dir.resolve()
    output.mkdir(parents=True, exist_ok=True)
    receipt = output / '.goldengate-circt-complete.json'
    with locked(output / '.goldengate-circt.lock'):
        publisher = record(Path(__file__))
        helper_records = [record(Path(module.__file__)) for module in
                          (_bootstrap, publication_resources, verify_blackboxes, verify_resource_headers)]
        try:
            binary, identity = compiler(options)
        except BaseException:
            receipt.unlink(missing_ok=True)
            raise
        if publisher != record(Path(__file__)):
            receipt.unlink(missing_ok=True)
            raise RuntimeError('publication helper changed during compiler bootstrap')
        flags = options.flags[1:] if options.flags[:1] == ['--'] else options.flags
        request = dict(compiler=identity, firrtl=record(options.input),
                       annotations=record(options.annotations), platform=options.platform,
                       platform_config=options.platform_config, base=options.base,
                       output_dir=str(output), flags=flags, publisher=publisher,
                       resource_helpers=helper_records)
        required = output_names(options.base, options.platform)

        def unchanged():
            return (record(options.input) == request['firrtl'] and
                    record(options.annotations) == request['annotations'] and
                    record(binary) == request['compiler']['binary'] and
                    record(Path(__file__)) == publisher and
                    all(matches(item) for item in helper_records) and
                    installation_identity(options.circt_prefix) == identity['configuration']['installation'])

        if reusable(receipt, request, output, required, options.base):
            if not unchanged():
                receipt.unlink(missing_ok=True)
                raise RuntimeError('compiler inputs changed while validating cached outputs')
            print('Reusing complete CIRCT RTL and driver collateral: ' + str(receipt), flush=True)
            return

        # A failed or interrupted invocation cannot leave a successful receipt.
        # Final files remain unchanged until the new compiler invocation succeeds.
        previous_outputs = {}
        if receipt.exists():
            try:
                previous_outputs = json.loads(receipt.read_text()).get('outputs', {})
            except (OSError, ValueError, AttributeError):
                pass
        receipt.unlink(missing_ok=True)
        ingestion = output / 'circt-ingestion'
        if ingestion.is_symlink():
            raise ValueError('CIRCT ingestion directory must not be a symlink')
        if ingestion.exists():
            shutil.rmtree(ingestion)
        ingestion.mkdir()
        argv = [str(binary), str(options.input.resolve()), '--annotation-file',
                str(options.annotations.resolve()), '--output-dir', str(ingestion),
                '--compile-baseline', '--platform-config', options.platform_config,
                '--output-filename-base', options.base, *flags]
        print('Compiling CIRCT RTL and driver collateral', flush=True)
        checked_owned(argv, phase='design-compile')
        if not unchanged():
            raise RuntimeError('compiler inputs changed during compilation; no result was published')

        sources = {name: ingestion / name for name in required
                   if name != options.base + '.dpi-sources.f'}
        sources['post-bridge-extraction.json'] = ingestion / 'post-bridge-extraction-all.json'
        protocol = options.base + '.f2-cpu-stream-protocol.json'
        if (ingestion / protocol).is_file():
            sources[protocol] = ingestion / protocol
        sources.update({path.name: path for path in ingestion.glob(options.base + '.*.ipgen.tcl')})
        for path in sources.values():
            if not path.is_file() or path.is_symlink():
                raise ValueError('missing compiler output: ' + str(path))
        for suffix in ('.sv', '.const.h', '.const.vh', '.memory-origins.json'):
            if not (ingestion / (options.base + suffix)).stat().st_size:
                raise ValueError('empty compiler output: ' + options.base + suffix)
        for name, path in sources.items():
            if name.endswith('.json') and not isinstance(json.loads(path.read_text()), (dict, list)):
                raise ValueError('invalid JSON compiler collateral: ' + str(path))

        resources = []
        listing = ingestion / 'firrtl_black_box_resource_files.f'
        if listing.exists():
            for line in listing.read_text().splitlines():
                if line.strip():
                    path = Path(line.strip()).resolve(strict=True)
                    if path == sources[options.base + '.sv']:
                        raise ValueError('blackbox list references simulator RTL')
                    resources.append(record(path))
        # Stage typed resources before replacing any public output. The native
        # resource list also contains C/C++ and memory configuration resources;
        # only SV compilation units may be appended to the simulator RTL.
        payload_dir = ingestion / 'publication-payload'
        payload = publication_resources.stage(options.input, options.annotations,
                                              ingestion, payload_dir, options.base)
        payload_names = set(payload['outputs']) | {options.base + '.resource-payload.json'}
        for name in payload_names:
            if name in sources and name != options.base + '.sv':
                raise ValueError('resource collides with compiler collateral: ' + name)
            sources[name] = payload_dir / name
        if not unchanged() or any(not matches(item) for item in resources):
            raise RuntimeError('compiler inputs or resources changed during publication')
        # Remove only unchanged files owned by the previous receipt. A changed
        # user file is never silently deleted when a new target drops a resource.
        stale = []
        for name, item in previous_outputs.items():
            if name in sources:
                continue
            path = output / name
            if Path(name).name != name or item.get('path') != str(path):
                raise ValueError('invalid previous public resource path')
            if path.exists() or path.is_symlink():
                if path.is_symlink() or not matches(item):
                    raise RuntimeError('changed previous resource would be removed: ' + name)
                stale.append(path)
        for name, source in sources.items():
            copy_atomic(source, output / name)
        for path in stale:
            path.unlink()
        for old in output.glob(options.base + '.*.ipgen.tcl'):
            if old.name not in sources:
                old.unlink()
        if protocol not in sources:
            (output / protocol).unlink(missing_ok=True)
        write_json(receipt, dict(version=VERSION, backend='circt', request=request,
                                argv=argv, resources=resources,
                                resource_listing=record(listing) if listing.exists() else None,
                                resource_payload=record(output / (options.base + '.resource-payload.json')),
                                resource_dependencies=payload['input_sha256'],
                                payload_outputs=sorted(payload_names),
                                outputs={name: record(output / name) for name in sources}))

def main():
    # Bootstrap functions resolve these names in their owning module. Install
    # the publication policy only for this invocation; readers importing the
    # legacy native-output inventory keep its original contract.
    replacements = dict(VERSION=VERSION, output_names=output_names,
                        reusable=reusable, compile_design=compile_design,
                        compiler=compiler)
    previous = {name: getattr(_bootstrap, name) for name in replacements}
    try:
        for name, value in replacements.items():
            setattr(_bootstrap, name, value)
        return _bootstrap.main()
    finally:
        for name, value in previous.items():
            setattr(_bootstrap, name, value)


if __name__ == '__main__':
    raise SystemExit(main())
