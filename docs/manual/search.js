/* Bookr manual search: suggestions under the search box as you type, and the
 * results page (search.html?q=...). Plain ES3 with DOM level 0 events, so it
 * runs in Internet Explorer 8 as well as newer browsers, and from a folder on
 * disk as well as a web site. The index is BOOKR_SEARCH, from search-index.js:
 * one entry per section, [page, section, link, text]. */
(function () {
  var data = window.BOOKR_SEARCH;
  var box = document.getElementById('q');
  if (!data || !box) return;

  var MAX_SUGGEST = 8;

  function trim(s) { return s.replace(/^\s+|\s+$/g, ''); }
  function esc(s) {
    return s.replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;').replace(/"/g, '&quot;');
  }
  function words(q) {
    var w = trim(q.toLowerCase()).split(/\s+/), out = [], i;
    for (i = 0; i < w.length; i++) if (w[i] !== '') out.push(w[i]);
    return out;
  }
  // true when the word starts a word in s (s already lower case)
  function startsWord(s, w) {
    var at = s.indexOf(w);
    while (at !== -1) {
      if (at === 0 || /[^a-z0-9]/.test(s.charAt(at - 1))) return true;
      at = s.indexOf(w, at + 1);
    }
    return false;
  }

  // Lower-cased copies, made once.
  var low = [], i;
  for (i = 0; i < data.length; i++) {
    low.push({ page: data[i][0].toLowerCase(), head: data[i][1].toLowerCase(), text: data[i][3].toLowerCase() });
  }

  // Score each entry against the words: every word must be found somewhere.
  // Headings count most, then page titles, then the text.
  function search(q) {
    var w = words(q), hits = [], e, s, j, k, ok, n;
    if (!w.length) return hits;
    for (j = 0; j < data.length; j++) {
      e = low[j]; s = 0; ok = true;
      for (k = 0; k < w.length; k++) {
        if (startsWord(e.head, w[k])) s += 30;
        else if (e.head.indexOf(w[k]) !== -1) s += 15;
        else if (startsWord(e.page, w[k])) s += 12;
        else if (e.page.indexOf(w[k]) !== -1) s += 6;
        else if (e.text.indexOf(w[k]) !== -1) {
          n = e.text.split(w[k]).length - 1;
          s += 2 + (n > 5 ? 5 : n);
        } else { ok = false; break; }
      }
      if (ok) {
        if (e.head === '' ) s -= 1;          // a page's opening ranks just below its sections
        hits.push({ i: j, score: s });
      }
    }
    hits.sort(function (a, b) { return b.score - a.score || a.i - b.i; });
    return hits;
  }

  function label(j) {
    return data[j][1] !== '' ? data[j][1] : data[j][0];
  }
  function where(j) {
    return data[j][1] !== '' ? data[j][0] : 'Chapter';
  }
  function mark(text, w) {
    // bold each word in already-escaped text
    var k, re;
    for (k = 0; k < w.length; k++) {
      re = new RegExp('(' + w[k].replace(/[\\^$.*+?()[\]{}|]/g, '\\$&') + ')', 'gi');
      text = text.replace(re, '\u0001$1\u0002');
    }
    return text.replace(/\u0001/g, '<b>').replace(/\u0002/g, '</b>');
  }
  function snippet(j, w) {
    var t = data[j][3], lt = low[j].text, at = -1, k, p, from, to, s;
    for (k = 0; k < w.length; k++) {
      p = lt.indexOf(w[k]);
      if (p !== -1 && (at === -1 || p < at)) at = p;
    }
    if (at === -1) at = 0;
    from = at > 60 ? at - 60 : 0;
    to = from + 220 > t.length ? t.length : from + 220;
    s = t.substring(from, to);
    if (from > 0) s = '\u2026' + s.replace(/^\S*\s/, '');
    if (to < t.length) s = s.replace(/\s\S*$/, '') + '\u2026';
    return mark(esc(s), w);
  }

  // ---- suggestions under the box ----
  var list = document.createElement('ul');
  list.className = 'suggest';
  list.style.display = 'none';
  box.parentNode.appendChild(list);
  var shown = [], sel = -1;

  function hide() { list.style.display = 'none'; sel = -1; }
  function highlight(n) {
    var items = list.getElementsByTagName('li'), k;
    for (k = 0; k < items.length; k++) items[k].className = k === n ? 'on' : '';
    sel = n;
  }
  function go(j) { window.location.href = data[j][2]; }

  function update() {
    var q = box.value, hits, html = '', k, w;
    if (box.className === 'empty') q = '';
    w = words(q);
    if (!w.length || w.join('').length < 2) { hide(); return; }
    hits = search(q);
    shown = [];
    for (k = 0; k < hits.length && k < MAX_SUGGEST; k++) {
      shown.push(hits[k].i);
      html += '<li><a href="' + esc(data[hits[k].i][2]) + '">' + mark(esc(label(hits[k].i)), w)
            + '<small>' + esc(where(hits[k].i)) + '</small></a></li>';
    }
    if (!shown.length) html = '<li class="none">Nothing found</li>';
    else if (hits.length > shown.length)
      html += '<li class="all"><a href="search.html?q=' + encodeURIComponent(trim(q)) + '">All '
            + hits.length + ' results</a></li>';
    // IE8 can't set a ul's innerHTML directly in all cases; rebuild through a div
    var div = document.createElement('div');
    div.innerHTML = '<ul>' + html + '</ul>';
    while (list.firstChild) list.removeChild(list.firstChild);
    var src = div.firstChild;
    while (src.firstChild) list.appendChild(src.firstChild);
    list.style.display = 'block';
    sel = -1;
  }

  box.onkeydown = function (e) {
    e = e || window.event;
    var key = e.keyCode, n = list.getElementsByTagName('li').length;
    if (list.style.display === 'none') return true;
    if (key === 40) { highlight(sel + 1 < n ? sel + 1 : 0); return false; }          // down
    if (key === 38) { highlight(sel > 0 ? sel - 1 : n - 1); return false; }           // up
    if (key === 27) { hide(); return false; }                                         // Esc
    if (key === 13 && sel !== -1) {                                                   // Enter on a suggestion
      var a = list.getElementsByTagName('li')[sel].getElementsByTagName('a')[0];
      if (a) { window.location.href = a.href; return false; }
    }
    return true;
  };
  box.onkeyup = function (e) {
    e = e || window.event;
    var key = e.keyCode;
    if (key === 38 || key === 40 || key === 27 || key === 13) return;
    last = box.value;
    update();
  };
  // typing, pasting and autofill: oninput in newer browsers, onpropertychange in IE8
  var last = box.value;
  function changed() { if (box.value !== last) { last = box.value; update(); } }
  box.oninput = changed;
  box.onpropertychange = function () { if (window.event && window.event.propertyName === 'value') changed(); };
  box.onfocus = function () {
    if (box.className === 'empty') { box.value = ''; box.className = ''; }
    else if (trim(box.value) !== '') update();
  };
  box.onblur = function () {
    setTimeout(hide, 200);   // let a click on a suggestion land first
    placeholder();
  };
  list.onmousedown = function () { return false; };   // keep the box focused

  // IE8 and IE9 have no placeholder: show the hint in grey ourselves
  var native = 'placeholder' in document.createElement('input');
  function placeholder() {
    if (!native && trim(box.value) === '') { box.value = box.getAttribute('placeholder'); box.className = 'empty'; }
  }
  if (box.form) box.form.onsubmit = function () {
    if (box.className === 'empty' || trim(box.value) === '') { box.focus(); return false; }
    return true;
  };

  // ---- the results page ----
  var out = document.getElementById('results');
  if (out) {
    var m = /[?&]q=([^&#]*)/.exec(window.location.search), q = '';
    if (m) {
      try { q = decodeURIComponent(m[1].replace(/\+/g, ' ')); } catch (err) { q = m[1]; }
    }
    q = trim(q);
    if (q !== '') {
      box.value = q;
      var w = words(q), hits = search(q), html, k, j;
      document.title = q + ' - Search - Bookr manual';
      if (!hits.length) {
        html = '<p>Nothing in the manual matches <b>' + esc(q) + '</b>. Try fewer or shorter words, '
             + 'or look through the chapters on the left.</p>';
      } else {
        html = '<p class="count">' + hits.length + (hits.length === 1 ? ' result' : ' results')
             + ' for <b>' + esc(q) + '</b></p><ol class="results">';
        for (k = 0; k < hits.length; k++) {
          j = hits[k].i;
          html += '<li><a href="' + esc(data[j][2]) + '">' + mark(esc(label(j)), w) + '</a>'
                + '<small>' + esc(where(j)) + '</small>'
                + '<p>' + snippet(j, w) + '</p></li>';
        }
        html += '</ol>';
      }
      out.innerHTML = html;
    }
  }
  placeholder();
})();
