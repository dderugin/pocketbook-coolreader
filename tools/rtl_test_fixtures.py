"""Generate small Arabic and Hebrew books for the PocketBook rendering test."""

from zipfile import ZIP_DEFLATED, ZIP_STORED, ZipFile


def create(directory):
    directory.mkdir(exist_ok=True)
    for language, title, paragraphs in (
        ("ar", "اختبار القراءة", ("سلام ABC 123 عالم", "لا", "ﻻ")),
        ("he", "בדיקת קריאה", ("שלום ABC 123 עולם", "שָׁלוֹם", "שלום")),
    ):
        body = "".join(f"<p>{line}</p>" for line in paragraphs)
        (directory / f"{language}.fb2").write_text(f'''<?xml version="1.0" encoding="UTF-8"?>
<FictionBook xmlns="http://www.gribuser.ru/xml/fictionbook/2.0">
  <description>
    <title-info><genre>nonf_publicism</genre><author><nickname>CoolReader</nickname></author>
      <book-title>{title}</book-title><lang>{language}</lang></title-info>
    <document-info><author><nickname>CoolReader</nickname></author><date>2026</date>
      <id>coolreader-rtl-{language}</id><version>1.0</version></document-info>
  </description>
  <body><section>{body}</section></body>
</FictionBook>''', encoding="utf-8")
        with ZipFile(directory / f"{language}.epub", "w", ZIP_DEFLATED) as book:
            book.writestr("mimetype", "application/epub+zip", compress_type=ZIP_STORED)
            book.writestr("META-INF/container.xml", '''<container version="1.0"
  xmlns="urn:oasis:names:tc:opendocument:xmlns:container"><rootfiles>
    <rootfile full-path="book.opf" media-type="application/oebps-package+xml"/>
  </rootfiles></container>''')
            book.writestr("book.opf", f'''<package version="3.0" unique-identifier="id"
  xmlns="http://www.idpf.org/2007/opf">
  <metadata xmlns:dc="http://purl.org/dc/elements/1.1/">
    <dc:identifier id="id">coolreader-rtl-{language}</dc:identifier>
    <dc:title>{title}</dc:title><dc:language>{language}</dc:language>
    <meta property="dcterms:modified">2026-01-01T00:00:00Z</meta>
  </metadata>
  <manifest>
    <item id="chapter" href="chapter.xhtml" media-type="application/xhtml+xml"/>
    <item id="nav" href="nav.xhtml" media-type="application/xhtml+xml" properties="nav"/>
  </manifest>
  <spine><itemref idref="chapter"/></spine>
</package>''')
            book.writestr("nav.xhtml", f'''<html xmlns="http://www.w3.org/1999/xhtml"
  xmlns:epub="http://www.idpf.org/2007/ops" xml:lang="{language}" dir="rtl">
  <head><title>{title}</title></head>
  <body><nav epub:type="toc"><ol><li><a href="chapter.xhtml">{title}</a></li></ol></nav></body>
</html>''')
            first_word = paragraphs[0].split()[0]
            last_word = paragraphs[0].split()[-1]
            book.writestr("chapter.xhtml", f'''<html xmlns="http://www.w3.org/1999/xhtml"
  xml:lang="{language}" dir="rtl">
  <head><title>{title}</title></head>
  <body>{body}<p dir="rtl">ABC {first_word}</p>
    <p dir="ltr"><span dir="rtl">DEF {first_word}<br/>GHI {first_word}</span></p>
    <p dir="ltr" style="white-space: pre"><span dir="rtl">JKL {first_word}
MNO {first_word}</span></p>
    <p dir="rtl">{first_word} <span dir="rtl"> {last_word}</span></p>
    <p dir="rtl">{first_word} <span dir="rtl">{last_word}</span></p>
  </body>
</html>''')
