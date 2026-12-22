"""Renames classes and moves source files for the H rename campaign (docs/rendering/RHI_Plan.html, #phase-h).

Run from the repository's root:  python Tools/Refactoring/rename_identifiers.py Tools/Refactoring/Renames/H1.txt [--dry-run]

A renames file has one entry per line ('#' starts a comment):
    name  OldName  NewName     a distinctive name (SceneH2M): replaced everywhere in the C++ sources, comments and
                               strings too
    type  OldName  NewName     a common name (Scene, Model): replaced only where the code names the class, not in comments
                               or strings, not after '.', '->' or another class's or namespace's '::' (AssetType::Scene,
                               tinygltf::Model), not inside an enum's braces, and not where it is the name of a variable,
                               field or parameter (glm::mat4 Model;  Scene* Scene;). Constructors and destructors
                               (Scene::Scene, Scene::~Scene) are renamed.
    file  src/Old.h  src/New.h  'git mv', and every #include of it rewritten (relative to src/ or to the including file)

The compiler finds what the rules miss: build every graphics API's configuration afterwards (Vulkan, OpenGL, DirectX 11).
Line endings and encodings are kept as they are.
"""
import os, re, subprocess, sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
SRC = os.path.join(ROOT, 'src')
EXTENSIONS = ('.h', '.hpp', '.cpp', '.c', '.inl', '.mm')
KEYWORDS = {'class', 'struct', 'union', 'enum', 'new', 'delete', 'public', 'private', 'protected', 'virtual', 'const',
            'return', 'typename', 'friend', 'sizeof', 'case', 'operator', 'using', 'typedef', 'static', 'inline',
            'explicit', 'constexpr', 'extern', 'volatile', 'mutable', 'template', 'override', 'final', 'else', 'do',
            'throw', 'co_return', 'alignof', 'decltype', 'noexcept', 'goto', 'default'}
INCLUDE = re.compile(r'(#\s*include\s*")([^"]+)(")')


def read_entries(path):
    names, types, files = {}, {}, []
    for number, line in enumerate(open(path, encoding='utf-8'), 1):
        line = line.split('#', 1)[0].strip()
        if not line:
            continue
        parts = line.split()
        if len(parts) != 3 or parts[0] not in ('name', 'type', 'file'):
            sys.exit('%s:%d: expected "name|type|file old new"' % (path, number))
        kind, old, new = parts
        if kind == 'name':
            names[old] = new
        elif kind == 'type':
            types[old] = new
        else:
            files.append((old.replace('\\', '/'), new.replace('\\', '/')))
    return names, types, files


def code_mask(text):
    """True for each character of code: not in a comment, a string or a character literal"""
    mask = bytearray(b'\x01') * len(text)
    i, n = 0, len(text)
    while i < n:
        c = text[i]
        if c == '/' and text.startswith('//', i):
            j = text.find('\n', i)
            j = n if j < 0 else j
        elif c == '/' and text.startswith('/*', i):
            j = text.find('*/', i + 2)
            j = n if j < 0 else j + 2
        elif c == 'R' and text.startswith('R"', i) and (i == 0 or not (text[i - 1].isalnum() or text[i - 1] == '_')):
            k = text.find('(', i + 2)
            delimiter = ')' + text[i + 2:k] + '"'
            j = text.find(delimiter, k)
            j = n if j < 0 else j + len(delimiter)
        elif c == '"' or (c == "'" and not (i > 0 and text[i - 1].isalnum())):  # 1'000 is a number
            j = i + 1
            while j < n and text[j] != c:
                j += 2 if text[j] == '\\' else 1
                if j < n and text[j] == '\n' and c == "'":
                    break
            j += 1
        else:
            i += 1
            continue
        mask[i:j] = b'\x00' * (j - i)
        i = j
    return mask


def enum_bodies(text, mask):
    """The ranges between an enum's braces"""
    ranges = []
    for m in re.finditer(r'\benum\b', text):
        if not mask[m.start()]:
            continue
        i = m.end()
        while i < len(text) and not (mask[i] and text[i] in '{;'):
            i += 1
        if i >= len(text) or text[i] == ';':
            continue
        depth, j = 0, i
        while j < len(text):
            if mask[j] and text[j] == '{':
                depth += 1
            elif mask[j] and text[j] == '}':
                depth -= 1
                if depth == 0:
                    break
            j += 1
        ranges.append((i, j))
    return ranges


