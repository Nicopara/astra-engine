(function () {
  var input = document.getElementById('astra-search-input');
  var resultsEl = document.getElementById('astra-search-results');
  var basePrefix = document.body.getAttribute('data-base') || '';

  if (input && resultsEl && Array.isArray(window.ASTRA_SEARCH_INDEX)) {
    input.addEventListener('input', function () {
      var q = (input.value || '').trim().toLowerCase();
      if (!q) {
        resultsEl.innerHTML = '';
        resultsEl.classList.remove('open');
        return;
      }

      var hits = [];
      for (var i = 0; i < window.ASTRA_SEARCH_INDEX.length; i++) {
        var entry = window.ASTRA_SEARCH_INDEX[i];
        var hay = (entry.title + ' ' + entry.summary + ' ' + entry.text).toLowerCase();
        var idx = hay.indexOf(q);
        if (idx >= 0) {
          var tIdx = entry.text.toLowerCase().indexOf(q);
          var snip = entry.summary;
          if (tIdx >= 0) {
            var start = Math.max(0, tIdx - 35);
            var end = Math.min(entry.text.length, tIdx + 85);
            snip = (start > 0 ? '...' : '') + entry.text.slice(start, end) + (end < entry.text.length ? '...' : '');
          }
          hits.push({ title: entry.title, href: basePrefix + entry.href, snip: snip });
        }
      }

      if (hits.length === 0) {
        resultsEl.innerHTML = '<div class="search-item"><div class="sr-snip">No matches found.</div></div>';
      } else {
        resultsEl.innerHTML = hits.slice(0, 8).map(function (h) {
          return '<a class="search-item" href="' + escapeHtml(h.href) + '">' +
            '<div class="sr-title">' + escapeHtml(h.title) + '</div>' +
            '<div class="sr-snip">' + escapeHtml(h.snip) + '</div>' +
          '</a>';
        }).join('');
      }
      resultsEl.classList.add('open');
    });
  }

  var buttons = document.querySelectorAll('.copy-btn');
  for (var b = 0; b < buttons.length; b++) {
    buttons[b].addEventListener('click', function (ev) {
      var btn = ev.currentTarget;
      var pre = btn.parentElement.querySelector('pre');
      if (!pre) return;
      var text = pre.innerText;
      if (navigator.clipboard && navigator.clipboard.writeText) {
        navigator.clipboard.writeText(text).then(function () {
          btn.textContent = 'Copied';
          setTimeout(function () { btn.textContent = 'Copy'; }, 1200);
        });
      }
    });
  }

  function escapeHtml(s) {
    return String(s)
      .replace(/&/g, '&amp;')
      .replace(/</g, '&lt;')
      .replace(/>/g, '&gt;')
      .replace(/"/g, '&quot;');
  }
})();
