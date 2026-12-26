"""Checks the book (docs/book, and its Serbian version in docs/book/sr) against the engine's sources. Run from anywhere:  python Tools/Book/check_book.py

Code excerpts   <pre data-source="src/Renderer/Renderer.cpp"> ... </pre>: its lines must be in that file, one after the other.
                A line of only "..." (or "// ...") stands for lines left out; what follows it comes later in the file.
                Indentation and empty lines don't count.
                <pre data-source="..." data-leaves-out="stages">: the source's lines with this text in them are left out without a "...";
                the page says so in words.
Contents        every chapter file (NN-name.html, an appendix A-name.html) is in index.html once, with the chapter's own title, number and status
                (<span class="status draft">), and is named with the commit it was last checked against (data-checked).
Links           every link to a file of the repository exists, with its #anchor.
Serbian version docs/book/sr has the same pages, each with the same parts in the same order (its elements, ids, excerpts and links
                to other sites), checked against the same commit, and the two pages link to each other. A draft may have
                no Serbian page yet: then the Serbian contents link to the English one.

Prints what doesn't match; exit code 1 when anything doesn't.
"""
import html, os, re, sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
BOOK = os.path.join(ROOT, 'docs', 'book')
TRANSLATION = 'sr'
EXCERPT = re.compile(r'<pre data-source="([^"]+)"(?: data-leaves-out="([^"]+)")?>(.*?)</pre>', re.S)
ENTRY = re.compile(r'<li><span class="n">(\w+)</span><span>(?:<a href="([^"]+)">)?(.*?)(?:</a>)?</span><span class="status (\w+)">')


def read(path):
    return open(path, encoding='utf-8-sig').read()


def plain(text):
    return html.unescape(re.sub(r'<[^>]+>', '', text))


def code_lines(text):
    return [line.strip() for line in text.splitlines() if line.strip()]


def missing_line(excerpt, source):
    """The first line of the excerpt that isn't where it should be in the source, or None"""
    blocks, block = [], []
    for line in excerpt:
        if line in ('...', '// ...'):
            blocks.append(block)
            block = []
        else:
            block.append(line)
    blocks.append(block)
    position = 0
    for block in filter(None, blocks):
        starts = [i for i in range(position, len(source)) if source[i] == block[0]]
        if not starts:
            return block[0]
        best = 0
        for start in starts:
            length = 0
            while length < len(block) and start + length < len(source) and source[start + length] == block[length]:
                length += 1
            if length == len(block):
                position = start + length
                break
            best = max(best, length)
        else:
            return block[best]
    return None


def parts(page):
    """What the two versions of a page must have in common: its elements in order, with what isn't text of a language"""
    result = []
    body = page[page.index('<main>'):]
    for tag, attributes in re.findall(r'<(\w+)((?:\s+[\w:-]+(?:="[^"]*")?)*)\s*/?>', body):
        if tag in ('b', 'code', 'i', 'em', 'br'):
            continue # emphasis falls elsewhere in another language's sentence
        kept = re.findall(r'\s(id|class|data-source|data-leaves-out|data-checked)="([^"]*)"', attributes)
        link = re.search(r'\shref="(\w+:[^"]*)"', attributes)
        result.append((tag, tuple(sorted(kept)), link.group(1) if link else ''))
    return result


def check_translation(pages, folder):
    problems = []
    for name in sorted(set(pages) | {folder + '/' + name for name in pages if '/' not in name}):
        original = name.split('/')[-1]
        if original in pages and folder + '/' + original not in pages and '<p class="meta"' in pages[original] and '"status draft"' in pages[original]:
            if '/' not in name and 'href="../%s"' % name not in pages[folder + '/index.html']:
                problems.append("%s/index.html: %s isn't translated yet, and the contents don't link to the English page" % (folder, name))
            continue # a draft is translated when its text has settled
        if original not in pages or folder + '/' + original not in pages:
            problems.append('%s: only in one language' % original)
            continue
        if '/' in name:
            continue
        translated = folder + '/' + original
        for index, (a, b) in enumerate(zip(parts(pages[original]), parts(pages[translated]))):
            if a != b:
                problems.append('%s: part %d is %s, in %s %s' % (original, index + 1, a, translated, b))
                break
        else:
            if len(parts(pages[original])) != len(parts(pages[translated])):
                problems.append('%s: one version has more parts than %s' % (original, translated))
        if 'href="%s"' % translated not in pages[original] or 'href="../%s"' % original not in pages[translated]:
            problems.append("%s: the two versions don't link to each other" % original)
    return problems


