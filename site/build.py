"""Wraps site/page.html into docs/index.html, the page GitHub Pages serves."""
import pathlib
root=pathlib.Path(__file__).resolve().parent.parent
p=(root/'site/page.html').read_text('utf-8'); i=p.index('</style>')+8
head,body=p[:i],p[i:]
(root/'docs/index.html').write_text('<!doctype html>\n<html lang="en">\n<head>\n<meta charset="utf-8">\n<meta name="viewport" content="width=device-width,initial-scale=1,viewport-fit=cover">\n<meta name="description" content="A small frosted emoji picker for Windows that opens at your cursor. Free and open source.">\n<link rel="icon" href="mote.png">\n'+head+'\n</head>\n<body>'+body+'</body>\n</html>\n','utf-8')
