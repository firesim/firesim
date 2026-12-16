#!/usr/bin/env python3
"""Audit compilation units and separately exported blackbox include headers.

The original auditor remains pinned by running sweeps. This additive auditor
retains its checks for every compilation unit and verifies header collateral
beside those units without requiring headers to be compiled independently.
"""
import argparse
import json
from pathlib import Path

import verify_blackboxes


HEADER_SUFFIXES = {'.h', '.hh', '.hpp', '.hxx', '.vh', '.svh'}


def audit(source, annotations, candidate, base="FireSim-generated"):
    result = verify_blackboxes.audit(source, annotations, candidate, base)
    candidate = Path(candidate).resolve()
    remaining, headers = [], {}
    for error in result['errors']:
        filename = error.get('file', '')
        if (error.get('reason') != 'required source absent or duplicated in resource list'
                or error.get('paths') != [] or Path(filename).suffix not in HEADER_SUFFIXES):
            remaining.append(error)
            continue
        path = candidate / filename
        expected = result['required_files'][filename]
        if not path.is_file() or path.resolve().parent != candidate:
            remaining.append(dict(error, reason='required include header missing beside compilation units'))
            continue
        actual = verify_blackboxes.digest(path)
        formatting = next((key for key in [
            'sha256', 'without_terminal_lf_sha256', 'with_compiler_banner_sha256',
            'with_compiler_banner_without_terminal_lf_sha256']
            if expected.get(key) == actual), None)
        if formatting is None:
            remaining.append({'file': filename, 'reason': 'include header source bytes changed'})
            continue
        result['input_sha256'][str(path)] = actual
        headers[filename] = {'path': str(path), 'sha256': actual,
                             'source_sha256': expected['sha256'],
                             'formatting_match': formatting,
                             'compiled_as_separate_unit': False}
    result['errors'] = remaining
    result['status'] = 'passed' if not remaining else 'resource_gap'
    result['header_only_resources'] = headers
    result['base_verification_tool_sha256'] = result['verification_tool_sha256']
    result['verification_tool_sha256'] = verify_blackboxes.digest(__file__)
    result['scope'] = (
        'Every bound active source compilation unit remains subject to the original '
        'resource-list and byte checks. Bound include headers omitted from that list '
        'must exist beside compilation units with exactly the same admitted source '
        'bytes/formatting. Missing, changed, escaping or duplicated resources reject. '
        'Header availability does not prove conditional include resolution, external '
        'behavior, FAME clock semantics, SDK or FPGA correctness.')
    assert all(verify_blackboxes.digest(p) == h for p, h in result['input_sha256'].items())
    return result


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path, required=True)
    parser.add_argument('--annotations', type=Path, required=True)
    parser.add_argument('--candidate', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    if args.output.exists():
        raise ValueError('Choose a new audit output')
    result = audit(args.source, args.annotations, args.candidate)
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(json.dumps(result, indent=2) + '\n')
    print(result['status'], 'include headers', len(result['header_only_resources']),
          'errors', result['errors'])
    raise SystemExit(0 if result['status'] == 'passed' else 1)
