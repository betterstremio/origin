#!/usr/bin/env node
// Opens a log shared from the app ("Share logs") with your private key. Needs only node (no packages).
//   node tools/unseal-log.js KEYFILE CODE [PAGEFILE]
// KEYFILE: your private key (made by tools/logkey-gen.js; the maintainer's old key file works too). CODE: the 4
// characters from the issue (5NKM). PAGEFILE: the text of the page the code points to (the long base64 text: the
// telegra.ph page, or bpa.st/raw/ID, or paste.rs/ID), saved to a file; read from the input when left out. The log goes
// to the output. The formats are described in src/core/logseal.h: SBL4 (one content key wrapped for every person in
// src/core/logkeys.inc) and the first one, SBL3 (a single recipient), are both opened.
'use strict';
var crypto = require('crypto'), zlib = require('zlib'), fs = require('fs');

// the private key (32 bytes) from a file's text: base64 or hex of the raw key, or a PEM (PKCS#8 / SEC1) P-256 key
function parseKey(text) {
  text = String(text).trim();
  if (/-----BEGIN/.test(text)) {
    var jwk = crypto.createPrivateKey(text).export({ format: 'jwk' });
    if (jwk.crv !== 'P-256') throw new Error('the key is not a P-256 key');
    return Buffer.from(jwk.d, 'base64url');
  }
  var raw = /^[0-9a-fA-F]{64}$/.test(text) ? Buffer.from(text, 'hex') : Buffer.from(text, 'base64');
  if (raw.length && raw.length < 32) raw = Buffer.concat([Buffer.alloc(32 - raw.length), raw]); // node drops leading zero bytes
  if (raw.length !== 32) throw new Error('not a private key: expected 32 bytes (base64 or hex), got ' + raw.length);
  return raw;
}
function ecdh(priv) { var e = crypto.createECDH('prime256v1'); e.setPrivateKey(priv); return e; }
function sha256() { var h = crypto.createHash('sha256'); for (var i = 0; i < arguments.length; i++) h.update(arguments[i]); return h.digest(); }
function gcm(key, iv, aad, tag, data) { // throws when the tag does not match
  var d = crypto.createDecipheriv('aes-256-gcm', key, iv); d.setAAD(aad); d.setAuthTag(tag);
  return Buffer.concat([d.update(data), d.final()]);
}
// the page's base64, from the first "U0JM" (SBL3 / SBL4) to the first character that is neither base64 nor whitespace
// ('=' padding included), whitespace left out. A page copied by hand may be wrapped and have a word under it that is
// base64 too, so the page may end at any whitespace: ends lists those places, and the seal tells which one is whole.
function pageText(page) {
  page = String(page);
  var i = page.search(/U\s*0\s*J\s*M\s*[MN]/), s = '', ends = [];
  if (i < 0) throw new Error('not a sealed log page (no SBL3 / SBL4 text found)');
  for (; i < page.length; i++) {
    var c = page[i];
    if (/[A-Za-z0-9+\/]/.test(c)) s += c;
    else if (/\s/.test(c)) { if (ends[ends.length - 1] !== s.length) ends.push(s.length); }
    else break; // ('=' too: node reads base64 without its padding)
  }
  if (ends[ends.length - 1] !== s.length) ends.push(s.length);
  return { s: s, ends: ends };
}
// the log text of a page: code as shown on the card, priv as parseKey gives it. Throws an Error that says why not
// (the error of the longest reading of the page).
function open(code, page, priv) {
  var t = pageText(page), err;
  for (var k = t.ends.length - 1; k >= 0 && t.ends[k] >= 130; k--) { // (130 characters: 97 bytes, the shortest page)
    try { return openBytes(code, Buffer.from(t.s.slice(0, t.ends[k]), 'base64'), priv); } catch (e) { err = err || e; }
  }
  throw err || new Error('not a sealed log page (too short)');
}
function openBytes(code, b, priv) {
  code = String(code).toUpperCase().replace(/[^0-9A-Z]/g, '');
  var magic = b.toString('latin1', 0, 4), plain;
  var me = ecdh(priv), mypub = me.getPublicKey();
  if (magic === 'SBL3') { // 'SBL3' | one-time key (65) | iv (12) | tag (16) | sealed
    var eph3 = b.subarray(4, 69), key3 = sha256('stremioorigin-logs-v1|' + code + '|', eph3, me.computeSecret(eph3));
    try { plain = gcm(key3, b.subarray(69, 81), Buffer.from('SBL3|' + code), b.subarray(81, 97), b.subarray(97)); }
    catch (e) { throw new Error('cannot open it: this key is not the recipient, the code is wrong, or the page was changed'); }
  } else if (magic === 'SBL4') { // see src/core/logseal.h
    var n = b[4], hl = 70 + 64 * n;
    if (!n || n > 32 || b.length < hl + 28) throw new Error('the page is cut short or damaged'); // (32: LOGSEAL_MAX_RECIPIENTS)
    var eph = b.subarray(5, 70), kid = sha256(mypub).subarray(0, 4), cek = null;
    for (var i = 0; i < n && !cek; i++) {
      var w = b.subarray(70 + 64 * i, 134 + 64 * i);
      if (!w.subarray(0, 4).equals(kid)) continue;
      try {
        var kek = sha256('stremioorigin-logs-v2|' + code + '|', eph, mypub, me.computeSecret(eph));
        cek = gcm(kek, w.subarray(4, 16), Buffer.from('SBL4w|' + code), w.subarray(48, 64), w.subarray(16, 48));
      } catch (e) { /* the code is wrong, or the entry was changed */ }
    }
    if (!cek) throw new Error('this key is not a recipient of this log (or the code is wrong): ' + n + ' recipient(s), none opened with it');
    try { plain = gcm(cek, b.subarray(hl, hl + 12), Buffer.concat([Buffer.from('SBL4|' + code + '|'), b.subarray(0, hl)]), b.subarray(hl + 12, hl + 28), b.subarray(hl + 28)); }
    catch (e) { throw new Error('the log was changed after it was sealed (its recipients or its text)'); }
  } else throw new Error('unknown format ' + JSON.stringify(magic));
  return zlib.gunzipSync(plain).toString('utf8');
}
module.exports = { open: open, parseKey: parseKey, ecdh: ecdh };

if (require.main === module) {
  var a = process.argv.slice(2);
  if (a.length < 2 || a.length > 3) { console.error('usage: node tools/unseal-log.js KEYFILE CODE [PAGEFILE]'); process.exit(2); }
  try {
    var page = fs.readFileSync(a[2] && a[2] !== '-' ? a[2] : 0, 'utf8');
    process.stdout.write(open(a[1], page, parseKey(fs.readFileSync(a[0], 'utf8'))));
  } catch (e) { console.error('unseal-log: ' + e.message); process.exit(1); }
}