def rename_types(text, types):
    if not types:
        return text, 0
    pattern = re.compile(r'\b(' + '|'.join(re.escape(t) for t in sorted(types, key=len, reverse=True)) + r')\b')
    if not pattern.search(text):
        return text, 0
    mask = code_mask(text)
    enums = enum_bodies(text, mask)
    out, last, count = [], 0, 0
    for m in pattern.finditer(text):
        start, end, old = m.start(), m.end(), m.group(1)
        if not mask[start] or any(a < start < b for a, b in enums):
            continue
        before = text[:start].rstrip()
        tilde = before.endswith('~')
        if tilde:
            before = before[:-1].rstrip()
        if before.endswith('.') or before.endswith('->'):
            continue
        if before.endswith('::'):
            qualifier = re.search(r'(\w+)$', before[:-2].rstrip())
            if qualifier and qualifier.group(1) not in (old, types[old]):  # Scene::Scene, Scene::~Scene and ::Scene are renamed
                continue
        elif not tilde:
            after = text[end:].lstrip()
            follows = after[:1]
            previous = re.search(r'(\w+)$', before)
            declarator = before.endswith(('*', '&', '>', '}')) or (previous and previous.group(1) not in KEYWORDS)  # '}': struct { ... } Name;
            if declarator and follows and follows in ';=,)[{:' and not after.startswith('::'):
                continue  # the name of a variable, field or parameter
        out.append(text[last:start])
        out.append(types[old])
        last, count = end, count + 1
    out.append(text[last:])
    return ''.join(out), count


def rename_names(text, names):
    if not names:
        return text, 0
    pattern = re.compile(r'\b(' + '|'.join(re.escape(t) for t in sorted(names, key=len, reverse=True)) + r')\b')
    return pattern.subn(lambda m: names[m.group(1)], text)


def rewrite_includes(text, path, moves):
    directory = os.path.dirname(path)
    count = 0

    def replace(m):
        nonlocal count
        target = m.group(2)
        for base in (SRC, directory):
            full = os.path.normpath(os.path.join(base, target))
            if full in moves:
                count += 1
                return m.group(1) + os.path.relpath(moves[full], base).replace('\\', '/') + m.group(3)
        return m.group(0)

    return INCLUDE.sub(replace, text), count


def main():
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    dry = '--dry-run' in sys.argv
    names, types, files = read_entries(sys.argv[1])
    moves = {}
    for old, new in files:
        old_full, new_full = os.path.normpath(os.path.join(ROOT, old)), os.path.normpath(os.path.join(ROOT, new))
        if not os.path.exists(old_full):
            sys.exit('not found: ' + old)
        if os.path.exists(new_full):
            sys.exit('exists already: ' + new)
        if os.path.dirname(old_full) != os.path.dirname(new_full):
            sys.exit('a move to another folder (its relative includes would change meaning) is not supported yet: ' + old)
        moves[old_full] = new_full

    totals = {'name': 0, 'type': 0, 'include': 0}
    changed = []
    for dirpath, dirnames, filenames in os.walk(SRC):
        for f in filenames:
            if not f.endswith(EXTENSIONS):
                continue
            path = os.path.normpath(os.path.join(dirpath, f))
            data = open(path, 'rb').read()
            text = data.decode('utf-8', 'surrogateescape')
            # the common names first: the old class gives a name up before a distinctive one takes it (AABB, then AABB_H2M)
            new_text, n_types = rename_types(text, types)
            new_text, n_names = rename_names(new_text, names)
            new_text, n_includes = rewrite_includes(new_text, path, moves)
            if new_text != text:
                changed.append(os.path.relpath(path, ROOT))
                totals['name'] += n_names
                totals['type'] += n_types
                totals['include'] += n_includes
                if not dry:
                    open(path, 'wb').write(new_text.encode('utf-8', 'surrogateescape'))

    if not dry:
        for old_full, new_full in moves.items():
            subprocess.check_call(['git', 'mv', os.path.relpath(old_full, ROOT), os.path.relpath(new_full, ROOT)], cwd=ROOT)

    print('%s%d files changed: %d distinctive names, %d class names, %d includes; %d files moved'
          % ('(dry run) ' if dry else '', len(changed), totals['name'], totals['type'], totals['include'], len(moves)))


if __name__ == '__main__':
    main()
