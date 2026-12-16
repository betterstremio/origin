#!/usr/bin/env node
// Makes the key pair that lets you read the logs people share from the app. Needs only node (no packages).
//   node tools/logkey-gen.js KEYFILE GITHUBNAME
// The private key is written to KEYFILE (never overwritten; readable by you only on Linux and macOS, so on Windows pick a
// folder only you can open) and never leaves your computer. The
// line to send is printed: add it to src/core/logkeys.inc in a pull request. Run it again on an existing KEYFILE to print
// the line again. Reading logs: tools/unseal-log.js. All of it: docs/sharing-logs.md.
'use strict';
var crypto = require('crypto'), fs = require('fs');
var a = process.argv.slice(2);
if (a.length !== 2 || !/^[A-Za-z0-9](?:[A-Za-z0-9-]{0,38})$/.test(a[1])) {
  console.error('usage: node tools/logkey-gen.js KEYFILE GITHUBNAME   (your GitHub handle: letters, digits and dashes)'); process.exit(2);
}
var ec = crypto.createECDH('prime256v1');
if (fs.existsSync(a[0])) {
  ec.setPrivateKey(require('./unseal-log.js').parseKey(fs.readFileSync(a[0], 'utf8')));
  console.error('Existing key in ' + a[0] + ' (not changed). Its line:');
} else {
  ec.generateKeys();
  var priv = ec.getPrivateKey(); // (node drops leading zero bytes, 1 key in 256: always 32 bytes here)
  fs.writeFileSync(a[0], Buffer.concat([Buffer.alloc(32 - priv.length), priv]).toString('base64') + '\n', { flag: 'wx', mode: 0o600 });
  console.error('Private key written to ' + a[0] + '. Keep it to yourself and back it up: a lost key cannot be replaced, only\n' +
                'removed from the list and added again. Add this line to src/core/logkeys.inc in a pull request:');
}
console.log('LOGKEY("' + ec.getPublicKey('base64') + '", "' + a[1] + '")');
