#!/usr/bin/env python3
"""
TDS 7.1 conformance: requirement coverage check and traceability matrix.

Reads requirements/<area>.md (one "### <ID>" entry per spec requirement, each
with a "- Disposition:" line) and the TDS_SPEC / TDS_DEVIATION tags in c*.cpp.

  coverage.py                 check all areas, print a summary
  coverage.py --area tokens   check one area, list its problems
  coverage.py --matrix        print the requirement -> test matrix (markdown)
  coverage.py --update-doc    regenerate the generated sections of REQUIREMENTS.md

Exit status 1 if any requirement is uncovered, i.e.:
  - disposition is TODO or missing, or
  - disposition is "test" but no test cites the ID, or
  - a test cites an ID that is not in the catalog (typo).
"""
import argparse, glob, os, re, sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
ID_RE = r'[A-Z]+(?:-[A-Z]+)?-\d+[a-z]?'

# Which test files belong to which area (file name prefixes)
AREA_FILES = {
    'packets': ('c01',), 'login': ('c02', 'c03'), 'requests': ('c04', 'c05'), 'tokens': ('c06',),
    'datatypes': ('c07',), 'sequencing': ('c08',), 'statemachine': ('c09',),
}


def load_requirements():
    reqs = {}
    for path in sorted(glob.glob(os.path.join(ROOT, 'requirements', '*.md'))):
        area = os.path.splitext(os.path.basename(path))[0]
        text = open(path, encoding='utf-8').read()
        for blk in re.split(r'\n(?=### )', text):
            if not blk.startswith('### '):
                continue
            head, _, body = blk[4:].partition('\n')
            m = re.match(ID_RE, head.strip())
            if not m:
                continue
            sec = re.search(r'^- Section:\s*(.*)$', body, re.M)
            disp = re.findall(r'^- Disposition:\s*(.*)$', body, re.M)
            if m.group(0) in reqs:
                sys.exit(f'duplicate requirement id {m.group(0)} ({path})')
            reqs[m.group(0)] = dict(area=area, section=(sec.group(1).split('(')[0].strip() if sec else ''),
                                    disposition=(disp[-1].strip() if disp else ''), title=head.strip())
    return reqs


def load_tests():
    """id -> [(file, test, deviation)]"""
    cites = {}
    for path in sorted(glob.glob(os.path.join(ROOT, 'c*.cpp'))):
        src = open(path, encoding='utf-8').read()
        for m in re.finditer(r'\bTEST(?:_F|_P)?\(\s*(\w+)\s*,\s*(\w+)\s*\)\s*\{', src):
            # Body: up to the next TEST at column 0 (good enough for these files)
            nxt = re.search(r'\n(?:TEST(?:_F|_P)?\(|INSTANTIATE_)', src[m.end():])
            body = src[m.end(): m.end() + nxt.start()] if nxt else src[m.end():]
            spec = re.search(r'TDS_SPEC\(\s*((?:"[^"]*"\s*)+),\s*((?:"[^"]*"\s*)+)\)', body)
            if not spec:
                continue
            ids_text = ''.join(re.findall(r'"([^"]*)"', spec.group(2)))
            dev = re.search(r'TDS_DEVIATION\(\s*"([^"]+)"', body)
            for i in set(re.findall(r'\b' + ID_RE + r'\b', ids_text)):
                if i.startswith('DEV-'):
                    continue
                cites.setdefault(i, []).append((os.path.basename(path), f'{m.group(1)}.{m.group(2)}',
                                                dev.group(1) if dev else ''))
    return cites


def problems_for(reqs, cites, area=None):
    out = []
    for rid, r in reqs.items():
        if area and r['area'] != area:
            continue
        d = r['disposition']
        kind = d.split(':', 1)[0].strip().lower()
        if not d or kind == 'todo':
            out.append((rid, 'no disposition (TODO)'))
        elif kind == 'test':
            if rid not in cites:
                out.append((rid, 'disposition is "test" but no test cites it'))
        elif kind in ('n/a', 'untestable'):
            if ':' not in d or not d.split(':', 1)[1].strip():
                out.append((rid, f'"{kind}" needs a reason'))
            if rid in cites:
                pass  # a test may still exist (e.g. checks the client does NOT do a 7.2 thing)
        else:
            out.append((rid, f'unknown disposition "{d}"'))
    for rid, where in cites.items():
        if rid not in reqs:
            for f, t, _ in where:
                if area is None or f.startswith(AREA_FILES.get(area, ())):
                    out.append((rid, f'cited by {f} {t} but not in the catalog'))
    return out


