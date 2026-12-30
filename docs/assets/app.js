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
          hits.push({ slug: entry.slug || '', title: entry.title, href: basePrefix + entry.href, snip: snip });
        }
      }

      if (hits.length === 0) {
        resultsEl.innerHTML = '<div class="search-item"><div class="sr-snip">No matches found.</div></div>';
      } else {
        resultsEl.innerHTML = hits.slice(0, 8).map(function (h) {
          return '<a class="search-item" data-slug="' + escapeHtml(h.slug) + '" href="' + escapeHtml(h.href) + '">' +
            '<div class="sr-title">' + escapeHtml(h.title) + '</div>' +
            '<div class="sr-snip">' + escapeHtml(h.snip) + '</div>' +
          '</a>';
        }).join('');
      }
      resultsEl.classList.add('open');
    });
  }

  function bindCopyButtons(scope) {
    var buttons = (scope || document).querySelectorAll('.copy-btn');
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
  }
  bindCopyButtons(document);

  // 2. Dark Galaxy PS3 Breathing Starfield + XMB Wave Canvas
  var canvas = document.getElementById('astra-galaxy-canvas');
  if (canvas && canvas.getContext && !document.documentElement.classList.contains('compact-mode')) {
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

  // 3. Reading Progress Bar & Right-Hand TOC Scroll Spy
  var progressBar = document.getElementById('reading-progress');
  var tocLinks = document.querySelectorAll('.toc-link');
  var tocTargets = [];
  for (var t = 0; t < tocLinks.length; t++) {
    var href = tocLinks[t].getAttribute('href') || '';
    if (href.charAt(0) === '#') {
      var targetEl = document.getElementById(href.slice(1));
      if (targetEl) tocTargets.push({ link: tocLinks[t], el: targetEl });
    }
  }

  function updateScrollState() {
    if (progressBar) {
      var docEl = document.documentElement;
      var maxScroll = Math.max(1, docEl.scrollHeight - window.innerHeight);
      var pct = Math.max(0, Math.min(100, (window.scrollY / maxScroll) * 100));
      progressBar.style.width = pct.toFixed(1) + '%';
    }
    if (tocTargets.length > 0) {
      var activeIdx = 0;
      for (var i = 0; i < tocTargets.length; i++) {
        var rect = tocTargets[i].el.getBoundingClientRect();
        if (rect.top <= 140) activeIdx = i;
      }
      for (var j = 0; j < tocTargets.length; j++) {
        tocTargets[j].link.classList.toggle('active', j === activeIdx);
      }
    }
  }
  window.addEventListener('scroll', updateScrollState, { passive: true });
  updateScrollState();

  // 4. Offline Lightweight Syntax Highlighter
  var codeBlocks = document.querySelectorAll('pre code');
  var kwRegex = /\b(using|public|private|protected|internal|sealed|static|class|struct|enum|void|return|new|var|if|else|for|foreach|while|true|false|null|cd|git|dotnet|uv|uvx|scons|python|const|auto|int|float|double|string|bool|object|uint32_t|int32_t)\b/g;
  function highlightCode(raw, lang) {
    var tokens = [];
    var out = escapeHtml(raw);
    function stash(htmlStr) {
      var id = '\x00TOK' + tokens.length + '\x00';
      tokens.push(htmlStr);
      return id;
    }
    // Comments
    if (lang === 'powershell' || lang === 'ps1' || lang === 'bash' || lang === 'sh') {
      out = out.replace(/(^|\s)(#[^\n]*)/gm, function (_, pre, cmt) {
        return pre + stash('<span class="tok-cmt">' + cmt + '</span>');
      });
    } else {
      out = out.replace(/(\/\/[^\n]*|\/\*[\s\S]*?\*\/)/g, function (m) {
        return stash('<span class="tok-cmt">' + m + '</span>');
      });
    }
    // Strings
    out = out.replace(/(&quot;[^&]*?&quot;|'[^']*?')/g, function (m) {
      return stash('<span class="tok-str">' + m + '</span>');
    });
    // C# Attributes [AstraTool(...)]
    out = out.replace(/(\[[A-Z][A-Za-z0-9_]*[^\]]*\])/g, function (m) {
      return stash('<span class="tok-attr">' + m + '</span>');
    });
    // Keywords & Numbers & PascalCase Types
    out = out.replace(kwRegex, '<span class="tok-kw">$1</span>');
    out = out.replace(/\b(\d+(?:\.\d+)?f?)\b/g, '<span class="tok-num">$1</span>');
    out = out.replace(/\b([A-Z][A-Za-z0-9_]{2,})\b/g, '<span class="tok-type">$1</span>');
    return out.replace(/\x00TOK(\d+)\x00/g, function (_, idx) {
      return tokens[Number(idx)];
    });
  }
  for (var cb = 0; cb < codeBlocks.length; cb++) {
    var codeEl = codeBlocks[cb];
    var cls = codeEl.className || '';
    var mLang = cls.match(/language-([a-z0-9_-]+)/i);
    var lang = mLang ? mLang[1].toLowerCase() : '';
    codeEl.innerHTML = highlightCode(codeEl.textContent || '', lang);
  }

  // 5. Tiered Canvas Confetti Engine
  var confettiCanvas = document.getElementById('astra-confetti-canvas');
  var confettiParticles = [];
  var confettiAnimating = false;
  var confettiCtx = confettiCanvas && confettiCanvas.getContext ? confettiCanvas.getContext('2d') : null;

  function resizeConfetti() {
    if (!confettiCanvas || !confettiCtx) return;
    var dpr = Math.min(window.devicePixelRatio || 1, 2);
    confettiCanvas.width = Math.floor(window.innerWidth * dpr);
    confettiCanvas.height = Math.floor(window.innerHeight * dpr);
    confettiCtx.setTransform(dpr, 0, 0, dpr, 0, 0);
  }
  if (confettiCanvas) {
    resizeConfetti();
    window.addEventListener('resize', resizeConfetti);
  }

  function spawnConfettiBurst(originX, originY, count, angleCenter, spread, speedMin, speedMax, palette, gravity, drag) {
    if (document.documentElement.classList.contains('compact-mode')) return;
    for (var i = 0; i < count; i++) {
      var angle = angleCenter + (Math.random() - 0.5) * spread;
      var speed = speedMin + Math.random() * (speedMax - speedMin);
      confettiParticles.push({
        x: originX,
        y: originY,
        vx: Math.cos(angle) * speed,
        vy: Math.sin(angle) * speed,
        w: 5 + Math.random() * 6,
        h: 4 + Math.random() * 7,
        rot: Math.random() * Math.PI * 2,
        vRot: (Math.random() - 0.5) * 0.25,
        color: palette[i % palette.length],
        gravity: gravity,
        drag: drag,
        alpha: 1,
        life: 0,
        maxLife: 110 + Math.random() * 80,
        star: Math.random() > 0.72
      });
    }
  }

  function stepConfetti() {
    if (!confettiCtx) return;
    var w = window.innerWidth;
    var h = window.innerHeight;
    confettiCtx.clearRect(0, 0, w, h);
    var alive = [];
    for (var i = 0; i < confettiParticles.length; i++) {
      var p = confettiParticles[i];
      p.life += 1;
      if (p.life >= p.maxLife || p.y > h + 40) continue;
      p.vx *= p.drag;
      p.vy = p.vy * p.drag + p.gravity;
      p.x += p.vx;
      p.y += p.vy;
      p.rot += p.vRot;
      var fade = p.life > p.maxLife * 0.7 ? 1 - (p.life - p.maxLife * 0.7) / (p.maxLife * 0.3) : 1;
      confettiCtx.save();
      confettiCtx.translate(p.x, p.y);
      confettiCtx.rotate(p.rot);
      confettiCtx.globalAlpha = Math.max(0, Math.min(1, fade));
      confettiCtx.fillStyle = p.color;
      if (p.star) {
        confettiCtx.beginPath();
        confettiCtx.arc(0, 0, p.w * 0.42, 0, Math.PI * 2);
        confettiCtx.fill();
      } else {
        confettiCtx.fillRect(-p.w * 0.5, -p.h * 0.5, p.w, p.h);
      }
      confettiCtx.restore();
      alive.push(p);
    }
    confettiParticles = alive;
    if (confettiParticles.length > 0) {
      requestAnimationFrame(stepConfetti);
    } else {
      confettiAnimating = false;
      confettiCtx.clearRect(0, 0, w, h);
    }
  }

  function triggerTieredConfetti(pct) {
    var reduceMotion = window.matchMedia && window.matchMedia('(prefers-reduced-motion: reduce)').matches;
    if (!confettiCtx || reduceMotion) return;
    var w = window.innerWidth;
    var h = window.innerHeight;
    var goldPalette = ['#ffe28a', '#76e4b8', '#a8cbff', '#ff9ec7', '#ffffff', '#ffd166'];
    var goodPalette = ['#76e4b8', '#a8cbff', '#c59bff', '#ffe28a'];
    var midPalette = ['#a8cbff', '#f2be6b', '#76e4b8'];
    var sadPalette = ['#6e7c96', '#9a8468'];

    if (pct === 100) {
      spawnConfettiBurst(40, h - 20, 75, -Math.PI * 0.32, 0.75, 11, 21, goldPalette, 0.32, 0.985);
      spawnConfettiBurst(w - 40, h - 20, 75, -Math.PI * 0.68, 0.75, 11, 21, goldPalette, 0.32, 0.985);
      setTimeout(function () {
        spawnConfettiBurst(w * 0.5, h * 0.35, 65, -Math.PI * 0.5, Math.PI * 1.4, 5, 14, goldPalette, 0.28, 0.985);
        if (!confettiAnimating) { confettiAnimating = true; requestAnimationFrame(stepConfetti); }
      }, 220);
    } else if (pct >= 75) {
      spawnConfettiBurst(w * 0.5, h * 0.4, 70, -Math.PI * 0.5, Math.PI * 1.2, 6, 15, goodPalette, 0.3, 0.985);
    } else if (pct >= 50) {
      spawnConfettiBurst(w * 0.5, h * 0.48, 26, -Math.PI * 0.5, Math.PI * 0.85, 4, 10, midPalette, 0.32, 0.98);
    } else {
      spawnConfettiBurst(w * 0.5, h * 0.36, 2, Math.PI * 0.5, 0.3, 0.8, 1.8, sadPalette, 0.14, 0.99);
    }
    if (!confettiAnimating && confettiParticles.length > 0) {
      confettiAnimating = true;
      requestAnimationFrame(stepConfetti);
    }
  }

  // 6. Sidebar Mastery Badges & Interactive Page Exam
  var STORAGE_KEY = 'astra_docs_exams_v1';
  function loadScores() {
    try {
      var raw = localStorage.getItem(STORAGE_KEY);
      return raw ? JSON.parse(raw) : {};
    } catch (e) {
      return {};
    }
  }
  function saveScore(slug, score, total) {
    var scores = loadScores();
    var prev = scores[slug];
    if (!prev || score >= prev.score) {
      scores[slug] = { score: score, total: total, pct: Math.round((score / total) * 100) };
      try { localStorage.setItem(STORAGE_KEY, JSON.stringify(scores)); } catch (e) {}
    }
    return scores;
  }

  function renderSidebarScores() {
    var scores = loadScores();
    var navLinks = document.querySelectorAll('.nav-link[data-slug]');
    var totalCorrect = 0;
    var totalPagesCompleted = 0;
    var totalPages = navLinks.length;
    for (var i = 0; i < navLinks.length; i++) {
      var link = navLinks[i];
      var slug = link.getAttribute('data-slug');
      var badge = link.querySelector('.nav-score');
      if (!badge) {
        badge = document.createElement('span');
        badge.className = 'nav-score';
        link.appendChild(badge);
      }
      var rec = scores[slug];
      if (rec) {
        totalPagesCompleted += 1;
        if (rec.pct === 100) totalCorrect += 1;
        badge.textContent = rec.score + '/' + rec.total + (rec.pct === 100 ? ' ★' : '');
        badge.classList.remove('perfect', 'good');
        if (rec.pct === 100) badge.classList.add('perfect');
        else if (rec.pct >= 75) badge.classList.add('good');
      } else {
        badge.textContent = '';
        badge.classList.remove('perfect', 'good');
      }
    }
    var masteryText = document.getElementById('astra-mastery-text');
    var masteryFill = document.getElementById('astra-mastery-fill');
    if (masteryText && masteryFill && totalPages > 0) {
      masteryText.textContent = totalPagesCompleted + '/' + totalPages + ' exams (' + totalCorrect + ' perfect)';
      masteryFill.style.width = Math.round((totalPagesCompleted / totalPages) * 100) + '%';
    }
  }
  renderSidebarScores();

  function initExam() {
    var examEl = document.getElementById('knowledge-exam');
    var examDataEl = document.getElementById('astra-exam-data');
    if (examEl && examDataEl) {
    var questions = [];
    try { questions = JSON.parse(examDataEl.textContent || '[]'); } catch (e) { questions = []; }
    var examSlug = examEl.getAttribute('data-slug') || 'index';
    var qContainer = examEl.querySelector('.exam-questions');
    var submitBtn = document.getElementById('exam-submit-btn');
    var retakeBtn = document.getElementById('exam-retake-btn');
    var bannerEl = document.getElementById('exam-banner');
    var bestPill = document.getElementById('exam-best-pill');
    var selected = {};
    var submitted = false;
    var letters = ['A', 'B', 'C', 'D'];

    function refreshBestPill() {
      var scores = loadScores();
      var rec = scores[examSlug];
      if (bestPill) {
        bestPill.textContent = rec ? ('Best: ' + rec.score + '/' + rec.total + ' (' + rec.pct + '%)') : 'Not completed yet';
      }
    }

    function renderExam() {
      selected = {};
      submitted = false;
      if (bannerEl) {
        bannerEl.className = 'exam-banner';
        bannerEl.innerHTML = '';
      }
      if (submitBtn) submitBtn.style.display = 'inline-block';
      if (retakeBtn) retakeBtn.style.display = 'none';
      if (!qContainer) return;

      qContainer.innerHTML = questions.map(function (q, qi) {
        var optsHtml = q.options.map(function (opt, oi) {
          return '<button type="button" class="exam-opt" data-qi="' + qi + '" data-oi="' + oi + '">' +
            '<span class="exam-opt-key">' + letters[oi] + '</span>' +
            '<span>' + escapeHtml(opt) + '</span>' +
          '</button>';
        }).join('');
        return '<div class="exam-q" data-qi="' + qi + '">' +
          '<div class="exam-q-prompt"><span class="exam-q-num">Q' + (qi + 1) + '.</span>' + escapeHtml(q.q) + '</div>' +
          '<div class="exam-options">' + optsHtml + '</div>' +
          '<div class="exam-explain" id="exam-exp-' + qi + '"></div>' +
        '</div>';
      }).join('');

      var optBtns = qContainer.querySelectorAll('.exam-opt');
      for (var i = 0; i < optBtns.length; i++) {
        optBtns[i].addEventListener('click', function (ev) {
          if (submitted) return;
          var btn = ev.currentTarget;
          var qi = Number(btn.getAttribute('data-qi'));
          var oi = Number(btn.getAttribute('data-oi'));
          selected[qi] = oi;
          var card = qContainer.querySelector('.exam-q[data-qi="' + qi + '"]');
          if (card) {
            card.classList.remove('unanswered-pulse');
            var siblings = card.querySelectorAll('.exam-opt');
            for (var s = 0; s < siblings.length; s++) {
              siblings[s].classList.toggle('selected', s === oi);
            }
          }
        });
      }
      refreshBestPill();
    }

    if (submitBtn) {
      submitBtn.addEventListener('click', function () {
        if (submitted) return;
        var missing = false;
        for (var qi = 0; qi < questions.length; qi++) {
          if (typeof selected[qi] !== 'number') {
            missing = true;
            var card = qContainer.querySelector('.exam-q[data-qi="' + qi + '"]');
            if (card) card.classList.add('unanswered-pulse');
          }
        }
        if (missing) {
          if (bannerEl) {
            bannerEl.className = 'exam-banner visible tier-mid';
            bannerEl.innerHTML = '<div class="exam-banner-score">Answer all questions first</div><div class="exam-banner-msg">Highlighted questions still need a selection.</div>';
          }
          return;
        }

        submitted = true;
        var score = 0;
        for (var i = 0; i < questions.length; i++) {
          var q = questions[i];
          var pick = selected[i];
          var isOk = pick === q.answer;
          if (isOk) score += 1;
          var cardEl = qContainer.querySelector('.exam-q[data-qi="' + i + '"]');
          if (cardEl) {
            var opts = cardEl.querySelectorAll('.exam-opt');
            for (var o = 0; o < opts.length; o++) {
              opts[o].classList.add('locked');
              opts[o].classList.remove('selected');
              if (o === q.answer) opts[o].classList.add('correct');
              else if (o === pick && !isOk) opts[o].classList.add('wrong');
            }
          }
          var expEl = document.getElementById('exam-exp-' + i);
          if (expEl) {
            expEl.textContent = (isOk ? 'Correct: ' : 'Incorrect: ') + q.explain;
            expEl.classList.add('visible', isOk ? 'is-ok' : 'is-bad');
          }
        }

        var total = questions.length;
        var pct = Math.round((score / total) * 100);
        saveScore(examSlug, score, total);
        renderSidebarScores();
        refreshBestPill();

        var tierCls = 'tier-low';
        var tierMsg = 'Review the page above and hit Retake Exam!';
        if (pct === 100) {
          tierCls = 'tier-perfect';
          tierMsg = 'Perfect score! Full mastery unlocked.';
        } else if (pct >= 75) {
          tierCls = 'tier-good';
          tierMsg = 'Great job! Solid grasp of this module.';
        } else if (pct >= 50) {
          tierCls = 'tier-mid';
          tierMsg = 'Not bad — skim the sections you missed and try for 100%!';
        }

        if (bannerEl) {
          bannerEl.className = 'exam-banner visible ' + tierCls;
          bannerEl.innerHTML = '<div class="exam-banner-score">Score: ' + score + ' / ' + total + ' (' + pct + '%)</div>' +
            '<div class="exam-banner-msg">' + escapeHtml(tierMsg) + '</div>';
        }
        if (submitBtn) submitBtn.style.display = 'none';
        if (retakeBtn) retakeBtn.style.display = 'inline-block';
        triggerTieredConfetti(pct);
      });
    }

    if (retakeBtn) {
      retakeBtn.addEventListener('click', renderExam);
    }
    renderExam();
    }
  }
  initExam();

  // Permanent dark liquid-glass highlighter on the left sidebar
  var sidebarNav = document.querySelector('.sidebar nav');
  var navHighlighter = null;
  function positionHighlighter(targetEl, instant) {
    if (!sidebarNav || !navHighlighter || !targetEl) return;
    var y = targetEl.offsetTop;
    var h = targetEl.offsetHeight;
    if (instant) {
      var prevTrans = navHighlighter.style.transition;
      navHighlighter.style.transition = 'none';
      navHighlighter.style.height = h + 'px';
      navHighlighter.style.transform = 'translate3d(0, ' + y + 'px, 0)';
      void navHighlighter.offsetHeight;
      navHighlighter.style.transition = prevTrans;
    } else {
      navHighlighter.style.height = h + 'px';
      navHighlighter.style.transform = 'translate3d(0, ' + y + 'px, 0)';
    }
  }
  if (sidebarNav) {
    navHighlighter = document.createElement('div');
    navHighlighter.id = 'astra-nav-highlighter';
    navHighlighter.className = 'nav-liquid-highlighter';
    navHighlighter.setAttribute('aria-hidden', 'true');
    navHighlighter.innerHTML = '<span class="nav-liquid-sheen"></span>';
    sidebarNav.insertBefore(navHighlighter, sidebarNav.firstChild);

    var initialActive = sidebarNav.querySelector('.nav-link.active') || sidebarNav.querySelector('.nav-link');
    if (initialActive) {
      positionHighlighter(initialActive, true);
    }

    sidebarNav.addEventListener('mouseover', function (ev) {
      var link = ev.target && ev.target.closest ? ev.target.closest('.nav-link') : null;
      if (link) positionHighlighter(link, false);
    });
    sidebarNav.addEventListener('focusin', function (ev) {
      var link = ev.target && ev.target.closest ? ev.target.closest('.nav-link') : null;
      if (link) positionHighlighter(link, false);
    });
    sidebarNav.addEventListener('mouseleave', function () {
      var active = sidebarNav.querySelector('.nav-link.active') || sidebarNav.querySelector('.nav-link');
      if (active) positionHighlighter(active, false);
    });
    window.addEventListener('resize', function () {
      var active = sidebarNav.querySelector('.nav-link.active') || sidebarNav.querySelector('.nav-link');
      if (active) positionHighlighter(active, true);
    });
  }

  // Unified SPA tab router with rightward fade-out / left-to-center fade-in and preserved vertical scroll
  var navSeq = 0;
  function applyPageContent(slug, pushHash, mainEl, shellEl, page) {
    mainEl.innerHTML = page.main_html;
    var oldToc = shellEl.querySelector('.toc-rail');
    if (oldToc) oldToc.remove();
    if (page.toc_html) {
      shellEl.insertAdjacentHTML('beforeend', page.toc_html);
    }

    document.title = page.title + ' — Ad Astra Engine Docs';
    var navLinks = document.querySelectorAll('.nav-link[data-slug]');
    for (var i = 0; i < navLinks.length; i++) {
      navLinks[i].classList.toggle('active', navLinks[i].getAttribute('data-slug') === slug);
    }
    if (sidebarNav) {
      var active = sidebarNav.querySelector('.nav-link.active');
      if (active) positionHighlighter(active, false);
    }
    var txtLink = document.querySelector('.sidebar-footer a.pill-link');
    if (txtLink && page.txt_name) {
      txtLink.setAttribute('href', basePrefix + 'txt/' + page.txt_name);
      txtLink.textContent = 'Plain Text: ' + page.txt_name;
    }

    if (resultsEl) {
      resultsEl.innerHTML = '';
      resultsEl.classList.remove('open');
    }
    if (pushHash && window.location.hash !== '#' + slug) {
      window.location.hash = '#' + slug;
    }
    bindCopyButtons(mainEl);
    bindApiReference(mainEl);
    initExam();
  }

  function navigateToSlug(slug, pushHash, immediate) {
    if (!window.ASTRA_PAGES || !window.ASTRA_PAGES[slug]) return false;
    var page = window.ASTRA_PAGES[slug];
    var mainEl = document.querySelector('.main-shell > main.main');
    var shellEl = document.querySelector('.main-shell');
    if (!mainEl || !shellEl) return false;

    var seq = ++navSeq;
    if (immediate) {
      mainEl.classList.remove('is-leaving-right', 'is-entering-left');
      applyPageContent(slug, pushHash, mainEl, shellEl, page);
      return true;
    }

    mainEl.classList.remove('is-entering-left');
    mainEl.classList.add('is-leaving-right');
    setTimeout(function () {
      if (seq !== navSeq) return;
      mainEl.classList.remove('is-leaving-right');
      mainEl.classList.add('is-entering-left');
      applyPageContent(slug, pushHash, mainEl, shellEl, page);
      void mainEl.offsetWidth;
      mainEl.classList.remove('is-entering-left');
    }, 185);
    return true;
  }

  function bindApiReference(scope) {
    var root = scope || document;
    var filterInput = root.querySelector('.api-filter-input');
    var pills = root.querySelectorAll('.api-pill');
    var activeKind = 'all';

    function applyFilter() {
      var q = filterInput ? (filterInput.value || '').trim().toLowerCase() : '';
      var groups = root.querySelectorAll('.api-group');
      for (var g = 0; g < groups.length; g++) {
        var grp = groups[g];
        var rows = grp.querySelectorAll('.api-row');
        var visible = 0;
        for (var r = 0; r < rows.length; r++) {
          var row = rows[r];
          var rk = row.getAttribute('data-kind') || '';
          var hay = row.getAttribute('data-search') || '';
          var okKind = activeKind === 'all' || rk === activeKind;
          var okText = !q || hay.indexOf(q) >= 0;
          var show = okKind && okText;
          row.style.display = show ? '' : 'none';
          if (show) visible += 1;
        }
        grp.style.display = visible > 0 ? '' : 'none';
        if ((q || activeKind !== 'all') && visible > 0) grp.open = true;
      }
      var mcpNote = root.querySelector('.mcp-empty-note');
      if (mcpNote) {
        mcpNote.style.display = (activeKind === 'all' || activeKind === 'mcp') ? '' : 'none';
      }
    }

    if (filterInput) {
      filterInput.addEventListener('input', applyFilter);
    }
    for (var p = 0; p < pills.length; p++) {
      pills[p].addEventListener('click', function (ev) {
        var btn = ev.currentTarget;
        activeKind = btn.getAttribute('data-kind') || 'all';
        for (var j = 0; j < pills.length; j++) pills[j].classList.remove('active');
        btn.classList.add('active');
        applyFilter();
      });
    }

    var copyBtns = root.querySelectorAll('.api-copy-btn');
    for (var c = 0; c < copyBtns.length; c++) {
      copyBtns[c].addEventListener('click', function (ev) {
        var btn = ev.currentTarget;
        var payload = btn.getAttribute('data-copy') || '';
        if (navigator.clipboard && navigator.clipboard.writeText) {
          navigator.clipboard.writeText(payload).then(function () {
            btn.textContent = 'Copied';
            setTimeout(function () { btn.textContent = 'Copy'; }, 1100);
          });
        }
      });
    }

    var printBtn = root.querySelector('.print-btn');
    if (printBtn) {
      printBtn.addEventListener('click', function () {
        var groups = document.querySelectorAll('.api-group');
        for (var i = 0; i < groups.length; i++) groups[i].open = true;
        window.print();
      });
    }
  }
  bindApiReference(document);

  // Unified Zoom & Wide Reading Mode (persisted in localStorage across all tabs)
  var zoomValEl = document.getElementById('astra-zoom-val');
  var zoomOutBtn = document.getElementById('astra-zoom-out');
  var zoomInBtn = document.getElementById('astra-zoom-in');
  var wideBtn = document.getElementById('astra-wide-btn');
  var currentZoom = 100;
  try {
    var savedZ = Number(localStorage.getItem('astra_docs_zoom') || '100');
    if (savedZ >= 80 && savedZ <= 140) currentZoom = savedZ;
    if (localStorage.getItem('astra_docs_wide') === '1') {
      document.body.classList.add('wide-mode');
      if (wideBtn) wideBtn.classList.add('active');
    }
  } catch (e) {}

  function applyZoom(z) {
    currentZoom = Math.max(80, Math.min(140, z));
    document.documentElement.style.zoom = (currentZoom / 100).toFixed(2);
    if (zoomValEl) zoomValEl.textContent = currentZoom + '%';
    try { localStorage.setItem('astra_docs_zoom', String(currentZoom)); } catch (e) {}
  }
  applyZoom(currentZoom);

  if (zoomOutBtn) zoomOutBtn.addEventListener('click', function () { applyZoom(currentZoom - 10); });
  if (zoomInBtn) zoomInBtn.addEventListener('click', function () { applyZoom(currentZoom + 10); });
  if (wideBtn) {
    wideBtn.addEventListener('click', function () {
      var on = document.body.classList.toggle('wide-mode');
      wideBtn.classList.toggle('active', on);
      try { localStorage.setItem('astra_docs_wide', on ? '1' : '0'); } catch (e) {}
    });
  }

  // Global Ctrl+K Command Palette
  var cmdkModal = document.createElement('div');
  cmdkModal.id = 'astra-cmdk-modal';
  cmdkModal.innerHTML =
    '<div class="cmdk-card">' +
    '  <input id="astra-cmdk-input" class="cmdk-input" type="search" placeholder="Jump to any page, ClassDB method, C ABI, C# SDK, or MCP command..." autocomplete="off" />' +
    '  <div id="astra-cmdk-list" class="cmdk-list"></div>' +
    '  <div class="cmdk-hint">[Up/Down] Navigate &bull; [Enter] Jump &bull; [Esc] Close</div>' +
    '</div>';
  document.body.appendChild(cmdkModal);

  var cmdkInput = document.getElementById('astra-cmdk-input');
  var cmdkList = document.getElementById('astra-cmdk-list');
  var cmdkTrigger = document.getElementById('astra-cmdk-btn');
  var cmdkHits = [];
  var cmdkSel = 0;

  function openCmdk() {
    cmdkModal.classList.add('open');
    if (cmdkInput) { cmdkInput.value = ''; cmdkInput.focus(); }
    renderCmdk('');
  }
  function closeCmdk() { cmdkModal.classList.remove('open'); }

  function renderCmdk(q) {
    if (!cmdkList || !Array.isArray(window.ASTRA_API_INDEX)) return;
    var ql = (q || '').trim().toLowerCase();
    cmdkHits = [];
    for (var i = 0; i < window.ASTRA_API_INDEX.length; i++) {
      var it = window.ASTRA_API_INDEX[i];
      var hay = (it.name + ' ' + it.sig + ' ' + it.group + ' ' + it.desc).toLowerCase();
      if (!ql || hay.indexOf(ql) >= 0) {
        cmdkHits.push(it);
        if (cmdkHits.length >= 24) break;
      }
    }
    cmdkSel = 0;
    cmdkList.innerHTML = cmdkHits.length === 0
      ? '<div class="cmdk-empty">No matching pages, methods, or MCP commands.</div>'
      : cmdkHits.map(function (h, idx) {
          return '<button type="button" class="cmdk-item' + (idx === 0 ? ' selected' : '') + '" data-idx="' + idx + '">' +
            '<span class="api-kind kind-' + escapeHtml(h.kind) + '">' + escapeHtml(h.kind.toUpperCase()) + '</span>' +
            '<span class="cmdk-sig">' + escapeHtml(h.sig) + '</span>' +
            '<span class="cmdk-slug">' + escapeHtml(h.slug) + '</span>' +
          '</button>';
        }).join('');
  }

  function jumpCmdk(idx) {
    var h = cmdkHits[idx];
    if (!h) return;
    closeCmdk();
    navigateToSlug(h.slug, true);
    if (h.kind !== 'page') {
      setTimeout(function () {
        var groupSlug = String(h.group || '').toLowerCase().replace(/[^a-z0-9]+/g, '-').replace(/^-+|-+$/g, '');
        var baseId = 'api-' + h.slug + (groupSlug ? '-' + groupSlug : '') + '-' + h.name;
        var target = document.getElementById(baseId);
        for (var suffix = 2; !target && suffix <= 10; suffix++) {
          target = document.getElementById(baseId + '-' + suffix);
        }
        if (target) {
          var det = target.closest('details');
          if (det) det.open = true;
          target.scrollIntoView({ behavior: 'smooth', block: 'center' });
          target.classList.add('api-highlight');
          setTimeout(function () { target.classList.remove('api-highlight'); }, 1600);
        }
      }, 40);
    }
  }

  if (cmdkTrigger) cmdkTrigger.addEventListener('click', openCmdk);
  cmdkModal.addEventListener('click', function (ev) { if (ev.target === cmdkModal) closeCmdk(); });
  if (cmdkInput) {
    cmdkInput.addEventListener('input', function () { renderCmdk(cmdkInput.value); });
    cmdkInput.addEventListener('keydown', function (ev) {
      if (ev.key === 'Escape') { closeCmdk(); return; }
      if (ev.key === 'ArrowDown' && cmdkHits.length > 0) {
        ev.preventDefault();
        cmdkSel = (cmdkSel + 1) % cmdkHits.length;
      } else if (ev.key === 'ArrowUp' && cmdkHits.length > 0) {
        ev.preventDefault();
        cmdkSel = (cmdkSel - 1 + cmdkHits.length) % cmdkHits.length;
      } else if (ev.key === 'Enter' && cmdkHits.length > 0) {
        ev.preventDefault();
        jumpCmdk(cmdkSel);
        return;
      } else { return; }
      var items = cmdkList.querySelectorAll('.cmdk-item');
      for (var i = 0; i < items.length; i++) items[i].classList.toggle('selected', i === cmdkSel);
    });
  }
  if (cmdkList) {
    cmdkList.addEventListener('click', function (ev) {
      var btn = ev.target && ev.target.closest ? ev.target.closest('.cmdk-item') : null;
      if (btn) jumpCmdk(Number(btn.getAttribute('data-idx')));
    });
  }
  document.addEventListener('keydown', function (ev) {
    if ((ev.ctrlKey || ev.metaKey) && ev.key.toLowerCase() === 'k') {
      ev.preventDefault();
      if (cmdkModal.classList.contains('open')) closeCmdk();
      else openCmdk();
    }
  });

  document.addEventListener('click', function (ev) {
    var link = ev.target && ev.target.closest ? ev.target.closest('.nav-link[data-slug], .pager a[data-slug], .search-item[data-slug]') : null;
    if (!link) return;
    var slug = link.getAttribute('data-slug');
    if (!slug || !window.ASTRA_PAGES || !window.ASTRA_PAGES[slug]) return;
    ev.preventDefault();
    navigateToSlug(slug, true);
  });

  window.addEventListener('hashchange', function () {
    var h = (window.location.hash || '').replace(/^#/, '');
    if (h && window.ASTRA_PAGES && window.ASTRA_PAGES[h]) {
      navigateToSlug(h, false);
    }
  });

  var initialHash = (window.location.hash || '').replace(/^#/, '');
  if (initialHash && window.ASTRA_PAGES && window.ASTRA_PAGES[initialHash]) {
    navigateToSlug(initialHash, false, true);
  }

  function escapeHtml(s) {
    return String(s)
      .replace(/&/g, '&amp;')
      .replace(/</g, '&lt;')
      .replace(/>/g, '&gt;')
      .replace(/"/g, '&quot;');
  }
})();
