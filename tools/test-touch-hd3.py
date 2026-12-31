#!/usr/bin/env python3
"""Run ARM regressions using the configured build and extracted firmware runtime."""
from pathlib import Path
import argparse, datetime, io, json, os, re, shlex, subprocess, zipfile
import struct, zlib, shutil, sys, warnings
import http.server, ssl, threading
from tempfile import TemporaryDirectory
from build_metadata import sha256, source_metadata
from targets import DEFAULT_TARGET, load_target, firmware_path, tool, target_evidence, verify_build_target
from runtime_compatibility import check_runtime
from runtime_startup import probe_startup
root = Path(__file__).resolve().parent.parent
os.chdir(root)
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--target', default=DEFAULT_TARGET)
parser.add_argument('--build', type=Path)
parser.add_argument('--application', type=Path)
args = parser.parse_args()
subprocess.run([sys.executable, str(root / 'tools/test-translations.py')], check=True)
profile = load_target(args.target)
build = (args.build or root / profile['build']['directory']).resolve()
firmware = firmware_path(profile)
application = args.application or build / 'package/cr3-pb.app'
report_path = build / 'test-results.json'
report_path.unlink(missing_ok=True)
verify_build_target(build, profile)
source_before = source_metadata(root)
compiler = tool(profile, 'g++')
bundled_qemu = root / 'work/host/usr/bin/qemu-arm'
qemu = Path(os.environ.get('CR3_QEMU') or (str(bundled_qemu) if bundled_qemu.is_file() else shutil.which('qemu-arm') or 'qemu-arm'))
runtime = firmware / 'runtime'
out = build / 'arm-regressions'
if out.exists():
    shutil.rmtree(out)
out.mkdir()
from rtl_test_fixtures import create as create_rtl_fixtures
rtl_books = out / 'rtl-books'
create_rtl_fixtures(rtl_books)
from stardict_test_fixtures import create as create_stardict_fixtures
create_stardict_fixtures(out)
dictionary_storage = out / 'dictionary-storage'
shutil.rmtree(dictionary_storage, ignore_errors=True)
for source, folder, name, omitted in [
    ('plain', 'incoming', 'Copied over USB', ()),
    ('compressed', 'applications/koreader/data/dict/shared', 'Shared with KOReader', ()),
    ('plain', 'system/dictionaries/incomplete', 'Incomplete copy', ('test.dict',)),
    ('plain', 'system/dictionaries/no-synonyms', 'Copy missing synonyms', ('test.syn',)),
]:
    target_folder = dictionary_storage / folder
    shutil.copytree(out / 'stardict-fixtures' / source, target_folder,
                    ignore=shutil.ignore_patterns(*omitted))
    info = target_folder / 'test.ifo'
    info.write_text(info.read_text().replace('bookname=Test dictionary', 'bookname=' + name))
makeflags = (build / 'crengine/CMakeFiles/crengine.dir/flags.make').read_text()
def flags(name, contents=makeflags):
    return shlex.split(re.search(r'^' + name + r' = (.*)$', contents, re.M).group(1))
options = flags('CXX_DEFINES') + flags('CXX_INCLUDES') + flags('CXX_FLAGS')
options += ['-I' + str(build / 'cr3gui')]
if profile['build']['cmake'].get('CR3_SHARED_PACKAGE') == 'ON':
    options += ['-DCR3_SHARED_PACKAGE=1']
dependencies = json.loads((build / 'dependency-link.json').read_text())
libraries = [build / p for p in ['crengine/libcrengine.a', 'tinydict/libtinydict.a', 'thirdparty/chmlib/libchmlib.a', 'thirdparty/antiword/libantiword.a']]
libraries += [Path(p) for p in dependencies['archives']]
class StreamingBuffer(io.BytesIO):
    def seekable(self): return False
    def seek(self, *args): raise io.UnsupportedOperation('streaming ZIP')
for name, entry, method, streaming in [
    ('utf8-stored.zip', 'Тест/章节-é.xhtml', zipfile.ZIP_STORED, False),
    ('utf8-deflated.zip', 'Тест/章节-é.xhtml', zipfile.ZIP_DEFLATED, False),
    ('descriptor-stored.zip', 'chapter.xhtml', zipfile.ZIP_STORED, True),
    ('descriptor-deflated.zip', 'chapter.xhtml', zipfile.ZIP_DEFLATED, True),
    ('ascii.zip', 'chapter.xhtml', zipfile.ZIP_DEFLATED, False),
]:
    target = StreamingBuffer() if streaming else io.BytesIO()
    with zipfile.ZipFile(target, 'w', method) as z: z.writestr(entry, b'payload')
    (out / name).write_bytes(target.getvalue())
legacy = io.BytesIO()
legacy_name = 'Тест.xhtml'.encode('cp866')
placeholder = 'x' * len(legacy_name)
with zipfile.ZipFile(legacy, 'w') as z:
    info = zipfile.ZipInfo(placeholder); info.create_system = 0
    z.writestr(info, b'payload')
(out / 'legacy.zip').write_bytes(legacy.getvalue().replace(placeholder.encode(), legacy_name))
# Replace a UTF-8 character with an invalid leading byte, preserving header lengths.
bad = (out / 'utf8-stored.zip').read_bytes().replace('Т'.encode(), b'\xc0\x80')
(out / 'invalid-utf8.zip').write_bytes(bad)
indexed = io.BytesIO()
with zipfile.ZipFile(indexed, 'w') as archive:
    for i in range(150):
        archive.writestr(f'padding/{i:03d}.txt', '')
    archive.writestr('Тест/章节-é.xhtml', b'first', zipfile.ZIP_DEFLATED)
    archive.writestr('Тест/章节-É.xhtml', b'case')
    with warnings.catch_warnings():
        warnings.filterwarnings('ignore', message='Duplicate name:', category=UserWarning)
        archive.writestr('Тест/章节-é.xhtml', b'second')
    # Local-header recovery stops at the last entry when it reaches EOF.
    archive.writestr('tail.txt', b'tail')
