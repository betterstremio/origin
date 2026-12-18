#!/usr/bin/env node
// node tools/site-downloads.js X.Y.Z SITE ASSETS_JSON: points the website's download page and install guides at release
// X.Y.Z, which the update feeds (tools/webos-feed.sh) do not touch. The pages' version is the one in index.html's
// "Version <strong>...</strong>" line: it becomes X.Y.Z everywhere in the pages, then each
// "origin_X.Y.Z_<file></code> (N MB" gets that file's size from the release (MiB, one decimal, as the page has always shown).
// ASSETS_JSON: the release's assets as the GitHub API or gh gives them ([{name, size}] or {assets: [...]}).
// Writes nothing, and fails, when a page names a file the release does not have, still names a file or download link of
// another version (a guide left behind), or the pages are newer than X.Y.Z. On success prints the 7 pages, one per line,
// for the caller to stage; a page is replaced whole (written beside it, then renamed over it) and a failure puts the pages
// back. Run by tools/ci/site-feed.sh (the release workflow, publish.yml) and tools/release.sh publish.
'use strict';
var fs = require('fs'), path = require('path');
var a = process.argv.slice(2), V = a[0], site = a[1];
if (a.length !== 3 || !/^\d+\.\d+\.\d+$/.test(V)) { console.error('usage: node tools/site-downloads.js X.Y.Z SITE ASSETS_JSON'); process.exit(2); }
var PAGES = ['index.html', 'appletv/index.html', 'iphone/index.html', 'mac/index.html', 'tizen/index.html', 'tv/index.html', 'windows/index.html'];
var j = JSON.parse(fs.readFileSync(a[2], 'utf8')), size = {}, prefix = 'io.github.betterstremio.origin_' + V + '_';
(Array.isArray(j) ? j : j.assets).forEach(function (f) { if (f.name.startsWith(prefix)) size[f.name.slice(prefix.length)] = (f.size / 1048576).toFixed(1); });
var m = /Version <strong>(\d+\.\d+\.\d+)<\/strong>/.exec(fs.readFileSync(path.join(site, 'index.html'), 'utf8'));
if (!m) { console.error('site-downloads: no "Version <strong>X.Y.Z</strong>" line in index.html'); process.exit(1); }
var OLD = m[1], num = function (v) { return v.split('.').map(Number); }, o = num(OLD), n = num(V);
for (var i = 0; i < 3 && o[i] === n[i]; i++);
if (i < 3 && o[i] > n[i]) { console.error('site-downloads: the pages show ' + OLD + ', newer than ' + V); process.exit(1); }
var ver = V.replace(/\./g, '\\.'), name = new RegExp('origin_' + ver + '_(?:<wbr>)?([A-Za-z0-9_.-]+)', 'g');
var sized = new RegExp('(origin_' + ver + '_(?:<wbr>)?([A-Za-z0-9_.-]+)</code> \\()[0-9.]+( MB)', 'g');
var other = /(?:origin_|\/download\/v)(\d+\.\d+\.\d+)[_/]/g, out = [], bad = [];
PAGES.forEach(function (p) {
  var f = path.join(site, p), was = fs.readFileSync(f, 'utf8'), t = was.split(OLD).join(V), k;
  while ((k = name.exec(t))) if (!size[k[1]]) bad.push(p + ': the release has no ' + k[1]);
  while ((k = other.exec(t))) if (k[1] !== V) bad.push(p + ': still points at ' + k[1]);
  t = t.replace(sized, function (s, before, file, after) { return size[file] ? before + size[file] + after : s; });
  if (t !== was) out.push({ f: f, p: p, t: t, was: was });
});
if (bad.length) { console.error('site-downloads: nothing written: ' + bad.join('; ')); process.exit(1); }
// every new page is written beside its old one first, then renamed over it: a page is always whole, old or new
var NEW = '.site-downloads-new', put = [];
function swap(f, text) { fs.writeFileSync(f + NEW, text); fs.renameSync(f + NEW, f); }
try {
  out.forEach(function (x) { fs.writeFileSync(x.f + NEW, x.t); });
  out.forEach(function (x) { fs.renameSync(x.f + NEW, x.f); put.push(x); });
} catch (e) {   // put back every page already swapped, each tried even when another fails
  var left = put.filter(function (x) { try { swap(x.f, x.was); return false; } catch (e2) { return true; } });
  out.forEach(function (x) { try { fs.unlinkSync(x.f + NEW); } catch (e2) { /* not there */ } });
  console.error('site-downloads: ' + e.message + (left.length ? '; NOT put back: ' + left.map(function (x) { return x.p; }).join(' ') : '; pages left as they were'));
  process.exit(1);
}
PAGES.forEach(function (p) { console.log(p); });   // all of them: a rerun after a failed `git add` still stages them
console.error('site-downloads: ' + OLD + ' -> ' + V + ', ' + out.length + ' page(s) changed');
