use strict; use warnings;
use FindBin;
my $VER = do { open my $c, "<", "$FindBin::Bin/../../CMakeLists.txt" or die "CMakeLists.txt: $!"; local $/; (<$c> =~ /project\([^)]*VERSION\s+([0-9.]+)/)[0] or die "no version" };
my ($src, $out) = @ARGV;
my @groups = (
  ['Start',          [qw(index getting-started faq)]],
  ['Everyday work',  [qw(tickets customers notifications quotations network phone-app)]],
  ['Stock',          [qw(stock selling orders)]],
  ['Money',          [qw(accounts contracts reports)]],
  ['Staff',          [qw(scheduler timeclock)]],
  ['Setting up',     [qw(setup printing data command-line)]],
);
my (%title, %lead, %body);
opendir my $d, $src or die; for my $f (sort grep /\.html$/, readdir $d) {
  open my $fh, '<:raw', "$src/$f" or die; local $/; my $t = <$fh>; $t =~ s/\r\n/\n/g;
  $t =~ s/\A<!--([^|]+)\|([^|]+)\|(.*?)-->\n// or die "no header in $f";
  my ($file, $ti, $le) = ($1, $2, $3);
  (my $name = $file) =~ s/\.html$//;
  $title{$name} = $ti; $lead{$name} = $le; $body{$name} = $t;
}
my @order = map { @{$_->[1]} } @groups;
for my $p (@order) { die "missing page $p" unless $body{$p} }

# The search box, on every page. The suggestions and the results page come
# from search.js and the index in search-index.js (plain ES3, so IE8 runs it).
my $searchbox = <<'BOX';
<form class="search" action="search.html" method="get" role="search"><label for="q" class="hide">Search the manual</label><input type="text" id="q" name="q" autocomplete="off" placeholder="Search the manual" title="Search the manual"><button type="submit">Search</button></form>
BOX
chomp $searchbox;

sub page {
  my ($file, $here, $h1, $doc_title, $lead, $body, $pager) = @_;
  my $nav = '';
  for my $g (@groups) {
    my $first = $g == $groups[0] ? ' class="first"' : '';
    $nav .= "    <h4$first>$g->[0]</h4>\n";
    for my $q (@{$g->[1]}) {
      my $cls = $q eq $here ? ' class="here" aria-current="page"' : '';
      $nav .= "    <a href=\"$q.html\"$cls>$title{$q}</a>\n";
    }
  }
  my $leadp = $lead ne '' ? "<p class=\"lead\">$lead</p>\n" : '';
  open my $o, '>:raw', "$out/$file" or die;
  print $o <<"HTML";
<!DOCTYPE html>
<html lang="en">
<head>
<meta http-equiv="Content-Type" content="text/html; charset=utf-8">
<meta http-equiv="X-UA-Compatible" content="IE=edge">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>$doc_title</title>
<link rel="stylesheet" href="style.css">
<link rel="icon" href="img/bookr.png">
</head>
<body>
<div class="top">$searchbox<img src="img/bookr.png" alt=""><a href="index.html">Bookr manual</a><span>version $VER</span></div>
<div class="wrap">
  <div class="side" role="navigation">
$nav  </div>
  <div class="main" role="main">
<h1>$h1</h1>
$leadp$body
$pager<div class="foot">Bookr $VER</div>
  </div>
</div>
<script type="text/javascript" src="search-index.js"></script>
<script type="text/javascript" src="search.js"></script>
</body>
</html>
HTML
  close $o;
}

for my $i (0 .. $#order) {
  my $p = $order[$i];
  my $prev = $i > 0 ? "<a class=\"prev\" href=\"$order[$i-1].html\">&larr; $title{$order[$i-1]}</a>" : '';
  my $next = $i < $#order ? "<a class=\"next\" href=\"$order[$i+1].html\">$title{$order[$i+1]} &rarr;</a>" : '';
  my $h1 = $p eq 'index' ? 'Bookr manual' : $title{$p};
  my $doc_title = $p eq 'index' ? 'Bookr manual' : "$title{$p} - Bookr manual";
  page("$p.html", $p, $h1, $doc_title, $lead{$p}, $body{$p}, "<div class=\"pager\">$prev $next</div>\n");
}
page('search.html', '', 'Search', 'Search - Bookr manual', '',
     "<div id=\"results\"><p>Type what you are looking for in the box at the top.</p></div>\n"
     . "<noscript><p>Searching needs JavaScript. Use the list of chapters instead.</p></noscript>", '');

# ---- the search index: one entry for each page's opening and each section ----
my %ent = (amp => '&', lt => '<', gt => '>', quot => '"', apos => "'", nbsp => ' ',
           rarr => "\x{2192}", larr => "\x{2190}", times => "\x{d7}", pound => "\x{a3}",
           euro => "\x{20ac}", mdash => "\x{2014}", ndash => "\x{2013}", hellip => "\x{2026}");
sub plain {
  my $h = shift;
  utf8::decode($h);
  $h =~ s/<\/?(?:p|li|ol|ul|div|h\d|tr|td|th|table|br|pre|dl|dt|dd)\b[^>]*>/ /gi;
  $h =~ s/<[^>]*>//g;
  $h =~ s/&#(\d+);/chr($1)/ge;
  $h =~ s/&(\w+);/exists $ent{$1} ? $ent{$1} : " "/ge;
  $h =~ s/\s+/ /g; $h =~ s/^ | $//g;
  return $h;
}
sub js {
  my $s = shift;
  $s =~ s/\\/\\\\/g; $s =~ s/"/\\"/g; $s =~ s/</\\x3c/g;
  $s =~ s/([^\x20-\x7e])/sprintf("\\u%04x", ord $1)/ge;
  return "\"$s\"";
}
my @rows;
for my $p (@order) {
  my $pt = plain($title{$p});
  my @parts = split /(?=<h[23][^>]*>)/, $body{$p};
  my $intro = $parts[0] =~ /^<h[23]/ ? '' : shift @parts;
  push @rows, [$pt, '', "$p.html", plain("$lead{$p} $intro")];
  my $last_h2 = '';
  for my $s (@parts) {
    $s =~ /^<h([23])([^>]*)>(.*?)<\/h\1>(.*)\z/s or next;
    my ($lvl, $attr, $head, $rest) = ($1, $2, $3, $4);
    my $id = $attr =~ /id="([^"]+)"/ ? $1 : '';
    my $url = $id ne '' ? "$p.html#$id" : "$p.html";
    my $hd = plain($head);
    if ($lvl eq '3' && $id eq '' && @rows && $rows[-1][2] =~ /^\Q$p.html\E/) {   # fold it into its section
      $rows[-1][3] .= ' ' . plain("$head $rest");
      next;
    }
    push @rows, [$pt, $hd, $url, plain($rest)];
  }
}
open my $ix, '>:raw', "$out/search-index.js" or die;
print $ix "/* Search index for the Bookr manual, made by build_manual.pl: [page, section, link, text] */\n";
print $ix "var BOOKR_SEARCH = [\n", join(",\n", map { '[' . join(',', map { js($_) } @$_) . ']' } @rows), "\n];\n";
close $ix;
print scalar(@order), " pages, ", scalar(@rows), " search entries\n";
