(function () {
  var input = document.getElementById('astra-search-input');
  var results = document.getElementById('astra-search-results');
  var basePrefix = document.body.getAttribute('data-base') || '';
  if (!input || !results) return;

  function esc(s) {
    return String(s).replace(/[&<>"']/g, function (c) {
      return { '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[c];
    });
  }

  var entries = window.ASTRA_SEARCH_INDEX || [];
  var current = [];

  function render() {
    var q = (input.value || '').trim().toLowerCase();
    if (!q) {
      results.innerHTML = '';
      results.classList.remove('open');
      current = [];
      return;
    }
    var hits = [];
    for (var i = 0; i < entries.length; i++) {
      var e = entries[i];
      var text = (e.text || '').toLowerCase();
      var title = (e.title || '').toLowerCase();
      var ti = title.indexOf(q);
      var bi = text.indexOf(q);
      if (ti < 0 && bi < 0) continue;
      var score = (ti >= 0 ? 100 - ti : 0) + (bi >= 0 ? 10 : 0);
      var snip = e.summary || '';
      if (bi >= 0) {
        var start = Math.max(0, bi - 35);
        var end = Math.min((e.text || '').length, bi + 90);
        snip = (start ? '...' : '') + e.text.slice(start, end) + (end < (e.text || '').length ? '...' : '');
      }
      hits.push({ score: score, title: e.title, href: basePrefix + e.href, snip: snip });
    }
    hits.sort(function (a, b) { return b.score - a.score; });
    current = hits.slice(0, 10);
    results.innerHTML = current.length
      ? current.map(function (h) {
          return '<a class="search-item" href="' + esc(h.href) + '">' +
            '<div class="sr-title">' + esc(h.title) + '</div>' +
            '<div class="sr-snip">' + esc(h.snip) + '</div></a>';
        }).join('')
      : '<div class="search-item"><div class="sr-snip">No matches found.</div></div>';
    results.classList.add('open');
  }

  input.addEventListener('input', render);
  input.addEventListener('keydown', function (ev) {
    if (ev.key === 'Enter' && current.length) {
      location.href = current[0].href;
    } else if (ev.key === 'Escape') {
      results.classList.remove('open');
      input.blur();
    }
  });
  document.addEventListener('keydown', function (ev) {
    if ((ev.ctrlKey || ev.metaKey) && ev.key.toLowerCase() === 'k') {
      ev.preventDefault();
      input.focus();
      input.select();
    }
  });
  document.addEventListener('click', function (ev) {
    if (!ev.target.closest('.search-box')) results.classList.remove('open');
  });
})();
