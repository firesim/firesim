"""Conservative current-input dependencies of a complete flattened SV XML netlist.

No source or hardware is replaced. Procedure-wide read sets deliberately retain
extra paths across branches, loops, dynamic selects and overlapping writes.
Clocked storage cuts require an independent, monotone proof of clock provenance.
"""
from collections import Counter, defaultdict, deque
import xml.etree.ElementTree as ET

class DependencyError(ValueError):
    pass

def require(test, message):
    if not test:
        raise DependencyError(message)

# No foreign calls, hidden procedural writes, unresolved hardware instances or
# unsupported AST nodes can be silently interpreted as a constant.
SCHEMA = set('verilator_xml files file module_files cells cell netlist module var instance const typedef initarray inititem topscope scope varscope assignalias varref always assign or sel sentree senitem assigndly cond logand if begin concat extend redor while gt mul add shiftl case caseitem not neq and comment lt lts extends arraysel gte replicate gts eqwild redand sub lte exprstmt insiderange jumpblock jumpgo display sformatf time scopename text stop jumplabel initial div divs clog2 muls rand xor redxor shiftr shiftrs negate ltes logor contassign powsu gtes package typetable basicdtype voiddtype refdtype unpackarraydtype range packarraydtype structdtype memberdtype enumdtype enumitem uniondtype paramtypedtype eq'.split())

