<?php
/* Bookr WebLink - the stock items marked "Listed on the WebLink stock
 * pages" in Bookr, with a search box and a category filter. */
require __DIR__ . '/weblink.php';

$q = isset($_GET['q']) ? trim((string)$_GET['q']) : '';
$cat = isset($_GET['cat']) ? (string)$_GET['cat'] : '';
$items = wl_stock();
$cur = wl_currency();

wl_page_begin('Stock');
echo '<h1>Stock</h1>';
if ($items === null) {
    echo '<p class="err">The stock list isn\'t available just now. Please try again later.</p>';
    wl_page_end();
    exit;
}

$cats = [];
foreach ($items as $it) {
    if ($it['category'] !== '') {
        $cats[$it['category']] = true;
    }
}
ksort($cats, SORT_NATURAL | SORT_FLAG_CASE);

echo '<form class="card" method="get" action="stock.php">',
     '<label for="q">Search</label><input id="q" name="q" value="', h($q), '"> ',
     '<label for="cat">Category</label><select id="cat" name="cat"><option value="">All</option>';
foreach (array_keys($cats) as $c) {
    echo '<option value="', h($c), '"', $c === $cat ? ' selected' : '', '>', h($c), '</option>';
}
echo '</select> <button type="submit">Show</button></form>';

$shown = [];
foreach ($items as $it) {
    if ($cat !== '' && $it['category'] !== $cat) {
        continue;
    }
    if ($q !== '' && stripos($it['description'] . ' ' . $it['number'] . ' ' . $it['category'], $q) === false) {
        continue;
    }
    $shown[] = $it;
}
usort($shown, function ($a, $b) {
    return strnatcasecmp($a['description'], $b['description']);
});

echo '<div class="card"><table><tr><th>Item</th><th>Category</th><th class="n">Price</th>',
     '<th class="n">In stock</th></tr>';
foreach ($shown as $it) {
    $price = $it['price'] === '' ? 'Ask us' : $cur . $it['price'];
    $qty = (int)$it['quantity'];
    echo '<tr><td>', h($it['description']),
         $it['unit'] !== '' ? ' <span class="muted">(' . h($it['unit']) . ')</span>' : '',
         '</td><td>', h($it['category']), '</td><td class="n">', h($price), '</td><td class="n">',
         $qty > 0 ? h($qty) : 'Out of stock', '</td></tr>';
}
if (!$shown) {
    echo '<tr><td colspan="4" class="muted">Nothing matches.</td></tr>';
}
echo '</table></div>';
wl_page_end();