with zipfile.ZipFile(indexed) as archive:
    central_directory = archive.start_dir
(out / 'indexed.zip').write_bytes(indexed.getvalue())
(out / 'indexed-local-headers.zip').write_bytes(indexed.getvalue()[:central_directory])
with zipfile.ZipFile(out / 'rewind.zip', 'w', zipfile.ZIP_DEFLATED) as archive:
    archive.writestr('chapter.xhtml', bytes((i * 37 + i // 251) % 256 for i in range(50000)))
    archive.writestr('other.xhtml', b'other member')
(out / 'empty.epub').write_bytes(b'')
# OTA fixtures cover verified extraction, corruption, traversal and release identity.
shared_ota = profile['build']['cmake'].get('CR3_SHARED_PACKAGE') == 'ON'
compatibility = '629 U629.6.11.2020\n632 U632.6.11.2001\n634 U634.6.10.3425\n700 U700.6.10.3209\n743G U743g.6.11.1683\n'
def add_shared_identity(entries, api=False):
    if shared_ota:
        entries['package-family.txt'] = 'pocketbook-armv7-softfp\n'
        entries['firmware-compatibility.txt'] = compatibility
        if api:
            entries['firmware-api-compatibility.txt'] = '629 610\n632 610\n634 610\n700 610\n743G 610\n'
    return entries
for name in ('good', 'wrong-version', 'traversal', 'missing-binary', 'wrong-family', 'wrong-firmware', 'good-api', 'wrong-api'):
    with zipfile.ZipFile(out / ('ota-' + name + '.zip'), 'w', zipfile.ZIP_DEFLATED) as archive:
        entries = {'release-version.txt': '1.0.0\n', 'bin/cr3-pb.app': 'binary', 'bin/cr3-pb-executable.app': 'ELF payload', 'cr3-defaults.ini': 'defaults', 'skins/pb631fw5.cr3skin': 'skin'}
        add_shared_identity(entries)
        if name == 'wrong-family': entries['package-family.txt'] = 'pocketbookhf\n'
        if name == 'wrong-firmware': entries['firmware-compatibility.txt'] = '632 U632.6.9.1\n'
        if name == 'wrong-version': entries['release-version.txt'] = '0.9.0\n'
        if name == 'traversal': entries['../escaped'] = 'bad'
        if name == 'missing-binary': del entries['bin/cr3-pb.app']
        if name in ('good-api', 'wrong-api'):
            entries['firmware-api-compatibility.txt'] = '632 ' + ('610' if name == 'good-api' else '612') + '\n'
        for entry, data in entries.items(): archive.writestr('system/share/cr3/' + entry, data)
with zipfile.ZipFile(out / 'ota-ui-success.zip', 'w', zipfile.ZIP_DEFLATED) as archive:
    for entry, data in add_shared_identity({'release-version.txt': '1.0.2\n', 'bin/cr3-pb.app': 'binary', 'cr3-defaults.ini': 'defaults', 'skins/pb631fw5.cr3skin': 'skin'}, api=True).items():
        archive.writestr('system/share/cr3/' + entry, data)
# A small EPUB exercises the new parser, CSS and image/page-painting path.
def png_chunk(kind, data):
    return struct.pack('!I', len(data)) + kind + data + struct.pack('!I', zlib.crc32(kind + data) & 0xffffffff)
pixel = b'\x89PNG\r\n\x1a\n' + png_chunk(b'IHDR', struct.pack('!2I5B', 1, 1, 8, 2, 0, 0, 0)) + png_chunk(b'IDAT', zlib.compress(b'\x00\xff\x00\x00')) + png_chunk(b'IEND', b'')
html_dir = out / 'loose-document'
html_cache = out / 'loose-document-cache'
shutil.rmtree(html_cache, ignore_errors=True)
(html_dir / 'assets' / 'styles').mkdir(parents=True, exist_ok=True)
(html_dir / 'assets' / 'изображение.png').write_bytes(pixel)
(html_dir / 'assets' / 'theme.css').write_text('#styled { color: #345678; }', encoding='utf-8')
(html_dir / 'assets' / 'styles' / 'book.css').write_text('@import url(../theme.css);', encoding='utf-8')
html_book = html_dir / 'Книга.html'
html_book.write_text(
    '<html><head><meta charset="UTF-8"><title>Loose document</title>'
    '<link rel="stylesheet" type="text/css" href="assets/styles/book.css"></head>'
    '<body><p id="styled">Stylesheet test</p><img src="assets/изображение.png" width="48" height="36">'
    + '<p>Cold and cached page rendering in a loose document.</p>' * 2500
    + '</body></html>', encoding='utf-8')
epub = out / 'regression-章节.epub'
with zipfile.ZipFile(epub, 'w', zipfile.ZIP_DEFLATED) as book:
    book.writestr('mimetype', 'application/epub+zip', compress_type=zipfile.ZIP_STORED)
    book.writestr('META-INF/container.xml', '<container version="1.0" xmlns="urn:oasis:names:tc:opendocument:xmlns:container"><rootfiles><rootfile full-path="OPS/content.opf" media-type="application/oebps-package+xml"/></rootfiles></container>')
    book.writestr('OPS/content.opf', '''<package version="2.0" unique-identifier="id" xmlns="http://www.idpf.org/2007/opf" xmlns:extra="urn:regression">
        <metadata xmlns:dc="http://purl.org/dc/elements/1.1/"><dc:title>EPUB regression</dc:title><dc:language>ru</dc:language><dc:identifier id="id">regression</dc:identifier></metadata>
        <manifest>
            <item id="tail" href="tail.xhtml" media-type="application/xhtml+xml"/>
            <extra:ignored id="ignored" href="excluded.xhtml" media-type="application/xhtml+xml"/>
            <item id="chapter" href="chapter.xhtml" media-type="application/xhtml+xml"/>
            <item id="chapter" href="excluded.xhtml" media-type="application/xhtml+xml"/>
            <item id="ncx" href="toc.ncx" media-type="application/x-dtbncx+xml"/>
            <item id="image" href="pixel.png" media-type="image/png"/>
        </manifest>
        <spine toc="ncx">
            <extra:ignored idref="tail"/>
            <itemref idref="missing"/>
            <itemref idref="chapter"/>
            <itemref idref="ignored"/>
            <itemref idref="tail" linear="no"/>
        </spine>
    </package>''')
    book.writestr('OPS/toc.ncx', '<ncx version="2005-1" xmlns="http://www.daisy.org/z3986/2005/ncx/"><head/><docTitle><text>EPUB regression</text></docTitle><navMap><navPoint id="chapter" playOrder="1"><navLabel><text>Chapter</text></navLabel><content src="chapter.xhtml"/></navPoint></navMap></ncx>')
    book.writestr('OPS/chapter.xhtml', '<html xmlns="http://www.w3.org/1999/xhtml"><head><title>Chapter</title><style>p { text-indent: 1em; color: #111; }</style></head><body><h1>Проверка EPUB</h1><p>Привет! Unicode 😀.</p><img src="pixel.png" width="16" height="16"/>' + '<p>Paragraph layout and page rendering.</p>' * 40 + '</body></html>')
    book.writestr('OPS/tail.xhtml', '<html xmlns="http://www.w3.org/1999/xhtml"><body><p>Nonlinear appendix.</p></body></html>')
    book.writestr('OPS/excluded.xhtml', '<html xmlns="http://www.w3.org/1999/xhtml"><body><p>Excluded chapter.</p></body></html>')
    book.writestr('OPS/pixel.png', pixel)
linked_styles_epub = out / 'linked-styles.epub'
with zipfile.ZipFile(epub) as original, zipfile.ZipFile(linked_styles_epub, 'w', zipfile.ZIP_DEFLATED) as book:
    book.writestr('mimetype', original.read('mimetype'), compress_type=zipfile.ZIP_STORED)
    book.writestr('META-INF/container.xml', original.read('META-INF/container.xml'))
    linked_chapters = [
        ('shared.css', ''), ('shared.css', ''), ('shared.css', '<style>p { color: #aa2211; }</style>'),
        ('shared.css', ''), ('other.css', ''), ('', ''),
    ]
    linked_items = ''.join(f'<item id="style{i}" href="style{i}.xhtml" media-type="application/xhtml+xml"/>'
                           for i in range(len(linked_chapters)))
    linked_spine = ''.join(f'<itemref idref="style{i}"/>' for i in range(len(linked_chapters)))
    book.writestr('OPS/content.opf', f'''<package version="2.0" unique-identifier="id" xmlns="http://www.idpf.org/2007/opf">
        <metadata xmlns:dc="http://purl.org/dc/elements/1.1/"><dc:title>Linked styles</dc:title>
            <dc:language>en</dc:language><dc:identifier id="id">styles</dc:identifier></metadata>
        <manifest>{linked_items}
            <item id="shared-css" href="shared.css" media-type="text/css"/>
            <item id="imported-css" href="colors.css" media-type="text/css"/>
            <item id="other-css" href="other.css" media-type="text/css"/>
        </manifest>
        <spine>{linked_spine}</spine>
    </package>''')
    book.writestr('OPS/shared.css', '@import url(colors.css); p { font-weight: bold; }')
    book.writestr('OPS/colors.css', 'p { color: #123456; }')
    book.writestr('OPS/other.css', 'p { color: #334455; }')
    for i, (css, inline) in enumerate(linked_chapters):
        link = f'<link rel="stylesheet" type="text/css" href="{css}"/>' if css else ''
        notes = ''
        if i == 4:
            notes = '<section role="doc-endnote" id="cross-note"><p>Cross-chapter note.</p></section>'
        if i == 5:
            notes = ('<p>Notes <a epub:type="noteref" href="#local-note"><sup>1</sup></a>, '
                     '<a role="doc-noteref" href="style4.xhtml#cross-note"><sup>2</sup></a>, '
                     'and <a href="#plain"><sup>3</sup></a>.</p>'
                     '<aside epub:type="note footnote" id="local-note"><p>Tagged note.</p></aside>'
                     '<aside id="plain"><p>Ordinary link target.</p></aside>')
        book.writestr(f'OPS/style{i}.xhtml', '<html xmlns="http://www.w3.org/1999/xhtml" '
                      'xmlns:epub="http://www.idpf.org/2007/ops">'
                      f'<head><title>Styles</title>{link}{inline}</head>'
                      f'<body><p>Chapter stylesheet test.</p>{notes}</body></html>')
# Exercise long scans in both directions between matches at opposite ends.
search_epub = out / 'long-search.epub'
with zipfile.ZipFile(epub) as original, zipfile.ZipFile(search_epub, 'w', zipfile.ZIP_DEFLATED) as book:
    book.writestr('mimetype', original.read('mimetype'), compress_type=zipfile.ZIP_STORED)
    book.writestr('META-INF/container.xml', original.read('META-INF/container.xml'))
    chapter_count = 40
    items = ''.join(f'<item id="c{i}" href="search{i}.xhtml" media-type="application/xhtml+xml"/>'
                    for i in range(chapter_count))
    spine = ''.join(f'<itemref idref="c{i}"/>' for i in range(chapter_count))
    book.writestr('OPS/content.opf', f'''<package version="2.0" unique-identifier="id" xmlns="http://www.idpf.org/2007/opf">
        <metadata xmlns:dc="http://purl.org/dc/elements/1.1/"><dc:title>Long search</dc:title>
            <dc:language>en</dc:language><dc:identifier id="id">long-search</dc:identifier></metadata>
        <manifest>{items}</manifest><spine>{spine}</spine></package>''')
    paragraph = '<p>Several sentences fill the page. A different chapter contains the term you are looking for.</p>'
    for i in range(chapter_count):
        body = paragraph * 400
        if i == 0:
            body = '<p>Search beacon at the start.</p>' + body
        if i == chapter_count - 1:
            body += '<p>Search beacon at the end.</p>'
        book.writestr(f'OPS/search{i}.xhtml', '<html xmlns="http://www.w3.org/1999/xhtml">'
                      f'<head><title>Chapter {i + 1}</title></head><body>{body}</body></html>')
landmarks_epub = out / 'landmarks.epub'
landmarks_cache = out / 'landmarks-cache'
shutil.rmtree(landmarks_cache, ignore_errors=True)
with zipfile.ZipFile(epub) as original, zipfile.ZipFile(landmarks_epub, 'w') as book:
    book.writestr('mimetype', original.read('mimetype'))
    book.writestr('META-INF/container.xml', original.read('META-INF/container.xml'))
    book.writestr('OPS/content.opf', '''<package version="3.0" unique-identifier="id" xmlns="http://www.idpf.org/2007/opf">
        <metadata xmlns:dc="http://purl.org/dc/elements/1.1/">
            <dc:title>Landmark regression</dc:title><dc:language>en</dc:language>
            <dc:identifier id="id">landmark-regression</dc:identifier>
            <meta property="dcterms:modified">2026-01-01T00:00:00Z</meta>
        </metadata>
        <manifest><item id="nav" href="nav.xhtml" properties="nav" media-type="application/xhtml+xml"/>
            <item id="text" href="text.xhtml" media-type="application/xhtml+xml"/>
            <item id="reference" href="reference.xhtml" media-type="application/xhtml+xml"/></manifest>
        <spine><itemref idref="text"/><itemref idref="reference"/></spine></package>''')
    html = ('<html xmlns="http://www.w3.org/1999/xhtml" xmlns:epub="http://www.idpf.org/2007/ops">'
            '<head><title>Landmark regression</title></head><body>{}</body></html>')
    book.writestr('OPS/nav.xhtml', html.format('''
        <nav epub:type="toc"><ol>
            <li><a href="text.xhtml#one">Chapter One</a></li>
            <li><a href="text.xhtml#two">Chapter Two</a></li>
        </ol></nav>
        <nav epub:type="landmarks" hidden="hidden"><ol>
            <li><a epub:type="bodymatter" href="text.xhtml#start">Start reading</a></li>
            <li><a epub:type="glossary" href="reference.xhtml#glossary">Glossary</a></li>
            <li><a epub:type="index" href="reference.xhtml#index">Index</a></li>
            <li><a epub:type="appendix" href="reference.xhtml#absent">Broken landmark</a></li>
        </ol></nav>
        <nav epub:type="page-list" hidden="hidden"><ol>
            <li><a href="text.xhtml#start">xii</a></li>
            <li><a href="reference.xhtml#print-127">127</a></li>
            <li><a href="reference.xhtml#glossary">128</a></li>
            <li><a href="reference.xhtml#index">128</a></li>
        </ol></nav>'''))
    padding = '<p>Several sentences fill the page so pagination changes with the font size.</p>' * 155
    book.writestr('OPS/text.xhtml', html.format(
        '<h1 id="one">Chapter One heading</h1>' + padding + '<h2 id="start">Start of main text</h2>'
        '<p>The first landmark appears inside Chapter One.</p><h1 id="two">Chapter Two heading</h1>' + padding))
    book.writestr('OPS/reference.xhtml', html.format(
        '<h1 id="glossary"><span id="print-127" epub:type="pagebreak" style="display:none">127</span>'
        'Glossary target heading</h1>' + padding +
        '<h1 id="index">Index target heading</h1><p>The index is at the end of the book.</p>'))
map_epub = out / 'illustration-map.epub'
map_width, map_height = 3600, 2400
scanlines = []
for y in range(map_height):
    row = bytearray([237]) * map_width
    if y % 120 < 2:
        row[:] = bytes([180]) * map_width
    for x in range(0, map_width, 120):
        row[x:x+2] = bytes([180]) * 2
    if y < 130 or y >= map_height - 130:
        left, right = (24, 88) if y < 130 else (152, 216)
        row[:130] = bytes([left]) * 130
        row[-130:] = bytes([right]) * 130
    if abs(y - map_height // 2) < 70:
        for i in range(-24, 24):
            row[map_width // 2 + i] = 15 if (i // 2) % 2 == 0 else 248
    scanlines.append(b'\0' + row)
def map_chunk(kind, data):
    return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data))
map_png = (b'\x89PNG\r\n\x1a\n'
           + map_chunk(b'IHDR', struct.pack('>IIBBBBB', map_width, map_height, 8, 0, 0, 0, 0))
           + map_chunk(b'IDAT', zlib.compress(b''.join(scanlines)))
           + map_chunk(b'IEND', b''))
with zipfile.ZipFile(epub) as original, zipfile.ZipFile(map_epub, 'w') as book:
    book.writestr('mimetype', original.read('mimetype'))
    book.writestr('META-INF/container.xml', original.read('META-INF/container.xml'))
    book.writestr('OPS/content.opf', '''<package version="2.0" unique-identifier="id" xmlns="http://www.idpf.org/2007/opf">
        <metadata xmlns:dc="http://purl.org/dc/elements/1.1/"><dc:title>Map regression</dc:title>
            <dc:language>en</dc:language><dc:identifier id="id">map-regression</dc:identifier></metadata>
        <manifest><item id="text" href="map.xhtml" media-type="application/xhtml+xml"/>
            <item id="map" href="map.png" media-type="image/png"/></manifest>
        <spine><itemref idref="text"/></spine></package>''')
    book.writestr('OPS/map.xhtml', '<html xmlns="http://www.w3.org/1999/xhtml">'
        '<head><title>Map regression</title></head><body><h1>The harbor map</h1>'
        '<p>The old quay sits just inside the northern breakwater.</p>'
        '<p><img src="map.png" alt="Harbor map" style="width: 85%; height: auto;"/></p>'
        '<p>Follow the river inland to reach the town.</p></body></html>')
    book.writestr('OPS/map.png', map_png)
del scanlines
# Content sniffing and archive member order must agree with the FB2 association.
fb2_fixtures = out / 'fb2-regressions'
fb2_fixtures.mkdir(exist_ok=True)
fb2_xml = ('<?xml version="1.0" encoding="UTF-8"?>'
           '<FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0">'
           '<description><title-info><book-title>Intended book</book-title>'
           '<lang>en</lang></title-info></description>'
           '<body><section><title><p>The only chapter</p></title>'
           '<p>FictionBook body text.</p></section></body></FictionBook>')
single_chapter = fb2_fixtures / 'single-chapter.fb2'
single_chapter.write_text(fb2_xml)
prefixed = re.sub(r'(</?)([A-Za-z][A-Za-z-]*)(?=[ >])', r'\1fb:\2', fb2_xml)
(fb2_fixtures / 'prefixed.fb2').write_text(prefixed.replace('xmlns=', 'xmlns:fb=', 1))
(fb2_fixtures / 'long-prolog.fb2').write_text(
    fb2_xml.replace('<FictionBook', '<!--' + 'x' * 100000 + '-->\n<FictionBook', 1))
with zipfile.ZipFile(fb2_fixtures / 'intended.fb2.zip', 'w', zipfile.ZIP_DEFLATED) as book:
    book.writestr('README.txt', 'This is the archive README.')
    book.writestr('__MACOSX/._intended.fb2', 'macOS resource fork')
    book.writestr('other.fb2', fb2_xml.replace('Intended book', 'Other book'))
    book.writestr('folder/INTENDED.FB2', fb2_xml)
    book.writestr('index.html', '<html><body>Archive companion page.</body></html>')
with zipfile.ZipFile(fb2_fixtures / 'single-chapter.fb2.zip', 'w', zipfile.ZIP_DEFLATED) as book:
    book.writestr('README.txt', 'This is the archive README.')
    book.writestr('folder/book.fb2', fb2_xml)
with zipfile.ZipFile(fb2_fixtures / 'missing.fb2.zip', 'w', zipfile.ZIP_DEFLATED) as book:
    book.writestr('README.txt', 'This archive contains no FictionBook.')
# Keep a legacy DOM fixture in both ordinary and ZIP form.
migration_xml = '<FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0"><description><title-info><book-title>Migration</book-title></title-info></description><body><section><p>First paragraph.</p><p>Saved reading position with <strong>inline text</strong> after it.</p></section></body></FictionBook>'
(out / 'migration.fb2').write_text(migration_xml)
with zipfile.ZipFile(out / 'migration.zip', 'w', zipfile.ZIP_DEFLATED) as archive:
    archive.writestr('migration.fb2', migration_xml)
# Identical basenames and byte lengths with different book content.
history_fixtures = out / 'history-identity'
shutil.rmtree(history_fixtures, ignore_errors=True)
for shelf, word in [('first', 'River'), ('second', 'Woods'), ('moved', None)]:
    directory = history_fixtures / shelf
    directory.mkdir(parents=True, exist_ok=True)
    if word is None:
        continue
    paragraphs = ''.join(f'<p>{word} trail {i}. Several sentences mark this reading position.</p>'
                         for i in range(180))
    (directory / 'Book.fb2').write_text(migration_xml.replace(
        '<p>First paragraph.</p>', paragraphs), encoding='utf-8')
    with zipfile.ZipFile(epub) as template, zipfile.ZipFile(directory / 'Book.epub', 'w') as archive:
        for name in template.namelist():
            contents = template.read(name)
            if name.endswith('.xhtml') and b'</body>' in contents:
                contents = contents.replace(b'</body>', paragraphs.encode() + b'</body>')
            archive.writestr(name, contents)
edition_fixtures = history_fixtures / 'editions'
edition_fixtures.mkdir()
edition_lines = [
    '<p>The lantern &amp; reading anchor marks an exact intra-paragraph offset.</p>',
    '<p>The note spans this unique quote, and the rest of the paragraph stays the same.</p>',
    '<p>This paragraph appears twice in the revised edition.</p>',
    '<p>This paragraph was removed from the revised edition.</p>',
]
for label, lines in (
        ('original', ['<p>Original opening paragraph.</p>'] + edition_lines),
        ('revised', ['<p>Opening paragraphs were added in the revised edition.</p>'] * 75
         + [edition_lines[0], edition_lines[1].replace('spans this', '<strong>spans this</strong>'),
            edition_lines[2], edition_lines[2]])):
    body = ''.join(lines)
    (edition_fixtures / f'{label}.fb2').write_text(migration_xml.replace(
        '<section><p>First paragraph.</p>', '<section><title><p>Testing recovery</p></title>' + body),
        encoding='utf-8')
    with zipfile.ZipFile(epub) as template, zipfile.ZipFile(edition_fixtures / f'{label}.epub', 'w') as archive:
        for name in template.namelist():
            contents = template.read(name)
            if name == 'OPS/chapter.xhtml':
                contents = contents.replace(b'</body>', body.encode() + b'</body>')
            archive.writestr(name, contents)
# Keep the original books available for qualification on other firmware.
baseline_history_fixtures = out / 'history-identity-baseline'
shutil.copytree(history_fixtures, baseline_history_fixtures)
# A private local CA makes HTTPS checks independent of the public network.
class TLSHandler(http.server.BaseHTTPRequestHandler):
    protocol_version = 'HTTP/1.1'
    def handle(self):
        try:
            super().handle()
        except (ConnectionResetError, ssl.SSLEOFError):
            # Negative certificate tests deliberately abort the TLS connection.
            pass
    def do_GET(self):
        if self.path == '/missing':
            self.send_response(404)
            self.send_header('Content-Length', '0')
            self.end_headers()
        elif self.path == '/slow':
            import time
            payload = b'x' * (128 * 1024)
            self.send_response(200)
            self.send_header('Content-Length', str(len(payload)))
            self.end_headers()
            try:
                for offset in range(0, len(payload), 4096):
                    self.wfile.write(payload[offset:offset+4096]); self.wfile.flush(); time.sleep(0.005)
            except (BrokenPipeError, ConnectionResetError): pass
        elif self.path == '/redirect-file':
            self.send_response(302)
            self.send_header('Location', 'file:///etc/passwd')
            self.send_header('Content-Length', '0')
            self.end_headers()
        else:
            self.send_response(200)
            self.send_header('Content-Length', str(len(b'TLS verified\n')))
            self.end_headers()
            self.wfile.write(b'TLS verified\n')
    def log_message(self, *args): pass
for name in ('trusted', 'untrusted'):
    subprocess.run(['openssl', 'req', '-x509', '-newkey', 'rsa:2048', '-nodes',
                    '-days', '1', '-subj', '/CN=Dependency regression ' + name,
                    '-addext', 'subjectAltName=IP:127.0.0.1',
                    '-keyout', str(out / (name + '.key')),
                    '-out', str(out / (name + '.crt'))],
                   check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
server = http.server.ThreadingHTTPServer(('127.0.0.1', 0), TLSHandler)
context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
context.load_cert_chain(out / 'trusted.crt', out / 'trusted.key')
server.socket = context.wrap_socket(server.socket, server_side=True)
threading.Thread(target=server.serve_forever, daemon=True).start()
tls_url = 'https://127.0.0.1:' + str(server.server_port)
readelf = tool(profile, 'readelf')
arm_attributes = subprocess.check_output([str(readelf), '-A', str(application)], text=True)
if profile['build']['cmake'].get('CR3_SHARED_PACKAGE') == 'ON':
    if not re.search(r'Tag_FP_arch: VFPv3(?:\s|$)', arm_attributes) or 'Fused-MAC' in arm_attributes:
        raise SystemExit('Shared binary exceeds the intended NEON/VFPv3 baseline')
runtime_check = check_runtime(application, runtime, readelf, profile['firmware'])
startup = None
if profile.get('device_registry'):
    startup = probe_startup(application, runtime, qemu, out, root / profile['package']['assets'] / 'Welcome.fb2',
                            root / profile['package']['assets'] / 'runtime-entry.app')
    (out / 'startup.log').write_text(startup['stdout'] + startup['stderr'])
    if not startup['control_transferred']:
        raise SystemExit('Production runtime entry point did not reach the application; see startup.log')
    startup['stdout'] = startup['stdout'][-2000:]
    startup['stderr'] = startup['stderr'][-3000:]
symbols = subprocess.check_output([str(readelf), '--dyn-syms', '--wide', str(application)], text=True)
if re.search(r'\b(?:FT_|jpeg_|png_|curl_|hb_|fribidi_|deflate|inflate|zlibVersion)\w*\b', symbols):
    raise SystemExit('Application must not import/export firmware copies of private library APIs')
needed = subprocess.check_output([str(readelf), '-d', str(application)], text=True)
if re.search(r'NEEDED.*\[lib(?:png|z\.|curl|harfbuzz|fribidi)', needed):
    raise SystemExit('Application must link private bundled libraries')
passed = []
for name, sources, engine, arguments in [
    ('shared-device-profiles', ['tests/shared-device-profiles.cpp'], True, [firmware / 'ebrmain/cramfs/fonts/DejaVuSans.ttf', root / 'data/pocketbook-armv7/cr3-defaults.ini']),
    ('reference-initialization', ['tests/lvref-static-global.cpp', 'tests/lvref-static-sentinel.cpp'], False, []),
    ('frontlight-status', ['tests/frontlight-status.cpp'], True, [firmware / 'ebrmain/cramfs/fonts/DejaVuSans.ttf', out]),
    ('standby-frontlight', ['tests/standby-frontlight.cpp'], False, []),
    ('css-null-ancestor', ['tests/css-selector-null-ancestor.cpp'], True, []),
    ('gray-buffer-copy', ['tests/gray-buffer-copy.cpp'], True, []),
    ('image-scaling', ['tests/image-scaling.cpp'], True, []),
    ('hyphenation-metadata', ['tests/hyphenation-metadata.cpp'], True, [out]),
    ('rtl-rendering', ['tests/rtl-rendering.cpp'], True, [firmware / 'ebrmain/cramfs/fonts/DejaVuSans.ttf', rtl_books, root / 'cr3gui/data/epub.css', root / 'cr3gui/data/fb2.css']),
    ('fb2-embedded-binaries', ['tests/fb2-embedded-binaries.cpp'], True, []),
    ('document-directory', ['tests/document-directory.cpp'], True, [firmware / 'ebrmain/cramfs/fonts/DejaVuSans.ttf', html_book, html_cache]),
    ('ordered-list-numbering', ['tests/ordered-list-numbering.cpp'], True, [firmware / 'ebrmain/cramfs/fonts/DejaVuSans.ttf']),
    ('performance-caches', ['tests/performance-caches.cpp'], True, [firmware / 'ebrmain/cramfs/fonts/DejaVuSans.ttf', out]),
    ('in-book-search', ['tests/in-book-search.cpp'], True, [firmware / 'ebrmain/cramfs/fonts/DejaVuSans.ttf']),
    ('reader-checkpoint', ['tests/reader-checkpoint.cpp'], True, [firmware / 'ebrmain/cramfs/fonts/DejaVuSans.ttf', firmware / 'ebrmain/cramfs/fonts/DejaVuSans-Bold.ttf', firmware / 'ebrmain/cramfs/fonts/DroidSans.ttf', out]),
    ('settings-editor', ['tests/settings-editor.cpp', 'cr3gui/src/settings.cpp', 'cr3gui/src/fsmenu.cpp', 'cr3gui/src/pb_file_associations.cpp'], True, [firmware / 'ebrmain/cramfs/fonts/DejaVuSans.ttf', firmware / 'ebrmain/cramfs/fonts/DejaVuSans-Bold.ttf', build / 'cr3gui/pb631fw5.cr3skin', out, build / 'i18n/fr/LC_MESSAGES/cr3.mo']),
    ('file-associations', ['tests/file-associations.cpp', 'cr3gui/src/pb_file_associations.cpp'], True, [out]),
    ('reader-screens', ['tests/reader-screens.cpp'], True, [firmware / 'ebrmain/cramfs/fonts/DejaVuSans.ttf', firmware / 'ebrmain/cramfs/fonts/DejaVuSans-Bold.ttf', build / 'cr3gui/pb631fw5.cr3skin', build / 'i18n/ru/LC_MESSAGES/cr3.mo', out]),
    ('reader-input', ['tests/reader-input.cpp'], True, [firmware / 'ebrmain/cramfs/fonts/DejaVuSans.ttf', build / 'cr3gui/pb631fw5.cr3skin', search_epub, single_chapter, landmarks_epub, landmarks_cache, map_epub]),
    ('quick-menu-icons', ['tests/quick-menu-icons.cpp'], True, [build / 'cr3gui/pb631fw5.cr3skin', build / 'cr3gui/pb626fw5.cr3skin', firmware / 'ebrmain/cramfs/fonts/DejaVuSans.ttf']),
    ('translation-lookup', ['tests/translation-lookup.cpp'], True, [build / 'i18n/ru/LC_MESSAGES/cr3.mo']),
    ('skin-language-symbol', ['tests/skin-language-symbol.cpp'], True, [firmware / 'ebrmain/cramfs/fonts/DejaVuSans.ttf', firmware / 'ebrmain/cramfs/fonts/DejaVuSans-Bold.ttf', build / 'cr3gui/pb631fw5.cr3skin', out]),
    ('document-render', ['tests/document-render-startup.cpp'], True, [firmware / 'ebrmain/cramfs/fonts/DejaVuSans.ttf', firmware / 'ebrmain/cramfs/fonts/DejaVuSans-Bold.ttf', firmware / 'ebrmain/cramfs/fonts/DroidSans.ttf', root / profile['package']['assets'] / 'cr3-defaults.ini', root / 'cr3gui/data/hyph/', epub, root / 'cr3gui/data/fb2.css', linked_styles_epub, root / 'cr3gui/data/epub.css', fb2_fixtures]),
    ('reading-state-migration', ['tests/reading-state-migration.cpp'], True, [firmware / 'ebrmain/cramfs/fonts/DejaVuSans.ttf', out / 'migration.fb2', out / 'migration.zip', baseline_history_fixtures]),
    ('dependency-compatibility', ['tests/dependency-compatibility.cpp'], True, [out]),
    ('web-tls', ['tests/web-tls.cpp', 'cr3gui/src/web.cpp', 'cr3gui/src/web_transfer.cpp'], True, [tls_url, out / 'trusted.crt', out / 'untrusted.crt', out]),
    ('dictionary-browser', ['tests/dictionary-browser.cpp'], True, []),
    ('dictionary-safety', ['tests/dictionary-safety.cpp'], True, []),
    ('native-dictionary-api', ['tests/native-dictionary-api.cpp', 'cr3gui/src/pb_dictionary_engine.cpp', 'cr3gui/src/stardict.cpp'], True, [dictionary_storage]),
    ('dictionary-download', ['tests/dictionary-download.cpp', 'cr3gui/src/stardict.cpp', 'cr3gui/src/stardict_install.cpp'], True, [firmware / 'ebrmain/cramfs/fonts/DejaVuSans.ttf', build / 'cr3gui/pb631fw5.cr3skin', out, build / 'i18n/ru/LC_MESSAGES/cr3.mo']),
    ('stardict', ['tests/stardict.cpp', 'cr3gui/src/stardict.cpp', 'cr3gui/src/stardict_install.cpp'], True, [out]),
    ('history-persistence', ['tests/history-persistence.cpp'], True, [out]),
    ('ota-ui', ['tests/ota-ui.cpp'], True, [out, build / 'i18n/ru/LC_MESSAGES/cr3.mo']),
    ('ota-package', ['tests/ota-package.cpp'], True, [out]),
    ('archive-boundaries', ['tests/archive-boundaries.cpp'], True, [out]),
    ('atomic-faults', ['tests/atomic-faults.cpp'], True, [out]),
]:
    binary = out / name
    test_options = options
    if name == 'native-dictionary-api':
        fixture = out / 'native-dictionary-fixture.so'
        subprocess.run([str(compiler).replace('-g++', '-gcc'), '-shared', '-fPIC',
                        'tests/native-dictionary-api-library.c', '-o', str(fixture)], check=True)
        test_options = options + ['-DCR3_NATIVE_DICTIONARY_LIBRARY="' + str(fixture) + '"',
                                  '-DCR3_DICTIONARY_STORAGE="' + str(dictionary_storage) + '"']
    if name in ('settings-editor', 'reader-screens', 'reader-input', 'quick-menu-icons'):
        # The real menu must exercise the application's OTA/touch feature flags.
        app_flags = (build / 'cr3gui/CMakeFiles/cr3-pb.app.dir/flags.make').read_text()
        test_options = flags('CXX_DEFINES', app_flags) + flags('CXX_INCLUDES', app_flags) + flags('CXX_FLAGS', app_flags)
    command = [compiler] + test_options + sources
    if name in ('reader-screens', 'quick-menu-icons'):
        # Exercise the actual frontend screens without entering InkViewMain.
        objects = sorted((build / 'cr3gui/CMakeFiles/cr3-pb.app.dir').rglob('*.o'))
        entry = next(p for p in objects if p.name == 'cr3pocketbook.cpp.o')
        renamed = out / (name + '-app.o')
        subprocess.run([str(compiler).replace('-g++', '-objcopy'), '--redefine-sym',
                        'main=cr3_application_main', str(entry), str(renamed)], check=True)
        command += [renamed if p == entry else p for p in objects]
    if name == 'reader-input':
        # This regression includes the event handler and supplies its own InkView stubs.
        objects = sorted((build / 'cr3gui/CMakeFiles/cr3-pb.app.dir').rglob('*.o'))
        command += ['-DCR3_DICTIONARY_STORAGE="' + str(out / 'stardict-fixtures/scroll-storage') + '"',
                    'cr3gui/src/pb_dictionary_engine.cpp']
        command += [p for p in objects if p.name not in ('cr3pocketbook.cpp.o', 'pb_dictionary_engine.cpp.o')]
        command += ['-Wl,--wrap=_ZN9LVDocView14getNodeByPointE7lvPointb']
    if engine:
        command += ['-Wl,--exclude-libs,ALL', '-Wl,--start-group'] + libraries + ['-Wl,--end-group', '-linkview'] + ['-l' + name for name in dependencies['runtime']]
    subprocess.run([str(x) for x in command + ['-o', binary]], check=True)
    test_command = [str(x) for x in [qemu, '-L', runtime, '-E',
                                    'LD_LIBRARY_PATH=' + str(runtime / 'lib'), binary] + arguments]
    subprocess.run(test_command, check=True, timeout=30)
    if name == 'reader-screens':
        with TemporaryDirectory(prefix='history-retention-', dir=out) as directory:
            for mode in ('save-history', 'reopen-history'):
                subprocess.run(test_command[:-1] + [directory, mode], check=True, timeout=30)
    if name == 'reader-input':
        with TemporaryDirectory(prefix='retry-save-', dir=out) as directory:
            for mode in ('retry-save', 'reopen-after-retry'):
                subprocess.run(test_command + [directory, mode], check=True, timeout=30)
        with TemporaryDirectory(prefix='dictionary-panel-', dir=out) as directory:
            for mode in ('expand-dictionary', 'collapse-dictionary', 'reopen-dictionary'):
                subprocess.run(test_command + [directory, mode], check=True, timeout=30)
        with TemporaryDirectory(prefix='reading-time-', dir=out) as directory:
            for mode in ('save-reading-time', 'reopen-reading-time'):
                subprocess.run(test_command + [directory, mode], check=True, timeout=30)
        with TemporaryDirectory(prefix='quick-shortcuts-', dir=out) as directory:
            for mode in ('configure-quick-shortcuts', 'reopen-quick-shortcuts', 'reopen-quick-defaults'):
                subprocess.run(test_command + [directory, mode], check=True, timeout=30)
        with TemporaryDirectory(prefix='frontlight-presets-', dir=out) as directory:
            for mode in ('save-frontlight-presets', 'reopen-frontlight-presets'):
                subprocess.run(test_command + [directory, mode], check=True, timeout=30)
        with TemporaryDirectory(prefix='book-load-cancel-', dir=out) as directory:
            fixture = Path(directory)
            paragraphs = ''.join(
                f'<p>Paragraph {i}. ' +
                'Ships crossing the harbor follow a narrow channel between the breakwaters. ' * 4 + '</p>'
                for i in range(6500))
            (fixture / 'large.fb2').write_text(
                '<FictionBook><body><section>' + paragraphs + '</section></body></FictionBook>')
            with zipfile.ZipFile(epub) as source, zipfile.ZipFile(fixture / 'large.epub', 'w') as archive:
                for entry in source.namelist():
                    data = source.read(entry)
                    if entry == 'OPS/chapter.xhtml':
                        data = data.replace(b'</body>', paragraphs.encode() + b'</body>')
                    archive.writestr(entry, data)
            subprocess.run(test_command + [directory, 'cancel-book-open'], check=True, timeout=120)
    if name == 'atomic-faults':
        preload = out / 'atomic-fsync-failure.so'
        subprocess.run([str(compiler).replace('-g++', '-gcc'), '-shared', '-fPIC',
                        'tests/atomic-fsync-failure.c', '-o', str(preload)], check=True)
        subprocess.run([str(x) for x in [qemu, '-L', runtime, '-E',
                       'LD_LIBRARY_PATH=' + str(runtime / 'lib'), '-E',
                       'LD_PRELOAD=' + str(preload), binary, out, 'sync-failure']],
                       check=True, timeout=30)
    passed.append(name)
    print('PASS:', name, flush=True)
server.shutdown()
server.server_close()
if source_metadata(root) != source_before:
    raise SystemExit('Sources changed while tests were running')
report = {
    'schema': 1, 'status': 'passed', 'passed': passed,
    'finished_at': datetime.datetime.now(datetime.timezone.utc).isoformat(),
    'binary_sha256': sha256(application), 'source': source_before,
    'target': target_evidence(profile), 'runtime_compatibility': runtime_check,
    'startup_probe': startup,
    'arm_attributes': arm_attributes,
    'configuration_sha256': sha256(build / 'crengine/CMakeFiles/crengine.dir/flags.make'),
    'environment': 'ARM/QEMU with extracted PocketBook firmware runtime; no physical device test',
}
report_path.write_text(json.dumps(report, indent=2) + '\n')
