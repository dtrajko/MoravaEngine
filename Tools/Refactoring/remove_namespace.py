"""Removes a namespace from the C++ sources: its classes join the global namespace (the H rename campaign's last step:
docs/rendering/RHI_Plan.html, #phase-h: the namespace H2M).

Run from the repository's root:  python Tools/Refactoring/remove_namespace.py H2M [--dry-run]

- namespace H2M { ... }: the line and its braces go, and the code in it moves one tab to the left; namespace H2M::Utils
  becomes namespace Utils.
- H2M::X becomes X, or ::X where a plain X would name something else: in a file whose class (or whose header's class) has a
  type, member or variable X of its own, and everywhere in the folders of QUALIFY (namespace RHI has a Shader, a Texture
  and a VulkanDevice too). In comments and strings always X.

The compiler finds what the rules miss: build every graphics API's configuration afterwards, with GCC too (it refuses a
member named as its type once the class used the name as the type). Line endings and encodings are kept as they are.
"""
import collections, os, re, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from rename_identifiers import EXTENSIONS, KEYWORDS, ROOT, SRC, code_mask

QUALIFY = ('src/RHI/',)


def own_names(text, mask, names):
    """Which of the names a file declares itself, outside the namespace: a nested type, a member, a variable, a function"""
    found = set()
    for m in re.finditer(r'\b(\w+)\b', text):
        if m.group(1) not in names or not mask[m.start()]:
            continue
        before, after = text[max(0, m.start() - 200):m.start()].rstrip(), text[m.end():m.end() + 80].lstrip()
        if before.endswith(('::', '.', '->', '~')):
            continue
        previous = re.search(r'(\w+)$', before)
        if previous and previous.group(1) in ('class', 'struct', 'enum', 'union') and after[:1] in ('{', ':') and not after.startswith('::'):
            found.add(m.group(1))
        elif (before.endswith(('>', '*', '&')) or (previous and previous.group(1) not in KEYWORDS)) and after[:1] in tuple(';=,)[{('):
            found.add(m.group(1))
    return found


def dissolve(text, namespace):
    """Without the namespace's blocks: (text, the number of blocks, the lines in them that weren't indented)"""
    head = re.compile(r'\bnamespace\s+' + namespace + r'\b(::\w[\w:]*)?\s*\{')
    blocks, odd, start = 0, 0, 0
    while True:
        mask = code_mask(text)
        m = next((m for m in head.finditer(text, start) if mask[m.start()]), None)
        if not m:
            return text, blocks, odd
        blocks += 1
        if m.group(1):  # namespace H2M::Utils
            new = 'namespace ' + m.group(1)[2:]
            text = text[:m.start()] + new + text[m.start() + len('namespace ' + namespace + m.group(1)):]
            start = m.start() + len(new)
            continue
        depth, i = 1, m.end()
        while depth:
            if mask[i]:
                depth += {'{': 1, '}': -1}.get(text[i], 0)
            i += 1
        body, body_start = text[m.end():i - 1], m.end()
        if '\n' not in body:  # namespace H2M { class Model; }
            text = text[:m.start()] + body.strip() + text[i:]
            start = m.start()
            continue
        out, offset = [], body_start
        for line in body.split('\n'):
            if offset < len(mask) and offset > body_start and not mask[offset] and 'R"' in text[max(0, offset - 4000):offset] and in_raw_string(text, offset):
                out.append(line)
            elif line.startswith('\t'):
                out.append(line[1:])
            elif line.startswith('    '):
                out.append(line[4:])
            else:
                if line.strip() and not line.startswith('#'):
                    odd += 1
                out.append(line)
            offset += len(line) + 1
        body = '\n'.join(out).strip('\n').rstrip()
        # the text around: at most two blank lines before it, and what stood after the closing brace (a comment naming it goes)
        before = text[:m.start()].rstrip()
        gap = min(text[len(before):m.start()].count('\n'), 3)
        after = re.sub(r'^[ \t]*(//[^\n]*)?(?=\n|$)', '', text[i:])
        text = before + '\n' * gap + body + (after if after.strip() else '\n')
        start = len(before)


def in_raw_string(text, offset):
    for m in re.finditer(r'\bR"(\w*)\(', text[:offset]):
        end = text.find(')' + m.group(1) + '"', m.end())
        if end < 0 or end > offset:
            return True
    return False


def main():
    arguments = [a for a in sys.argv[1:] if not a.startswith('--')]
    if len(arguments) != 1:
        sys.exit(__doc__)
    namespace, dry = arguments[0], '--dry-run' in sys.argv
    qualified = re.compile(r'\b' + namespace + r'::(\w+)')

    texts = {}
    for directory, _, files in os.walk(SRC):
        for f in files:
            if f.endswith(EXTENSIONS):
                path = os.path.join(directory, f)
                texts[path] = open(path, 'rb').read().decode('utf-8', 'surrogateescape')
    names = set(n for t in texts.values() for n in qualified.findall(t))

    by_stem = collections.defaultdict(set)  # what a header or source declares itself counts for both of the pair
    for path, text in texts.items():
        by_stem[os.path.splitext(path)[0]] |= own_names(text, code_mask(text), names) if re.search(r'\b' + namespace + '::', text) or path.endswith('.h') else set()

    total = collections.Counter()
    for path, text in sorted(texts.items()):
        if not re.search(r'\b' + namespace + r'\b', text):
            continue
        relative = os.path.relpath(path, ROOT).replace('\\', '/')
        crlf = '\r\n' in text
        new = text.replace('\r\n', '\n')
        own = by_stem[os.path.splitext(path)[0]]
        everywhere = relative.startswith(QUALIFY)
        mask = code_mask(new)
        out, last = [], 0
        for m in re.finditer(r'(::)?\b' + namespace + r'::(?=(\w+))', new):
            if re.search(r'\bnamespace\s+$', new[max(0, m.start() - 40):m.start()]):
                continue
            keep = mask[m.start()] and (m.group(1) or everywhere or m.group(2) in own)
            out += [new[last:m.start()], '::' if keep else '']
            last = m.end()
            total['::X' if keep else 'X'] += 1
        new = ''.join(out) + new[last:]
        new, blocks, odd = dissolve(new, namespace)
        total['blocks'] += blocks
        if odd:
            print('not indented in the namespace: %s: %d lines' % (relative, odd))
        total['files'] += 1
        if not dry:
            open(path, 'wb').write((new.replace('\n', '\r\n') if crlf else new).encode('utf-8', 'surrogateescape'))
    print('%s%d files: %d blocks, %d X, %d ::X' % ('(dry run) ' if dry else '', total['files'], total['blocks'], total['X'], total['::X']))


if __name__ == '__main__':
    main()
