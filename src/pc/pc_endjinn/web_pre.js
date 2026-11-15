// web-endjinn build only (web_endjinn.mk --pre-js): the page's query string as the host build's
// environment. ?tas plays the preloaded /tas/tas.m64 (WEB_TAS) from power-on; #nosound (or ?nosound) runs
// without sound (no AICA emulated: SM64_NO_SOUND); any ?SM64_NAME=value (or bare ?SM64_NAME, = 1)
// sets that variable, for the host A/B switches.
Module.preRun = Module.preRun || [];
Module.preRun.push(function () {
  var q = new URLSearchParams(window.location.search);
  if (q.has('tas')) ENV.SM64_TAS = '/tas/tas.m64';
  if (q.has('uncapped')) ENV.SM64_UNCAPPED = '1';
  // #nosound (or ?nosound): the hash keeps the page's address, so switching reloads from the cache.
  if (q.has('nosound') || /(^#|[#&])nosound(&|$)/.test(window.location.hash)) ENV.SM64_NO_SOUND = '1';
  q.forEach(function (value, name) {
    if (name.indexOf('SM64_') === 0) ENV[name] = value || '1';
  });
});
