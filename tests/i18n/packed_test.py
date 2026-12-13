"""Reconstruct runtime load order independently, including reverse-lookup order."""
import json
from pathlib import Path
import sys

source, packed = map(Path, sys.argv[1:])
langs = {p.name.split('.')[0] for p in source.glob('*.json')}
assert langs and {p.name for p in packed.iterdir()} == {lang + '.json' for lang in langs}
for lang in langs:
    expected = {}
    base = source / (lang + '.json')
    for path in ([base] if base.exists() else []) + sorted(source.glob(lang + '.*.json')):
        expected.update(json.loads(path.read_text(encoding='utf-8')))
    data = (packed / base.name).read_bytes()
    assert len(data) <= 2 * 1024 * 1024
    packed_items = json.loads(data)
    assert packed_items.pop('__packed', None) is True, lang + ': no __packed marker'
    assert list(packed_items.items()) == list(expected.items()), lang
