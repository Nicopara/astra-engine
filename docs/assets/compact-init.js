(function () {
  var root = document.documentElement;
  var mode = 'compact';
  var theme = 'dark';
  try {
    mode = localStorage.getItem('astra_docs_mode') || 'compact';
    theme = localStorage.getItem('astra_docs_theme') || 'dark';
  } catch (e) {}
  if (mode !== 'full') root.classList.add('compact-mode');
  root.setAttribute('data-theme', theme);

  document.addEventListener('DOMContentLoaded', function () {
    var bar = document.querySelector('.zoom-bar');
    if (!bar) return;
    var btn = document.createElement('button');
    btn.type = 'button';
    btn.className = 'theme-btn';
    btn.id = 'astra-theme-btn';
    function label() {
      var isLight = root.getAttribute('data-theme') === 'light';
      btn.textContent = isLight ? 'Dark' : 'Light';
      btn.title = 'Toggle light / dark reading theme';
    }
    label();
    btn.addEventListener('click', function () {
      var next = root.getAttribute('data-theme') === 'light' ? 'dark' : 'light';
      root.setAttribute('data-theme', next);
      try { localStorage.setItem('astra_docs_theme', next); } catch (e) {}
      label();
    });
    bar.appendChild(btn);
  });
})();
