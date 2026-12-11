# Manual sources

`pages/NN.html` hold each manual page's text. The first line of each is
`<!--file.html|Title|one-line summary-->`.

Build the HTML manual (from the project folder):

    perl docs/manual-src/build_manual.pl docs/manual-src/pages docs/manual

Build the printable A4 PDF (`docs/Bookr-manual.pdf`, for booklet printing):

    PAGES="3,5,8,..." perl docs/manual-src/build_print.pl docs/manual-src/pages manual-print.html "file:///C:/path/to/docs/manual/img"
    msedge --headless=new --no-pdf-header-footer --print-to-pdf=docs\Bookr-manual.pdf manual-print.html

`PAGES` lists the page each chapter starts on, for the contents page; set
`LIMIT=N` to build only the first N chapters, and count the pages that makes
to find where chapter N+1 starts.