def extract(path):
    variables, aliases, processes, types, constants = {}, [], [], {}, set()
    stack, modules, packages, instances = [], [], set(), []
    classes, class_packages, skipped_counts, class_depth = [], {}, Counter(), None
    counts, assignments = Counter(), Counter()
    latch_candidates, and_candidates = [], []
    def refs(e):
        return {v.get('name') for v in e.iter('varref')}
    def destinations(e):
        if e.tag == 'varref':
            return {e.get('name')}
        if e.tag in ('sel', 'arraysel'):
            return destinations(e[0])
        if e.tag == 'concat':
            return set().union(*(destinations(c) for c in e))
        raise DependencyError('unsupported assignment destination: ' + e.tag)
    def address_reads(e):
        if e.tag == 'varref':
            return set()
        if e.tag in ('sel', 'arraysel'):
            return address_reads(e[0]) | set().union(*(refs(c) for c in list(e)[1:]))
        if e.tag == 'concat':
            return set().union(*(address_reads(c) for c in e))
        raise DependencyError('unsupported assignment address: ' + e.tag)
    def semantic_reads(e):
        if e.tag in ('assign', 'assigndly', 'contassign'):
            require(len(e) == 2, 'invalid assignment arity')
            return refs(e[0]) | address_reads(e[1])
        if e.tag == 'varref':
            return {e.get('name')}
        return set().union(*(semantic_reads(c) for c in e))
    def unwrap(e):
        while e.tag in ('always', 'begin'):
            children = [c for c in e if c.tag != 'comment']
            if len(children) != 1:
                return None
            e = children[0]
        return e
    def low_clock_condition(e):
        if e.tag == 'not' and len(e) == 1 and e[0].tag == 'varref':
            return e[0].get('name')
        if e.tag == 'eq' and len(e) == 2:
            for a, b in [(e[0], e[1]), (e[1], e[0])]:
                if (a.tag == 'varref' and b.tag == 'const' and
                        b.get('name') in ("1'h0", "1'b0", "1'd0")):
                    return a.get('name')
        return None
    def process(e):
        clocks = []
        if e.tag == 'always':
            trees = e.findall('sentree')
            require(len(trees) <= 1, 'multiple sensitivity trees')
            for tree in trees:
                for event in tree:
                    require(event.tag == 'senitem' and event.get('edgeType') in ('POS', 'NEG')
                            and len(event) == 1 and event[0].tag == 'varref',
                            'unsupported sensitivity event')
                    clocks.append((event.get('edgeType'), event[0].get('name')))
        dest, n = set(), 0
        for a in e.iter():
            if a.tag not in ('assign', 'assigndly', 'contassign'):
                continue
            require(len(a) == 2, 'invalid assignment arity')
            dest |= destinations(a[1])
            assignments[a.tag] += 1
            n += 1
        processes.append(dict(kind=e.tag, location=e.get('loc'), clock=clocks,
                              targets=sorted(dest), reads=sorted(refs(e)),
                              semantic_reads=sorted(semantic_reads(e)), assignment_count=n))
        if (e.tag == 'contassign' and len(e) == 2 and e[1].tag == 'varref' and
                e[0].tag == 'and' and len(e[0]) == 2 and
                all(c.tag == 'varref' for c in e[0])):
            and_candidates.append(dict(output=e[1].get('name'),
                                       operands=[c.get('name') for c in e[0]], location=e.get('loc')))
        if e.tag == 'always' and not clocks and n == 1 and len(dest) == 1:
            body = unwrap(e)
            if body is not None and body.tag == 'if' and len(body) == 2:
                clock = low_clock_condition(body[0])
                write = unwrap(body[1])
                if (clock and write is not None and write.tag in ('assign', 'assigndly') and
                        len(write) == 2 and write[1].tag == 'varref'):
                    latch_candidates.append(dict(clock=clock, latch=write[1].get('name'),
                                                 data_reads=sorted(refs(write[0])), location=e.get('loc')))
    for event, e in ET.iterparse(path, events=('start', 'end')):
        if event == 'start':
            counts[e.tag] += 1
            stack.append(e)
            if e.tag == 'class' and class_depth is None:
                class_depth = len(stack)
                classes.append(dict(e.attrib))
            if class_depth is not None:
                skipped_counts[e.tag] += 1
                continue
            require(e.tag in SCHEMA | {'classpackage', 'queuedtype'}, 'unhandled XML operation: ' + e.tag)
            if e.tag == 'module':
                modules.append(dict(e.attrib))
            elif e.tag == 'package':
                packages.add(e.get('name'))
                if e.get('origName'):
                    packages.add(e.get('origName'))
            elif e.tag == 'instance':
                instances.append(dict(e.attrib))
            continue
        parent = stack[-2] if len(stack) > 1 else None
        if class_depth is not None:
            if len(stack) == class_depth:
                class_depth = None
            if parent is not None:
                parent.remove(e)
            e.clear()
            stack.pop()
            continue
        if e.tag == 'classpackage':
            # Class declarations are software definitions. Accept an unused
            # definition only when its package has no static state/code, and
            # no object reference/call is present in the hardware AST (those
            # operations remain absent from the supported schema).
            require(len(e) == 1 and e[0].tag == 'scope' and len(e[0]) == 0,
                    'class package contains static state or executable code')
            class_packages[e.get('name')] = dict(e.attrib)
            parent.remove(e)
            e.clear()
        elif e.tag == 'var' and parent is not None and parent.tag in ('module', 'package'):
            name = e.get('name')
            if parent.tag == 'package':
                name = parent.get('name') + '::' + name
            require(name and name not in variables, 'duplicate variable: ' + str(name))
            variables[name] = dict(e.attrib, name=name)
            if e.find('const') is not None or (e.find('initarray') is not None and not refs(e)):
                constants.add(name)
            parent.remove(e)
            e.clear()
        elif parent is not None and parent.tag == 'scope':
            if e.tag == 'assignalias':
                require(len(e) == 2 and all(c.tag == 'varref' for c in e),
                        'partial or unknown alias')
                aliases.append((e[0].get('name'), e[1].get('name')))
            elif e.tag in ('always', 'initial', 'contassign'):
                process(e)
            else:
                require(e.tag in ('varscope', 'scope'), 'unhandled scope statement: ' + e.tag)
            parent.remove(e)
            e.clear()
        elif parent is not None and parent.tag == 'typetable':
            key = e.get('id')
            require(key and key not in types, 'duplicate type')
            types[key] = ET.tostring(e, encoding='unicode')
            parent.remove(e)
            e.clear()
        stack.pop()
    require(len(modules) == 1 and modules[0].get('topModule') == '1',
            'require one complete flattened hardware module')
    require({c['name'] + '__Vclpkg' for c in classes} == set(class_packages),
            'unmatched unused class metadata')
    # Uninstantiated software tracer classes may leave queue type metadata.
    # Such a type cannot occur in any actual flattened hardware variable,
    # including through a struct, union, array, enum or reference type.
    type_edges, nonsynth_types = {}, set()
    for key, text in types.items():
        t = ET.fromstring(text)
        if t.tag == 'queuedtype':
            nonsynth_types.add(key)
        type_edges[key] = {value for e in t.iter() for name, value in e.attrib.items()
                           if name.endswith('dtype_id')}
    hardware_types = {v['dtype_id'] for v in variables.values() if '::' not in v['name']}
    used_variables = set().union(*(set(p['reads']) | set(p['targets']) for p in processes))
    used_variables.update(n for pair in aliases for n in pair)
    for name in used_variables:
        if name in variables:
            hardware_types.add(variables[name]['dtype_id'])
        else:
            candidates = [v for n, v in variables.items() if n.endswith('::' + name)]
            require(len(candidates) == 1, 'undeclared/ambiguous hardware type reference: ' + name)
            hardware_types.add(candidates[0]['dtype_id'])
    pending = list(hardware_types)
    while pending:
        key = pending.pop()
        require(key in types, 'missing hardware type metadata')
        require(key not in nonsynth_types, 'nonsynthesizable queue type reaches hardware')
        for child in type_edges[key]:
            if child not in hardware_types:
                hardware_types.add(child)
                pending.append(child)
    def encoded(name):
        return ''.join(c if c.isascii() and (c.isalnum() or c == '_')
                       else '__' + format(ord(c), '03x') for c in name)
    def metadata_instance(i):
        return (i['defName'] in packages or
                (i['name'] in class_packages and i['defName'] == encoded(i['name'])))
    require(all(metadata_instance(i) for i in instances),
            'unresolved hardware instance remains')
    require(all(assignments[tag] + skipped_counts[tag] == counts[tag]
                for tag in ('assign', 'assigndly', 'contassign')),
            'an assignment was omitted from procedure extraction')
    require(len(aliases) == counts['assignalias'], 'an alias was omitted')
    return dict(variables=variables, aliases=aliases, processes=processes, types=types,
                constants=sorted(constants), assignment_counts=dict(assignments),
                AST_counts=dict(counts), modules=modules, packages=sorted(packages), instances=instances,
                unused_classes=classes, empty_class_packages=class_packages,
                unused_class_AST_counts=dict(skipped_counts),
                unreferenced_nonsynth_type_metadata=sorted(nonsynth_types),
                low_phase_latch_candidates=latch_candidates, clock_and_candidates=and_candidates)


