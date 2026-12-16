// tools/unseal-log.js against the pages logseal_test.c left in the directory given (key1..key4.txt: 1-3 are recipients,
// 4 is not; page4.txt sealed to 1-3; page3.txt in the first format for key1; text.txt), and against a first-format page
// made here with node's own crypto (the steps the maintainer's old opener took). Run by tests/logseal/run.sh.
'use strict';
var cp = require('child_process'), crypto = require('crypto'), fs = require('fs'), path = require('path'), zlib = require('zlib');
var dir = process.argv[2], tool = path.join(__dirname, '../../tools/unseal-log.js'), fails = 0;
function ok(name, good) { if (!good) fails++; console.log((good ? 'ok   ' : 'FAIL ') + name); }
function run(key, code, page) { // the tool's output, or null when it refuses
  var r = cp.spawnSync('node', [tool, path.join(dir, key), code, page], { encoding: 'utf8' });
  return r.status === 0 ? r.stdout : null;
}
var text = fs.readFileSync(path.join(dir, 'text.txt'), 'utf8'), p4 = path.join(dir, 'page4.txt'), p3 = path.join(dir, 'page3.txt');
for (var i = 1; i <= 3; i++) ok('node tool: recipient ' + i + ' opens the new format', run('key' + i + '.txt', '5NKM', p4) === text);
ok('node tool: a fourth key does not', run('key4.txt', '5NKM', p4) === null);
ok('node tool: a wrong code does not', run('key1.txt', '5NKN', p4) === null);
ok('node tool: the code is read as the card shows it (lower case, spaces)', run('key2.txt', '5n km', p4) === text);
ok('node tool: C-made first format opens', run('key1.txt', '5NKM', p3) === text && run('key2.txt', '5NKM', p3) === null);
ok('node tool: a 16-character code', run('key3.txt', '0123456789abcdef', path.join(dir, 'page16.txt')) === text && run('key3.txt', '5NKM', path.join(dir, 'page16.txt')) === null);
// a page wrapped over lines, with words around it (as copied from a web page)
var pg = fs.readFileSync(p4, 'utf8'), wrapped = path.join(dir, 'wrapped.txt');
fs.writeFileSync(wrapped, 'sbl 5NKM\n' + pg.replace(/(.{60})/g, '$1\n') + '\n');
ok('node tool: a wrapped page opens', run('key3.txt', '5NKM', wrapped) === text);
var wrapped160 = path.join(dir, 'wrapped160.txt'); // longer lines than the shortest page (97 bytes, 130 characters)
fs.writeFileSync(wrapped160, 'sbl 5NKM\n' + pg.replace(/(.{160})/g, '$1\n') + '\n');
ok('node tool: a page wrapped at 160 columns opens', run('key1.txt', '5NKM', wrapped160) === text);
var unpadded = pg.replace(/=+$/, ''), footer = path.join(dir, 'footer.txt'); // (no '=' to end the page: the next word could be taken for it)
fs.writeFileSync(footer, 'sbl 5NKM\n' + unpadded.replace(/(.{60})/g, '$1\n') + '\nThanks\n\nlater text\n');
ok('node tool: a wrapped page with a word under it opens', run('key2.txt', '5NKM', footer) === text);
var spaced = path.join(dir, 'spaced.txt');
fs.writeFileSync(spaced, pg.replace(/(.{76})/g, '$1\n\n').replace(/^(.{40})/, '$1 '));
ok('node tool: blank lines and a space inside the page', run('key3.txt', '5NKM', spaced) === text);
var split4 = path.join(dir, 'split4.txt');
fs.writeFileSync(split4, 'sbl 5NKM\n' + pg.slice(0, 4) + '\n' + pg.slice(4, 5) + ' ' + pg.slice(5));
ok('node tool: a line break inside the "U0JM" that starts the page', run('key1.txt', '5NKM', split4) === text);
// a changed byte
var raw = Buffer.from(pg, 'base64'), bad = path.join(dir, 'bad.txt'); raw[raw.length - 5] ^= 1; fs.writeFileSync(bad, raw.toString('base64'));
ok('node tool: a changed page is refused', run('key1.txt', '5NKM', bad) === null);
// the first format, made with node's crypto
function sealOld(pub, code) {
  var eph = crypto.createECDH('prime256v1'); eph.generateKeys();
  var k = crypto.createHash('sha256').update('stremioorigin-logs-v1|' + code + '|').update(eph.getPublicKey()).update(eph.computeSecret(pub)).digest();
  var iv = crypto.randomBytes(12), c = crypto.createCipheriv('aes-256-gcm', k, iv); c.setAAD(Buffer.from('SBL3|' + code));
  var ct = Buffer.concat([c.update(zlib.gzipSync(text)), c.final()]);
  return Buffer.concat([Buffer.from('SBL3'), eph.getPublicKey(), iv, c.getAuthTag(), ct]).toString('base64');
}
var dev = crypto.createECDH('prime256v1'); dev.setPrivateKey(Buffer.concat([Buffer.from([1]), crypto.randomBytes(31)])); // (32 bytes: the hex and PEM forms below need them)
fs.writeFileSync(path.join(dir, 'old.txt'), sealOld(dev.getPublicKey(), 'K7M2'));
fs.writeFileSync(path.join(dir, 'oldkey.txt'), dev.getPrivateKey('base64'));
ok('node tool: a first-format page made by node opens', run('oldkey.txt', 'K7M2', path.join(dir, 'old.txt')) === text);
// node writes a private key with a leading zero byte as 31 bytes (1 key in 256): such a key file still opens its logs
var short = crypto.createECDH('prime256v1'); short.setPrivateKey(Buffer.concat([Buffer.from([0, 1]), crypto.randomBytes(30)]));
fs.writeFileSync(path.join(dir, 'short.txt'), sealOld(short.getPublicKey(), 'Z3RO'));
fs.writeFileSync(path.join(dir, 'shortkey.txt'), short.getPrivateKey('base64'));
ok('node tool: a key file with its leading zero dropped opens', short.getPrivateKey().length === 31 && run('shortkey.txt', 'Z3RO', path.join(dir, 'short.txt')) === text);
// key file forms: hex and PEM
fs.writeFileSync(path.join(dir, 'oldkey.hex'), dev.getPrivateKey('hex') + '\n');
var der = Buffer.concat([Buffer.from('308187020100301306072a8648ce3d020106082a8648ce3d030107046d306b0201010420', 'hex'), dev.getPrivateKey(), Buffer.from('a144034200', 'hex'), dev.getPublicKey()]);
fs.writeFileSync(path.join(dir, 'oldkey.pem'), '-----BEGIN PRIVATE KEY-----\n' + der.toString('base64') + '\n-----END PRIVATE KEY-----\n');
ok('node tool: a hex key file', run('oldkey.hex', 'K7M2', path.join(dir, 'old.txt')) === text);
ok('node tool: a PEM key file', run('oldkey.pem', 'K7M2', path.join(dir, 'old.txt')) === text);
// the key generator: a key file is made once, never overwritten, and its line is a valid recipient line
var gen = path.join(__dirname, '../../tools/logkey-gen.js'), kf = path.join(dir, 'gen.key');
var g1 = cp.spawnSync('node', [gen, kf, 'octocat'], { encoding: 'utf8' }), g2 = cp.spawnSync('node', [gen, kf, 'octocat'], { encoding: 'utf8' });
ok('keygen: a line for logkeys.inc', /^LOGKEY\("[A-Za-z0-9+\/]{87}=", "octocat"\)\n$/.test(g1.stdout) && g1.status === 0);
ok('keygen: the same key again, not overwritten', g1.stdout === g2.stdout && g2.status === 0);
ok('keygen: the private key is 32 bytes', Buffer.from(fs.readFileSync(kf, 'utf8').trim(), 'base64').length === 32);
ok('keygen: private key readable by its owner only', process.platform === 'win32' || (fs.statSync(kf).mode & 0o077) === 0);
ok('keygen: a bad name is refused', cp.spawnSync('node', [gen, path.join(dir, 'x.key'), 'a b"c'], { encoding: 'utf8' }).status === 2);
console.log(fails ? '\n' + fails + ' FAILED' : '\nall ok'); process.exit(fails ? 1 : 0);
