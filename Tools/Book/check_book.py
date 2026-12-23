"""Checks the book (docs/book) against the engine's sources. Run from anywhere:  python Tools/Book/check_book.py

Code excerpts   <pre data-source="src/Renderer/Renderer.cpp"> ... </pre>: its lines must be in that file, one after the other.
                A line of only "..." (or "// ...") stands for lines left out; what follows it comes later in the file.
                Indentation and empty lines don't count.
Contents        every chapter file (NN-name.html) is in index.html once, with the chapter's own title, number and status
                (<span class="status draft">), and is named with the commit it was last checked against (data-checked).
Links           every link to a file of the repository exists, with its #anchor.

Prints what doesn't match; exit code 1 when anything doesn't.
"""
import html, os, re, sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
BOOK = os.path.join(ROOT, 'docs', 'book')
EXCERPT = re.compile(r'<pre data-source="([^"]+)">(.*?)</pre>', re.S)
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


def main():
    problems = []
    pages = {name: read(os.path.join(BOOK, name)) for name in sorted(os.listdir(BOOK)) if name.endswith('.html')}
    chapters = [name for name in pages if re.match(r'\w+-', name)]
    excerpts = 0

    for name, page in pages.items():
        for source, text in EXCERPT.findall(page):
            excerpts += 1
            path = os.path.join(ROOT, source)
            if not os.path.isfile(path):
                problems.append('%s: no file %s' % (name, source))
                continue
            line = missing_line(code_lines(plain(text)), code_lines(read(path)))
            if line is not None:
                problems.append('%s: the excerpt of %s has changed at: %s' % (name, source, line))
        for link in re.findall(r'href="([^"]+)"', page):
            if re.match(r'\w+:', link):
                continue
            file, _, anchor = link.partition('#')
            path = os.path.normpath(os.path.join(BOOK, file or name))
            if not os.path.isfile(path):
                problems.append('%s: a link to a missing file: %s' % (name, link))
            elif anchor and 'id="%s"' % anchor not in read(path):
                problems.append('%s: a link to a missing anchor: %s' % (name, link))

    entries = ENTRY.findall(pages['index.html'])
    for name in chapters:
        page = pages[name]
        title = re.search(r'<h1>(.*?)</h1>', page, re.S)
        status = re.search(r'<span class="status (\w+)">', page)
        found = [entry for entry in entries if entry[1] == name]
        if len(found) != 1:
            problems.append('index.html: %s is in the contents %d times' % (name, len(found)))
            continue
        number, _, entry_title, entry_status = found[0]
        if number.zfill(2) != name.split('-')[0]:
            problems.append('index.html: %s has the number %s' % (name, number))
        if not title or plain(title.group(1)) != plain(entry_title):
            problems.append('index.html: the title of %s is another one in the chapter' % name)
        if not status or status.group(1) != entry_status:
            problems.append('index.html: the status of %s is another one in the chapter' % name)
        if not re.search(r'data-checked="[0-9a-f]{8,}"', page):
            problems.append('%s: no commit it was last checked against (data-checked)' % name)
    for number, link, title, status in entries:
        if not link and status != 'planned':
            problems.append('index.html: chapter %s is %s but has no page' % (number, status))

    for problem in problems:
        print(problem)
    print('The book: %d chapters written of %d, %d code excerpts, %d problem(s)' % (len(chapters), len(entries), excerpts, len(problems)))
    return 1 if problems else 0


if __name__ == '__main__':
    sys.exit(main())
