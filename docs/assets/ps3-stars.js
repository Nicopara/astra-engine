(function () {
  'use strict';

  function init() {
    if (document.getElementById('ps3-stars')) {
      return;
    }

    var canvas = document.createElement('canvas');
    canvas.id = 'ps3-stars';
    canvas.setAttribute('aria-hidden', 'true');
    canvas.style.cssText = 'position:fixed;inset:0;width:100vw;height:100vh;z-index:0;pointer-events:none;';
    document.body.appendChild(canvas);

    var ctx = canvas.getContext('2d');
    if (!ctx) {
      return;
    }

    var w = window.innerWidth || 1280;
    var h = window.innerHeight || 720;

    var GLITTER_TINTS = [
      'rgba(245,249,255,1)',
      'rgba(219,231,255,1)',
      'rgba(255,247,235,1)'
    ];
    var BOKEH_TINTS = [
      'rgba(219,231,255,1)',
      'rgba(245,249,255,1)',
      'rgba(255,247,235,1)'
    ];
    var INTENSITY = 0.5;
    var TWO_PI = Math.PI * 2;

    function clamp(v, lo, hi) {
      return v < lo ? lo : (v > hi ? hi : v);
    }

    var areaScale = clamp((w * h) / (1440 * 900), 0.5, 1.4);
    var glitterCount = clamp(Math.round(150 * areaScale), 140, 200);
    var bokehCount = clamp(Math.round(24 * areaScale), 20, 30);

    var glitters = [];
    var i;
    for (i = 0; i < glitterCount; i++) {
      var gx = Math.random() * w;
      var gy = Math.random() * h;
      var gvx = 7 + Math.random() * 9;
      glitters.push({
        x: gx,
        y: gy,
        vx: gvx,
        vy: -gvx * 0.72,
        r: 0.55 + Math.random() * 1.15,
        twSpeed: 0.65 + Math.random() * 1.1,
        twPhase: Math.random() * TWO_PI,
        flashSpeed: 0.28 + Math.random() * 0.3,
        flashPhase: Math.random() * TWO_PI,
        canFlash: Math.random() < 0.32,
        color: GLITTER_TINTS[(Math.random() * GLITTER_TINTS.length) | 0]
      });
    }

    var bokehs = [];
    for (i = 0; i < bokehCount; i++) {
      var bx = Math.random() * w;
      var by = Math.random() * h;
      var bvx = 10 + Math.random() * 12;
      bokehs.push({
        x: bx,
        y: by,
        vx: bvx,
        vy: -bvx * 0.68,
        r: 10 + Math.random() * 18,
        pulseSpeed: 0.25 + Math.random() * 0.4,
        pulsePhase: Math.random() * TWO_PI,
        color: BOKEH_TINTS[(Math.random() * BOKEH_TINTS.length) | 0]
      });
    }

    var margin = 40;
    var spanX = w + margin * 2;
    var spanY = h + margin * 2;

    function resize() {
      var dpr = Math.min(window.devicePixelRatio || 1, 2);
      w = window.innerWidth || 1280;
      h = window.innerHeight || 720;
      spanX = w + margin * 2;
      spanY = h + margin * 2;
      canvas.width = Math.max(1, Math.round(w * dpr));
      canvas.height = Math.max(1, Math.round(h * dpr));
      ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
    }

    function wrap(p) {
      if (p.x > w + margin) {
        p.x -= spanX;
      }
      if (p.y < -margin) {
        p.y += spanY;
      }
      if (p.x < -margin) {
        p.x += spanX;
      }
      if (p.y > h + margin) {
        p.y -= spanY;
      }
    }

    function draw(dt) {
      ctx.clearRect(0, 0, w, h);
      ctx.globalCompositeOperation = 'lighter';

      var i, p, base, flash, alpha, r, env, glintAlpha, gx, gy, glen, gw;

      for (i = 0; i < bokehs.length; i++) {
        p = bokehs[i];
        if (dt > 0) {
          p.x += p.vx * dt;
          p.y += p.vy * dt;
          p.pulsePhase += p.pulseSpeed * dt;
          wrap(p);
        }
        var pulse = 0.55 + 0.45 * Math.sin(p.pulsePhase);
        ctx.fillStyle = p.color;
        ctx.globalAlpha = clamp(pulse * 0.16 * INTENSITY, 0, 1);
        ctx.beginPath();
        ctx.arc(p.x, p.y, p.r, 0, TWO_PI);
        ctx.fill();
        ctx.globalAlpha = clamp(pulse * 0.13 * INTENSITY, 0, 1);
        ctx.strokeStyle = p.color;
        ctx.lineWidth = Math.max(1, p.r * 0.22);
        ctx.beginPath();
        ctx.arc(p.x, p.y, p.r * 0.84, 0, TWO_PI);
        ctx.stroke();
      }

      for (i = 0; i < glitters.length; i++) {
        p = glitters[i];
        if (dt > 0) {
          p.x += p.vx * dt;
          p.y += p.vy * dt;
          p.twPhase += p.twSpeed * dt;
          p.flashPhase += p.flashSpeed * dt;
          if (p.twPhase > TWO_PI) {
            p.twPhase -= TWO_PI;
          }
          if (p.flashPhase > TWO_PI) {
            p.flashPhase -= TWO_PI;
          }
          wrap(p);
        }

        var c = 0.5 - 0.5 * Math.cos(p.twPhase);
        base = 0.18 + 0.82 * Math.pow(c, 2.4);

        flash = 0;
        if (p.canFlash) {
          var s = Math.sin(p.flashPhase);
          if (s > 0) {
            flash = Math.pow(s, 18);
          }
        }

        r = p.r * (1 + flash * 0.65);
        ctx.fillStyle = p.color;

        alpha = base * (1 + flash * 1.4) * INTENSITY;
        ctx.globalAlpha = clamp(alpha, 0, 1);
        ctx.beginPath();
        ctx.arc(p.x, p.y, r, 0, TWO_PI);
        ctx.fill();

        if (flash > 0.01) {
          ctx.globalAlpha = clamp(flash * 0.36 * INTENSITY, 0, 1);
          ctx.beginPath();
          ctx.arc(p.x, p.y, p.r * 3.2, 0, TWO_PI);
          ctx.fill();
        }

        env = clamp((base > 0.65 ? (base - 0.65) * 0.35 : 0) + flash * 2.2, 0, 2.5);
        if (env > 0.03) {
          glintAlpha = clamp(env * 0.45 * INTENSITY, 0, 1);
          glen = p.r * (3.5 + env * 3.5);
          gw = Math.max(0.6, p.r * 0.45);
          ctx.globalAlpha = glintAlpha;
          gx = p.x - glen;
          gy = p.y - gw * 0.5;
          ctx.fillRect(gx, gy, glen * 2, gw);
          gx = p.x - gw * 0.5;
          gy = p.y - glen;
          ctx.fillRect(gx, gy, gw, glen * 2);
        }
      }

      ctx.globalAlpha = 1;
      ctx.globalCompositeOperation = 'source-over';
    }

    resize();
    draw(0);

    var reducedQuery = window.matchMedia ? window.matchMedia('(prefers-reduced-motion: reduce)') : null;
    var rafId = 0;
    var lastTs = 0;
    var running = false;

    function frame(ts) {
      if (!running) {
        return;
      }
      var dt = 0;
      if (lastTs) {
        dt = (ts - lastTs) / 1000;
        if (dt > 0.05) {
          dt = 0.05;
        }
      }
      lastTs = ts;
      draw(dt);
      rafId = window.requestAnimationFrame(frame);
    }

    function start() {
      if (running || document.hidden) {
        return;
      }
      if (reducedQuery && reducedQuery.matches) {
        return;
      }
      running = true;
      lastTs = 0;
      rafId = window.requestAnimationFrame(frame);
    }

    function stop() {
      running = false;
      if (rafId) {
        window.cancelAnimationFrame(rafId);
        rafId = 0;
      }
    }

    document.addEventListener('visibilitychange', function () {
      if (document.hidden) {
        stop();
      } else {
        start();
      }
    });

    if (reducedQuery) {
      var onReducedChange = function () {
        if (reducedQuery.matches) {
          stop();
          draw(0);
        } else {
          start();
        }
      };
      if (reducedQuery.addEventListener) {
        reducedQuery.addEventListener('change', onReducedChange);
      } else if (reducedQuery.addListener) {
        reducedQuery.addListener(onReducedChange);
      }
    }

    window.addEventListener('resize', function () {
      resize();
      if (!running) {
        draw(0);
      }
    });

    start();
  }

  if (document.readyState === 'loading') {
    document.addEventListener('DOMContentLoaded', init);
  } else {
    init();
  }
})();
