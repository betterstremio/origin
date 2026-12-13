"""Run from the checkout with python3 tests/i18n/benchmark.py (cc and SDL2 required)."""
from pathlib import Path
import shlex
import statistics
import subprocess
import sys
import tempfile

root = Path(__file__).resolve().parents[2]
with tempfile.TemporaryDirectory() as tmp:
    out = Path(tmp)
    packed = out / 'assets'
    subprocess.run([sys.executable, 'tools/i18n-check.py', '--stage-assets', packed], cwd=root, check=True)
    source = out / 'bench.c'
    source.write_text(r'''
#define main status_main
#include "tests/i18n/status_test.c"
#undef main
#include <time.h>
int main(int argc, char **argv) {
  for (int i = 0; i <= 100; i++) {
    struct timespec a, b;
    clock_gettime(CLOCK_MONOTONIC, &a);
    i18n_init(argv[1], argv[2]);
    clock_gettime(CLOCK_MONOTONIC, &b);
    if (i)
      printf("%.6f\n", (b.tv_sec - a.tv_sec) * 1000.0 + (b.tv_nsec - a.tv_nsec) / 1e6);
  }
  return 0;
}
''')
    flags = shlex.split(subprocess.check_output(['sdl2-config', '--cflags'], text=True))
    exe = out / 'bench'
    subprocess.run(['cc', '-O2', '-iquote.', '-Isrc', '-Ithird_party/cjson', *flags, source,
                    'src/core/i18n.c', 'third_party/cjson/cJSON.c', '-lm', '-lpthread', '-o', exe],
                   cwd=root, check=True)
    for folder in (root / 'assets', packed):
        sizes = [f.stat().st_size for f in (folder / 'i18n').glob('*.json')]
        print(len(sizes), 'files,', sum(sizes), 'bytes, largest', max(sizes))
        for lang in ('es', 'pt-BR', 'ar'):
            times = sorted(map(float, subprocess.check_output([exe, folder, lang]).split()))
            print(f'{lang} median {statistics.median(times):.3f} ms, p95 {times[94]:.3f} ms')