def load_deviations():
    """[(id, section, level, summary)] from support/deviations/*.inc"""
    out = []
    for path in sorted(glob.glob(os.path.join(ROOT, 'support', 'deviations', '*.inc'))):
        text = open(path, encoding='utf-8').read()
        for m in re.finditer(r'\{\s*"(DEV-[^"]+)"\s*,\s*"([^"]*)"\s*,\s*"([^"]*)"\s*,((?:\s*"(?:[^"\\]|\\.)*")+)\s*\}', text):
            summary = ''.join(re.findall(r'"((?:[^"\\]|\\.)*)"', m.group(4)))
            out.append((m.group(1), m.group(2), m.group(3), summary))
    return out


def matrix_lines(reqs, cites):
    yield '| ID | Section | Area | Disposition | Tests |'
    yield '|---|---|---|---|---|'
    for rid, r in reqs.items():
        t = '<br>'.join(f'`{f}` `{n}`' + (f' ({d})' if d else '') for f, n, d in cites.get(rid, []))
        yield f"| {rid} | {r['section']} | {r['area']} | {r['disposition'].replace('|', '/')} | {t} |"


def generated_sections(reqs, cites):
    tests = {}
    for rid, where in cites.items():
        for f, n, d in where:
            tests[n] = d
    devs = load_deviations()
    dev_tests = {}
    for n, d in tests.items():
        if d:
            dev_tests.setdefault(d, []).append(n)
    kinds = {}
    for r in reqs.values():
        k = r['disposition'].split(':', 1)[0].strip().lower()
        kinds[k] = kinds.get(k, 0) + 1
    summary = ['| Area | Requirements | test | n/a | untestable |', '|---|---:|---:|---:|---:|']
    for ar in sorted({r['area'] for r in reqs.values()}):
        rs = [r for r in reqs.values() if r['area'] == ar]
        c = lambda k: sum(1 for r in rs if r['disposition'].split(':', 1)[0].strip().lower() == k)
        summary.append(f'| {ar} | {len(rs)} | {c("test")} | {c("n/a")} | {c("untestable")} |')
    summary.append(f"| **all** | **{len(reqs)}** | **{kinds.get('test', 0)}** | **{kinds.get('n/a', 0)}** | "
                   f"**{kinds.get('untestable', 0)}** |")
    dv = ['| ID | Section | Level | What tdslite does | Tests |', '|---|---|---|---|---|']
    for i, sec, lvl, summ in devs:
        t = '<br>'.join(f'`{n}`' for n in sorted(dev_tests.get(i, []))) or '(none citing a requirement)'
        dv.append(f'| {i} | {sec} | {lvl} | {summ} | {t} |')
    return {'summary': '\n'.join(summary), 'deviations': '\n'.join(dv),
            'matrix': '\n'.join(matrix_lines(reqs, cites))}


def update_doc(reqs, cites):
    path = os.path.join(ROOT, 'REQUIREMENTS.md')
    text = open(path, encoding='utf-8').read()
    for name, body in generated_sections(reqs, cites).items():
        pat = re.compile(r'(<!-- generated:%s -->\n).*?(<!-- /generated:%s -->)' % (name, name), re.S)
        if not pat.search(text):
            sys.exit(f'REQUIREMENTS.md has no generated:{name} markers')
        text = pat.sub(lambda m: m.group(1) + body + '\n' + m.group(2), text)
    open(path, 'w', encoding='utf-8', newline='\n').write(text)
    print('REQUIREMENTS.md updated')


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--area')
    ap.add_argument('--matrix', action='store_true')
    ap.add_argument('--update-doc', action='store_true')
    a = ap.parse_args()
    reqs, cites = load_requirements(), load_tests()

    if a.matrix:
        print('\n'.join(matrix_lines(reqs, cites)))
        return 0
    if a.update_doc:
        update_doc(reqs, cites)
        return 0

    probs = problems_for(reqs, cites, a.area)
    areas = sorted({r['area'] for r in reqs.values()} if not a.area else [a.area])
    for ar in areas:
        rs = [k for k, v in reqs.items() if v['area'] == ar]
        kinds = {}
        for k in rs:
            kinds.setdefault(reqs[k]['disposition'].split(':', 1)[0].strip().lower() or 'todo', []).append(k)
        print(f"{ar:13s} {len(rs):4d} requirements: " +
              ', '.join(f'{k} {len(v)}' for k, v in sorted(kinds.items())))
    if probs:
        print(f'\n{len(probs)} problem(s):')
        for rid, p in probs:
            print(f'  {rid}: {p}')
        return 1
    print('\nall requirements covered')
    return 0


if __name__ == '__main__':
    sys.exit(main())
