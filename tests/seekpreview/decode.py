"""Load the actual optional decoder with a bounded in-memory Range source."""
import ctypes as c
from pathlib import Path
import sys

reader = c.CFUNCTYPE(c.c_int, c.c_void_p, c.c_int64, c.c_void_p, c.c_int, c.POINTER(c.c_int64))
lib = c.CDLL(sys.argv[1])
def call(name, result, *args):
    f = getattr(lib, name)
    f.argtypes, f.restype = args, result
    return f
sp_open = call('sp_open_v2', c.c_void_p, reader, c.c_void_p)
sp_need = call('sp_need_v2', c.c_int, c.c_void_p)
sp_frame = call('sp_frame_v2', c.c_int, c.c_void_p, c.c_double, c.c_void_p)
sp_sized = call('sp_frame_sized_v2', c.c_int, c.c_void_p, c.c_double, c.c_int, c.c_int, c.c_void_p)
sp_close = call('sp_close_v2', None, c.c_void_p)
sp_why = call('sp_why_v2', c.c_char_p)

class Film:
    def __init__(self, data):
        self.reads, self.fail = [], False
        @reader
        def read(_, at, dst, n, size):
            if self.fail or at < 0:
                return -1
            size[0] = len(data)
            part = data[at:at+n]
            self.reads.append(len(part))
            c.memmove(dst, part, len(part))
            return len(part)
        self.read = read
        self.f = sp_open(read, None)
    def frame(self, seconds):
        self.reads.clear()
        pixels = c.create_string_buffer(192 * 108 * 3)
        ok = sp_frame(self.f, seconds, pixels)
        assert sum(self.reads) <= 3 * 1024 * 1024
        assert ok or sp_why()
        return pixels.raw if ok else None

    def big(self, seconds):
        pixels = c.create_string_buffer(480 * 270 * 3)
        return pixels.raw if sp_sized(self.f, seconds, 480, 270, pixels) else None

red = lambda p: p and p[0] > 180 and p[2] < 60
blue = lambda p: p and p[2] > 180 and p[0] < 60
for name in sys.argv[2:]:
    data = Path(name).read_bytes()
    film = Film(data)
    assert film.f and 0 < sp_need(film.f) < 60, name
    assert red(film.frame(1)) and blue(film.frame(4)) and red(film.frame(0)), name
    film.fail = True # a read given up: the film stays usable
    assert film.frame(4) is None
    film.fail = False
    assert blue(film.frame(4)), name
    large = film.big(4) # (the last pixel too: the whole of it is drawn)
    assert blue(large) and blue(large[-3:]), name
    sp_close(film.f)
    assert not Film(data[:32]).f and sp_why()
    print(name, 'two distinct keyframes, read failures and going on after them OK')