def main():
    problems = []
    pages = {prefix + name: read(os.path.join(BOOK, prefix, name)) for prefix in ('', TRANSLATION + '/')
             for name in sorted(os.listdir(os.path.join(BOOK, prefix))) if name.endswith('.html')}
    excerpts = 0

    for name, page in pages.items():
        for source, left_out, text in EXCERPT.findall(page):
            excerpts += 1
            path = os.path.join(ROOT, source)
            if not os.path.isfile(path):
                problems.append('%s: no file %s' % (name, source))
                continue
            source_lines = [line for line in code_lines(read(path)) if not left_out or left_out not in line]
            line = missing_line(code_lines(plain(text)), source_lines)
            if line is not None:
                problems.append('%s: the excerpt of %s has changed at: %s' % (name, source, line))
        for link in re.findall(r'(?:href|<img src)="([^"]+)"', page):
            if re.match(r'\w+:', link):
                continue
            file, _, anchor = link.partition('#')
            path = os.path.normpath(os.path.join(BOOK, os.path.dirname(name), file) if file else os.path.join(BOOK, name))
            if not os.path.isfile(path):
                problems.append('%s: a link to a missing file: %s' % (name, link))
            elif anchor and 'id="%s"' % anchor not in read(path):
                problems.append('%s: a link to a missing anchor: %s' % (name, link))

    for prefix in (TRANSLATION + '/', ''):
        chapters = [name[len(prefix):] for name in pages if re.match(prefix + r'\w+-', name)]
        entries = ENTRY.findall(pages[prefix + 'index.html'])
        for file in chapters:
            name = prefix + file
            page = pages[name]
            title = re.search(r'<h1>(.*?)</h1>', page, re.S)
            status = re.search(r'<span class="status (\w+)">', page)
            found = [entry for entry in entries if entry[1] == file]
            if len(found) != 1:
                problems.append(prefix + 'index.html: %s is in the contents %d times' % (name, len(found)))
                continue
            number, _, entry_title, entry_status = found[0]
            if (number.zfill(2) if number.isdigit() else number) != file.split('-')[0]:
                problems.append(prefix + 'index.html: %s has the number %s' % (name, number))
            if not title or plain(title.group(1)) != plain(entry_title):
                problems.append(prefix + 'index.html: the title of %s is another one in the chapter' % name)
            if not status or status.group(1) != entry_status:
                problems.append(prefix + 'index.html: the status of %s is another one in the chapter' % name)
            if not re.search(r'data-checked="[0-9a-f]{8,}"', page):
                problems.append('%s: no commit it was last checked against (data-checked)' % name)
        for number, link, title, status in entries:
            if not link and status != 'planned':
                problems.append(prefix + 'index.html: chapter %s is %s but has no page' % (number, status))
            if link.startswith('../') and (prefix + link[3:] in pages or status != 'draft'):
                problems.append(prefix + 'index.html: chapter %s is %s but links to the English page' % (number, status))
    problems += check_translation(pages, TRANSLATION)

    for problem in problems:
        print(problem)
    translated = sum(1 for name in chapters if TRANSLATION + '/' + name in pages)
    print('The book: %d chapters written of %d (%d in Serbian), %d code excerpts, %d problem(s)'
          % (len(chapters), len(entries), translated, excerpts, len(problems)))
    return 1 if problems else 0


if __name__ == '__main__':
    sys.exit(main())
