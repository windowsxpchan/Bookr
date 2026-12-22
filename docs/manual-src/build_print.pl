# One HTML file of the whole manual, laid out for A5 pages.
use strict; use warnings;
use FindBin;
my $VER = do { open my $c, "<", "$FindBin::Bin/../../CMakeLists.txt" or die "CMakeLists.txt: $!"; local $/; (<$c> =~ /project\([^)]*VERSION\s+([0-9.]+)/)[0] or die "no version" };
my ($src, $out, $img) = @ARGV;
my @order = qw(index getting-started tickets customers notifications quotations network phone-app stock selling orders
               accounts contracts reports scheduler timeclock setup printing data command-line faq);
my (%title, %lead, %body);
opendir my $d, $src or die;
for my $f (grep /\.html$/, readdir $d) {
  open my $fh, '<:raw', "$src/$f" or die; local $/; my $t = <$fh>; $t =~ s/\r\n/\n/g;
  $t =~ s/\A<!--([^|]+)\|([^|]+)\|(.*?)-->\n// or die;
  my ($file, $ti, $le) = ($1, $2, $3); (my $n = $file) =~ s/\.html$//;
  ($title{$n}, $lead{$n}, $body{$n}) = ($ti, $le, $t);
}
my $toc = ''; my $chapters = ''; my $i = 0;
my @pg = split /,/, ($ENV{PAGES} || '');
my $limit = $ENV{LIMIT} || 99;
for my $p (@order) {
  $i++;
  my $pn = $pg[$i - 1] || '';
  my $t = $p eq 'index' ? 'Welcome' : $title{$p};
  $toc .= "<li><span>$i</span>$t<em>$pn</em></li>\n";
  my $b = $body{$p};
  $b =~ s/src="img\//src="$img\//g;
  $b =~ s/<a class="card"/<a/g;
  $b =~ s/<a href="[^"]*"[^>]*>(.*?)<\/a>/<span class="ref">$1<\/span>/gs;   # no links on paper
  if ($i <= $limit) {
    $chapters .= "<div class=\"chapter\"><div class=\"num\">$i</div><h1>$t</h1>\n<p class=\"lead\">$lead{$p}</p>\n$b\n</div>\n";
  }
}
open my $o, '>:raw', $out or die;
print $o <<"HTML";
<!DOCTYPE html>
<html lang="en"><head><meta charset="utf-8"><title>Bookr manual</title>
<style>
\@page { size: A4; margin: 18mm 18mm 20mm 18mm;
  \@bottom-center { content: counter(page); font: 9pt "Segoe UI", Arial, sans-serif; color: #555; } }
\@page :first { \@bottom-center { content: none; } }
\@page blank { \@bottom-center { content: none; } }
* { box-sizing: border-box; }
body { margin: 0; font: 10.5pt/1.5 "Segoe UI", Arial, sans-serif; color: #111; }
.cover { height: 250mm; text-align: center; padding-top: 60mm; break-after: page; }
.cover img { width: 34mm; height: 34mm; }
.cover h1 { font-size: 30pt; margin: 8mm 0 2mm; }
.cover p { font-size: 12pt; color: #444; margin: 0; }
.cover .ver { margin-top: 90mm; font-size: 10pt; color: #666; }
.toc { break-after: page; }
.toc h1 { font-size: 18pt; margin: 0 0 6mm; }
.toc ol { list-style: none; padding: 0; margin: 0; }
.toc li { padding: 1.6mm 0; border-bottom: 0.3mm solid #ddd; font-size: 11pt; }
.toc li span { display: inline-block; width: 9mm; color: #2f6fbd; font-weight: bold; }
.toc li em { float: right; font-style: normal; color: #444; }
.chapter { break-before: page; }
.num { font-size: 10pt; color: #2f6fbd; font-weight: bold; letter-spacing: 1px; }
h1 { font-size: 22pt; line-height: 1.2; margin: 1mm 0 2mm; }
.lead { font-size: 10.5pt; color: #444; margin: 0 0 4mm; }
h2 { font-size: 14pt; margin: 6mm 0 2mm; padding-top: 1.5mm; border-top: 0.3mm solid #ccc; break-after: avoid; }
h3 { font-size: 10.5pt; margin: 4mm 0 1mm; break-after: avoid; }
p, ul, ol, table { margin: 0 0 2.5mm; }
ul, ol { padding-left: 5mm; }
li { margin: 0.6mm 0; }
.ui { font-weight: bold; }
.ref { font-style: italic; }
code, kbd { font: 8.5pt Consolas, "Courier New", monospace; background: #eef1f6; padding: 0 1mm; border-radius: 1mm; }
kbd { border: 0.2mm solid #bbb; }
pre { background: #eef1f6; padding: 2mm 3mm; font-size: 8.5pt; white-space: pre-wrap; word-break: break-all; border-radius: 1.5mm; break-inside: avoid; }
pre code { background: none; padding: 0; }
table { border-collapse: collapse; width: 100%; font-size: 9.5pt; break-inside: auto; }
tr { break-inside: avoid; }
th, td { text-align: left; vertical-align: top; padding: 1mm 1.5mm; border-bottom: 0.2mm solid #ccc; }
th { background: #f0f2f6; }
.note, .warn, .tip { border-left: 1mm solid #e8c95a; background: #fff6d6; padding: 2mm 3mm; margin: 0 0 3mm; break-inside: avoid; border-radius: 1mm; }
.warn { border-left-color: #e09a9a; background: #fde8e8; }
.tip { border-left-color: #2f6fbd; background: #e6eef9; }
.note p, .warn p, .tip p { margin: 0; }
.figure { margin: 1mm 0 4mm; break-inside: avoid; text-align: center; }
.figure img { max-width: 100%; max-height: 125mm; border: 0.2mm solid #bbb; }
.caption { font-size: 8pt; color: #555; margin-top: 1mm; }
ol.steps { list-style: none; padding-left: 0; counter-reset: step; }
ol.steps li { counter-increment: step; position: relative; padding-left: 7mm; margin: 1.5mm 0; }
ol.steps li:before { content: counter(step); position: absolute; left: 0; top: 0.2mm; width: 4.6mm; height: 4.6mm;
  line-height: 4.6mm; text-align: center; border-radius: 2.3mm; background: #2f6fbd; color: #fff; font-size: 7.5pt; font-weight: bold; }
.cards a, .cards span.ref { display: block; padding: 1.5mm 0; border-bottom: 0.2mm solid #ddd; font-style: normal; color: inherit; text-decoration: none; }
.cards b { color: #2f6fbd; }
.cards small { display: block; color: #555; font-size: 8.5pt; }
.swatch { display: inline-block; width: 3mm; height: 3mm; vertical-align: middle; border: 0.2mm solid #999; margin-right: 1mm; }
.blank { page: blank; break-before: page; height: 1mm; }
</style></head><body>
<div class="cover"><img src="$img/bookr.png" alt=""><h1>Bookr</h1><p>User manual</p><p class="ver">Version $VER</p></div>
<div class="toc"><h1>Contents</h1><ol>
$toc</ol></div>
$chapters
</body></html>
HTML
