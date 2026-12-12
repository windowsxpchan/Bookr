use strict; use warnings;
use FindBin;
my $VER = do { open my $c, "<", "$FindBin::Bin/../../CMakeLists.txt" or die "CMakeLists.txt: $!"; local $/; (<$c> =~ /project\([^)]*VERSION\s+([0-9.]+)/)[0] or die "no version" };
my ($src, $out) = @ARGV;
my @groups = (
  ['Start',          [qw(index getting-started faq)]],
  ['Everyday work',  [qw(tickets customers notifications quotations)]],
  ['Stock',          [qw(stock selling orders)]],
  ['Money',          [qw(accounts contracts reports)]],
  ['Staff',          [qw(scheduler timeclock)]],
  ['Setting up',     [qw(setup printing data command-line)]],
);
my (%title, %lead, %body);
opendir my $d, $src or die; for my $f (sort grep /\.html$/, readdir $d) {
  open my $fh, '<:raw', "$src/$f" or die; local $/; my $t = <$fh>;
  $t =~ s/\A<!--([^|]+)\|([^|]+)\|(.*?)-->\n// or die "no header in $f";
  my ($file, $ti, $le) = ($1, $2, $3);
  (my $name = $file) =~ s/\.html$//;
  $title{$name} = $ti; $lead{$name} = $le; $body{$name} = $t;
}
my @order = map { @{$_->[1]} } @groups;
for my $p (@order) { die "missing page $p" unless $body{$p} }
for my $i (0 .. $#order) {
  my $p = $order[$i];
  my $nav = '';
  for my $g (@groups) {
    my $first = $g == $groups[0] ? ' class="first"' : '';
    $nav .= "    <h4$first>$g->[0]</h4>\n";
    for my $q (@{$g->[1]}) {
      my $here = $q eq $p ? ' class="here" aria-current="page"' : '';
      $nav .= "    <a href=\"$q.html\"$here>$title{$q}</a>\n";
    }
  }
  my $prev = $i > 0 ? "<a class=\"prev\" href=\"$order[$i-1].html\">&larr; $title{$order[$i-1]}</a>" : '';
  my $next = $i < $#order ? "<a class=\"next\" href=\"$order[$i+1].html\">$title{$order[$i+1]} &rarr;</a>" : '';
  my $h1 = $p eq 'index' ? 'Bookr manual' : $title{$p};
  my $doc_title = $p eq 'index' ? 'Bookr manual' : "$title{$p} - Bookr manual";
  open my $o, '>:raw', "$out/$p.html" or die;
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
<div class="top"><img src="img/bookr.png" alt=""><a href="index.html">Bookr manual</a><span>version $VER</span></div>
<div class="wrap">
  <div class="side" role="navigation">
$nav  </div>
  <div class="main" role="main">
<h1>$h1</h1>
<p class="lead">$lead{$p}</p>
$body{$p}
<div class="pager">$prev $next</div>
<div class="foot">Bookr $VER</div>
  </div>
</div>
</body>
</html>
HTML
  close $o;
}
print scalar(@order), " pages\n";
