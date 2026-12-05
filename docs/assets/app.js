(function () {
  // 1. Offline Search & Copy Buttons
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

  // 2. Dark Galaxy PS3 Breathing Starfield + XMB Wave Canvas
  var canvas = document.getElementById('astra-galaxy-canvas');
  if (canvas && canvas.getContext) {
    var ctx = canvas.getContext('2d');
    var reduceMotion = window.matchMedia && window.matchMedia('(prefers-reduced-motion: reduce)').matches;
    var w = 0, h = 0, dpr = 1;

    // Seed deterministic PS3 glitter stars + soft bokeh orbs
    var seed = 1337;
    function rand() {
      seed = (seed * 1664525 + 1013904223) >>> 0;
      return seed / 4294967296;
    }

    var stars = [];
    for (var s = 0; s < 140; s++) {
      var warm = rand() > 0.62;
      stars.push({
        x: rand(),
        y: rand(),
        vx: 0.004 + rand() * 0.011,
        vy: -(0.003 + rand() * 0.007),
        r: 0.75 + rand() * 1.65,
        speed: 0.55 + rand() * 1.15,
        phase: rand() * Math.PI * 2,
        canFlash: rand() > 0.68,
        flashSpeed: 0.25 + rand() * 0.35,
        color: warm ? '255, 247, 232' : '226, 238, 255'
      });
    }

    var bokehs = [];
    for (var k = 0; k < 22; k++) {
      bokehs.push({
        x: rand(),
        y: rand(),
        vx: 0.002 + rand() * 0.005,
        vy: -(0.0015 + rand() * 0.0035),
        r: 18 + rand() * 44,
        speed: 0.25 + rand() * 0.4,
        phase: rand() * Math.PI * 2,
        color: k % 2 === 0 ? '190, 215, 255' : '155, 185, 255'
      });
    }

    function resize() {
      dpr = Math.min(window.devicePixelRatio || 1, 2);
      w = window.innerWidth;
      h = window.innerHeight;
      canvas.width = Math.floor(w * dpr);
      canvas.height = Math.floor(h * dpr);
      ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
    }

    function drawWave(t, yBase, amp, freq, phaseShift, alpha) {
      ctx.beginPath();
      for (var x = 0; x <= w; x += 28) {
        var nx = x / Math.max(w, 1);
        var y = yBase
          + Math.sin(nx * freq + t * 0.22 + phaseShift) * amp
          + Math.cos(nx * (freq * 0.55) - t * 0.14 + phaseShift) * (amp * 0.45);
        if (x === 0) ctx.moveTo(x, y);
        else ctx.lineTo(x, y);
      }
      ctx.strokeStyle = 'rgba(176, 206, 255, ' + alpha.toFixed(3) + ')';
      ctx.lineWidth = 1.4;
      ctx.stroke();
    }

    function render(nowMs) {
      var t = nowMs * 0.001;
      ctx.clearRect(0, 0, w, h);

      // Subtle PS3 XMB cosmic wave ribbons
      ctx.save();
      drawWave(t, h * 0.62, 34, 4.2, 0.0, 0.07);
      drawWave(t, h * 0.66, 26, 3.4, 1.8, 0.045);
      drawWave(t, h * 0.58, 42, 2.8, 3.3, 0.035);
      ctx.restore();

      ctx.globalCompositeOperation = 'lighter';

      // Soft breathing out-of-focus bokeh orbs
      for (var i = 0; i < bokehs.length; i++) {
        var b = bokehs[i];
        var bx = ((b.x + b.vx * t) % 1.12) * w - w * 0.06;
        var by = (((b.y + b.vy * t) % 1.12 + 1.12) % 1.12) * h - h * 0.06;
        var pulse = 0.52 + 0.48 * Math.sin(t * b.speed + b.phase);
        var alpha = 0.032 * pulse;
        var grad = ctx.createRadialGradient(bx, by, b.r * 0.15, bx, by, b.r);
        grad.addColorStop(0, 'rgba(' + b.color + ', ' + (alpha * 0.7).toFixed(4) + ')');
        grad.addColorStop(0.72, 'rgba(' + b.color + ', ' + alpha.toFixed(4) + ')');
        grad.addColorStop(1, 'rgba(' + b.color + ', 0)');
        ctx.fillStyle = grad;
        ctx.beginPath();
        ctx.arc(bx, by, b.r, 0, Math.PI * 2);
        ctx.fill();
      }

      // Drifting breathing glitter stars + PS3 cross-glint peaks
      for (var j = 0; j < stars.length; j++) {
        var st = stars[j];
        var sx = ((st.x + st.vx * t) % 1.04) * w - w * 0.02;
        var sy = (((st.y + st.vy * t) % 1.04 + 1.04) % 1.04) * h - h * 0.02;
        var breathe = Math.pow(0.5 - 0.5 * Math.cos(t * st.speed + st.phase), 2.4);
        var flash = st.canFlash ? Math.pow(Math.max(0, Math.sin(t * st.flashSpeed + st.phase * 2.1)), 18) : 0;
        var intensity = 0.18 + 0.82 * breathe;
        var radius = st.r * (1 + flash * 0.65);

        ctx.fillStyle = 'rgba(' + st.color + ', ' + Math.min(1, intensity * 0.85 + flash * 0.5).toFixed(3) + ')';
        ctx.beginPath();
        ctx.arc(sx, sy, radius, 0, Math.PI * 2);
        ctx.fill();

        if (flash > 0.18 || breathe > 0.92) {
          var glintLen = (4.5 + flash * 11) * st.r;
          var glintAlpha = Math.min(0.85, breathe * 0.22 + flash * 0.7);
          ctx.strokeStyle = 'rgba(' + st.color + ', ' + glintAlpha.toFixed(3) + ')';
          ctx.lineWidth = 0.85;
          ctx.beginPath();
          ctx.moveTo(sx - glintLen, sy);
          ctx.lineTo(sx + glintLen, sy);
          ctx.moveTo(sx, sy - glintLen);
          ctx.lineTo(sx, sy + glintLen);
          ctx.stroke();
        }
      }

      ctx.globalCompositeOperation = 'source-over';
      if (!reduceMotion) {
        requestAnimationFrame(render);
      }
    }

    resize();
    window.addEventListener('resize', resize);
    requestAnimationFrame(render);
  }

  function escapeHtml(s) {
    return String(s)
      .replace(/&/g, '&amp;')
      .replace(/</g, '&lt;')
      .replace(/>/g, '&gt;')
      .replace(/"/g, '&quot;');
  }
})();