def analyze(raw, clocks, resets=()):
    variables, processes = raw['variables'], raw['processes']
    parent = {n: n for n in variables}
    package_names = defaultdict(list)
    for name in variables:
        if '::' in name:
            package_names[name.split('::', 1)[1]].append(name)
    def find(n):
        if n not in parent:
            candidates = package_names[n]
            require(len(candidates) == 1, 'undeclared/ambiguous variable: ' + n)
            n = candidates[0]
        while parent[n] != n:
            parent[n] = parent[parent[n]]
            n = parent[n]
        return n
    for a, b in raw['aliases']:
        parent[find(b)] = find(a)
    ports = [v for v in variables.values() if v.get('dir')]
    inputs = [v['name'] for v in ports if v['dir'] == 'input']
    outputs = [v['name'] for v in ports if v['dir'] == 'output']
    allowed_names = set(clocks) | set(resets)
    require(set(clocks) and allowed_names <= set(inputs), 'primary clock/reset must be input ports')
    for n in allowed_names:
        t = ET.fromstring(raw['types'][variables[n]['dtype_id']])
        require(t.tag == 'basicdtype' and t.get('left', '0') == t.get('right', '0'),
                'primary clock/reset is not one bit')
    safe = {find(n) for n in allowed_names}
    for n in inputs:
        require(find(n) not in safe or n in allowed_names, 'primary clock aliases a data input')
    roots = {find(n) for n in variables}
    input_roots = {find(n) for n in inputs}
    constant_roots = {find(n) for n in raw['constants']}
    require(all('semantic_reads' in p for p in processes), 'require extraction with explicit read/address provenance')
    rows = [dict(p, targets={find(n) for n in p['targets']}, reads={find(n) for n in p['reads']},
                 semantic_reads={find(n) for n in p['semantic_reads']},
                 event_roots={find(n) for _, n in p['clock']}) for p in processes]
    event_roots = set().union(*(p['event_roots'] for p in rows))
    writers = Counter(n for p in rows for n in p['targets'])
    reset_roots = {find(n) for n in resets}
    def one_bit(name):
        t = ET.fromstring(raw['types'][variables[name]['dtype_id']])
        return t.tag == 'basicdtype' and t.get('left', '0') == t.get('right', '0')
    gates = []
    for latch in raw.get('low_phase_latch_candidates', []):
        c, q = find(latch['clock']), find(latch['latch'])
        if (q in input_roots or writers[q] != 1 or
                not one_bit(latch['clock']) or not one_bit(latch['latch'])):
            continue
        for gate in raw.get('clock_and_candidates', []):
            out = find(gate['output'])
            if (out not in event_roots or out in input_roots or writers[out] != 1 or
                    not one_bit(gate['output']) or not all(one_bit(n) for n in gate['operands'])):
                continue
            if ({find(n) for n in gate['operands']} != {c, q} or c == q or
                    q in {find(n) for n in latch['data_reads']} or
                    out in {find(n) for n in latch['data_reads']}):
                continue
            gates.append(dict(output_clock=out, base_clock=c, enable_latch=q,
                              latch_location=latch['location'], gate_location=gate['location'],
                              rule='unique_low_phase_enable_latch_AND_clock'))
    history = []
    allowed_mask = sum(1 << i for i, n in enumerate(inputs) if n in allowed_names)
    def closure(safe):
        graph, clock_graph, state, initial = defaultdict(set), defaultdict(set), set(), set()
        for p in rows:
            if p['clock'] and p['event_roots'] <= safe:
                state |= p['targets']
            else:
                # Include all guards, both branch bodies, all dynamic addresses,
                # loop controls and early-exit paths. No procedural ordering or
                # killed assignment can remove an input from this abstraction.
                for n in p['targets']:
                    graph[n] |= p['reads']
                    if p['kind'] != 'initial':
                        clock_graph[n] |= p['semantic_reads']
            if p['kind'] == 'initial':
                initial |= p['targets']
        unknown = sorted(roots - set(graph) - state - input_roots - constant_roots)
        symbols = inputs + ['UNDRIVEN:' + n for n in unknown]
        masks = defaultdict(int)
        for i, n in enumerate(inputs):
            masks[find(n)] |= 1 << i
        for i, n in enumerate(unknown, len(inputs)):
            masks[n] |= 1 << i
        reverse = defaultdict(set)
        for dest, reads in graph.items():
            for src in reads:
                reverse[src].add(dest)
        queue, updates = deque(masks), 0
        while queue:
            src = queue.popleft()
            for dest in reverse[src]:
                value = masks[dest] | masks[src]
                if value != masks[dest]:
                    masks[dest] = value
                    queue.append(dest)
                    updates += 1
        def acyclic_clock_cone(root):
            # Procedure-wide data dependencies include write references on
            # purpose. For this additional clock-cycle check, use explicit
            # RHS/control/address reads, so a pure assignment is not mistaken
            # for a feedback loop. Unknown or self-sustaining clock feedback
            # must not justify cutting its own state.
            active, done = set(), set()
            stack = [(root, False)]
            while stack:
                node, leave = stack.pop()
                if leave:
                    active.remove(node)
                    done.add(node)
                    continue
                if node in done:
                    continue
                if node in active:
                    return False
                if node not in clock_graph:
                    if node not in input_roots | constant_roots | state | initial:
                        return False
                    done.add(node)
                    continue
                active.add(node)
                stack.append((node, True))
                stack.extend((child, False) for child in clock_graph[node])
            return True
        admissible = {n for n in event_roots - safe
                      if masks[n] & ~allowed_mask == 0 and acyclic_clock_cone(n)}
        return masks, symbols, unknown, state, graph, updates, admissible
    while True:
        masks, symbols, unknown, state, graph, updates, added = closure(safe)
        proven_gates = [g for g in gates if g['output_clock'] not in safe and
                        g['base_clock'] in safe - reset_roots]
        # G=C&L: at C=0 the output is zero for every enable value; at
        # C=1 the unique low-phase latch holds L. Therefore enable changes
        # cannot create an output-clock transition between base-clock edges.
        # This structural rule intentionally covers data-dependent enables;
        # replacing a physical gated clock by an ungated clock is unnecessary.
        added |= {g['output_clock'] for g in proven_gates}
        history.append(dict(already_proven_clock_roots=sorted(safe), newly_proven_clock_roots=sorted(added),
                            new_clock_dependencies={n: [symbols[i] for i in range(len(symbols))
                                                       if masks[n] & (1 << i)] for n in sorted(added)},
                            glitch_free_clock_gate_proofs=proven_gates,
                            unresolved_clock_roots=sorted(event_roots - safe - added)))
        if not added:
            break
        safe |= added
    paths = {n: [symbols[i] for i in range(len(symbols)) if masks[find(n)] & (1 << i)] for n in outputs}
    clock_paths = {n: [symbols[i] for i in range(len(symbols)) if masks[n] & (1 << i)] for n in sorted(event_roots)}
    unknown_outputs = {n: v for n, v in paths.items() if any(x.startswith('UNDRIVEN:') for x in v)}
    return dict(output_dependencies=paths, event_clock_dependencies=clock_paths,
                clock_provenance_iterations=history, all_event_clocks_proven=event_roots <= safe,
                outputs_with_undriven_roots=unknown_outputs, unknown_variable_roots=unknown,
                clocked_variable_roots=len(state), combinational_variable_roots=len(graph),
                closure_updates=updates, ports=ports, recognized_clock_gate_candidates=gates)
