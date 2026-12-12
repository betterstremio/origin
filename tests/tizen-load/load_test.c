/* The Tizen library loader against damaged libraries: see run.sh. elfload.c is compiled into this file so its static
   functions can be reached; pthread_key_create / pthread_key_delete are wrapped to count the thread-local keys made and
   deleted. */
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int keyFail, keysMade, keysDeleted;
static int test_key_create(pthread_key_t *k, void (*d)(void *)) {
  if (keyFail)
    return 11; /* (the key is left untouched, as a failing call may) */
  keysMade++;
  return pthread_key_create(k, d);
}
static int test_key_delete(pthread_key_t k) {
  keysDeleted++;
  return pthread_key_delete(k);
}
#define pthread_key_create test_key_create
#define pthread_key_delete test_key_delete

#ifdef __APPLE__ /* (elfload.c names the system's loader by asm labels without the underscore Mach-O gives C names) */
__asm__(
    ".globl dlopen\n.set dlopen, _dlopen\n.globl dlsym\n.set dlsym, _dlsym\n.globl dlerror\n.set dlerror, _dlerror");
#endif
void *tpk_dlopen(const char *path, int flags);
void *tpk_dlsym(void *handle, const char *name);
char *tpk_dlerror(void);
#include "../../src/platform/tizen/elfload.c"

#define SIZE 0x400
static unsigned char img[SIZE];
enum { NPH = 5, NDYN = 12, DYN = 0x100, STR = 0x180, SYM = 0x1a0, HASH = 0x1c0, REL = 0x1e0, DATA = 0x300 };
static Elf32_Ehdr *eh(void) {
  return (Elf32_Ehdr *)img;
}
static Elf32_Phdr *ph(int i) {
  return (Elf32_Phdr *)(img + sizeof(Elf32_Ehdr)) + i;
}
static Elf32_Dyn *dyn(int i) {
  return (Elf32_Dyn *)(img + DYN) + i;
}
static Elf32_Sym *sym(int i) {
  return (Elf32_Sym *)(img + SYM) + i;
}
static uint32_t *hash(void) {
  return (uint32_t *)(img + HASH);
}
static Elf32_Rel *rel(void) {
  return (Elf32_Rel *)(img + REL);
}
static void put(int i, Elf32_Sword tag, Elf32_Word v) {
  dyn(i)->d_tag = tag;
  dyn(i)->d_un.d_val = v;
}

/* a library with one symbol (foo, a word of data), one relocation, a SysV hash, and room in the headers for more */
static void build(void) {
  memset(img, 0, sizeof img);
  Elf32_Ehdr *e = eh();
  memcpy(e->e_ident, ELFMAG, SELFMAG);
  e->e_ident[EI_CLASS] = ELFCLASS32;
  e->e_machine = EM_ARM;
  e->e_phoff = sizeof *e;
  e->e_phentsize = sizeof(Elf32_Phdr);
  e->e_phnum = NPH;
  *ph(0) =
      (Elf32_Phdr){ .p_type = PT_LOAD, .p_filesz = SIZE, .p_memsz = SIZE, .p_flags = PF_R | PF_W, .p_align = 0x1000 };
  *ph(1) = (Elf32_Phdr){ .p_type = PT_DYNAMIC,
                         .p_offset = DYN,
                         .p_vaddr = DYN,
                         .p_filesz = NDYN * 8,
                         .p_memsz = NDYN * 8,
                         .p_flags = PF_R | PF_W,
                         .p_align = 4 };
  put(0, DT_HASH, HASH);
  put(1, DT_STRTAB, STR);
  put(2, DT_SYMTAB, SYM);
  put(3, DT_STRSZ, 16);
  put(4, DT_SYMENT, sizeof(Elf32_Sym));
  put(5, DT_REL, REL);
  put(6, DT_RELSZ, sizeof(Elf32_Rel));
  put(7, DT_RELENT, sizeof(Elf32_Rel));
  memcpy(img + STR, "\0foo\0libm.so.6\0", 16);
  *sym(1) = (Elf32_Sym){
    .st_name = 1, .st_value = DATA, .st_size = 4, .st_info = ELF32_ST_INFO(STB_GLOBAL, STT_OBJECT), .st_shndx = 1
  };
  hash()[0] = 1; /* buckets */
  hash()[1] = 2; /* chains: one for each symbol */
  hash()[2] = 1; /* bucket 0 starts at symbol 1 */
  *rel() = (Elf32_Rel){ .r_offset = DATA, .r_info = ELF32_R_INFO(0, R_ARM_RELATIVE) };
}
static void
gnu_hash(void) { /* buckets 1, first symbol 1, bloom words 1, shift 0, bloom, bucket 0 -> 1, chain: symbol 1 ends it */
  dyn(0)->d_tag = DT_GNU_HASH;
  uint32_t *h = hash();
  memset(h, 0, 32);
  h[0] = 1;
  h[1] = 1;
  h[2] = 1;
  h[4 + 1] = 1;
  h[4 + 1 + 1] = 1;
}
static void tls(void) {
  *ph(4) =
      (Elf32_Phdr){ .p_type = PT_TLS, .p_offset = DATA, .p_filesz = 4, .p_memsz = 8, .p_flags = PF_R, .p_align = 4 };
}

static void m_strtab_outside(void) {
  dyn(1)->d_un.d_val = 0x2000;
}
static void m_strsz_big(void) {
  dyn(3)->d_un.d_val = 0x1000;
}
static void m_strsz_zero(void) {
  dyn(3)->d_un.d_val = 0;
}
static void m_str_unterminated(void) {
  img[STR + 15] = 'x';
}
static void m_symtab_outside(void) {
  dyn(2)->d_un.d_val = 0x3f8;
}
static void m_symtab_none(void) {
  dyn(2)->d_un.d_val = 0;
}
static void m_chains_huge(void) {
  hash()[1] = 0x1000;
}
static void m_chains_wrap(void) {
  hash()[1] = 0xffffffffu;
  hash()[0] = 0xffffffffu;
}
static void m_hash_outside(void) {
  dyn(0)->d_un.d_val = 0x3fc;
}
static void m_no_hash(void) {
  dyn(0)->d_tag = DT_DEBUG;
}
static void m_name_outside(void) {
  sym(1)->st_name = 16;
}
static void m_dyn_unterminated(void) {
  ph(1)->p_filesz = 8 * 8;
}
static void m_dyn_odd_size(void) {
  ph(1)->p_filesz = 66;
  ph(1)->p_memsz = 66;
}
static void m_dyn_outside(void) {
  ph(1)->p_vaddr = 0x3f8;
}
static void m_dyn_twice(void) {
  *ph(3) = *ph(1);
}
static void m_dyn_none(void) {
  ph(1)->p_type = PT_NULL;
}
static void m_needed_outside(void) {
  put(8, DT_NEEDED, 0x100);
}
static void m_syment(void) {
  dyn(4)->d_un.d_val = 8;
}
static void m_rel_outside(void) {
  dyn(5)->d_un.d_val = 0x3fc;
}
static void m_rel_odd(void) {
  dyn(6)->d_un.d_val = 7;
}
static void m_rel_target_outside(void) {
  rel()->r_offset = 0x1000;
}
static void m_rel_target_odd(void) {
  rel()->r_offset = DATA + 1;
}
static void m_rel_target_edge(void) {
  rel()->r_offset = SIZE - 2;
}
static void m_rel_symbol(void) {
  rel()->r_info = ELF32_R_INFO(5, R_ARM_RELATIVE);
}
static void m_jmprel_outside(void) {
  put(8, DT_JMPREL, 0x3fc);
  put(9, DT_PLTRELSZ, 8);
}
static void m_init_array_outside(void) {
  put(8, DT_INIT_ARRAY, 0x3fc);
  put(9, DT_INIT_ARRAYSZ, 16);
}
static void m_init_array_odd(void) {
  put(8, DT_INIT_ARRAY, 0x200);
  put(9, DT_INIT_ARRAYSZ, 6);
}
static void m_init_not_code(void) {
  put(8, DT_INIT, DATA);
}
static void m_exidx_outside(void) {
  *ph(3) = (Elf32_Phdr){ .p_type = PT_ARM_EXIDX, .p_vaddr = 0x3f8, .p_memsz = 16, .p_flags = PF_R };
}
static void m_gnu_bucket(void) {
  gnu_hash();
  hash()[4 + 1] = 1000;
}
static void m_gnu_bloom(void) {
  gnu_hash();
  hash()[2] = 0x100000;
}
static void m_gnu_below_offset(void) {
  gnu_hash();
  hash()[1] = 2;
  hash()[4 + 1] = 1;
}
static void m_two_tls(void) {
  tls();
  *ph(3) = *ph(4);
}
static void m_tls_outside(void) {
  tls();
  ph(4)->p_offset = SIZE - 2;
}
static void m_unsupported_reloc(void) {
  tls();
  rel()->r_info = ELF32_R_INFO(0, 99);
}

static const char *dir;
static int failures, count;
static void check(int ok, const char *what, const char *name) {
  if (!ok) {
    failures++;
    fprintf(stderr, "FAIL %s: %s\n", name, what);
  }
}
static void *open_image(const char *name) {
  char path[600];
  snprintf(path, sizeof path, "%s/%s.so", dir, name);
  FILE *f = fopen(path, "wb");
  if (!f || fwrite(img, 1, sizeof img, f) != sizeof img) {
    perror("write");
    exit(2);
  }
  fclose(f);
  tpk_dlerror();
  void *h = tpk_dlopen(path, RTLD_NOW);
  unlink(path);
  return h;
}
static const char *error_of(void) {
  const char *e = tpk_dlerror();
  return e ? e : "";
}

static void refused(const char *name, void (*mutate)(void), const char *why) {
  count++;
  build();
  mutate();
  int made = keysMade, deleted = keysDeleted;
  void *h = open_image(name);
  check(!h, "was loaded", name);
  const char *e = error_of();
  check(strstr(e, why) != NULL, e, name);
  check(keysMade - made == keysDeleted - deleted, "a key was made or deleted unevenly", name);
}
static void *loaded(const char *name, void (*mutate)(void)) {
  count++;
  build();
  if (mutate)
    mutate();
  void *h = open_image(name);
  check(h != NULL, error_of(), name);
  if (h) {
    uintptr_t foo = (uintptr_t)tpk_dlsym(h, "foo");
    check(foo == ((Mod *)h)->bias + DATA, "foo is not where it was put", name);
  }
  return h;
}

int main(void) {
  char tmp[] = "/tmp/tizen-load-XXXXXX";
  dir = mkdtemp(tmp);
  if (!dir) {
    perror("mkdtemp");
    return 2;
  }
  const char *bad = "invalid dynamic metadata";
  struct {
    const char *n;
    void (*m)(void);
  } damaged[] = {
    { "strtab-outside", m_strtab_outside },
    { "strsz-big", m_strsz_big },
    { "strsz-zero", m_strsz_zero },
    { "str-unterminated", m_str_unterminated },
    { "symtab-outside", m_symtab_outside },
    { "symtab-none", m_symtab_none },
    { "chains-huge", m_chains_huge },
    { "chains-wrap", m_chains_wrap },
    { "hash-outside", m_hash_outside },
    { "no-hash", m_no_hash },
    { "name-outside", m_name_outside },
    { "dyn-unterminated", m_dyn_unterminated },
    { "dyn-odd-size", m_dyn_odd_size },
    { "dyn-outside", m_dyn_outside },
    { "dyn-twice", m_dyn_twice },
    { "dyn-none", m_dyn_none },
    { "needed-outside", m_needed_outside },
    { "syment", m_syment },
    { "rel-outside", m_rel_outside },
    { "rel-odd", m_rel_odd },
    { "rel-target-outside", m_rel_target_outside },
    { "rel-target-odd", m_rel_target_odd },
    { "rel-target-edge", m_rel_target_edge },
    { "rel-symbol", m_rel_symbol },
    { "jmprel-outside", m_jmprel_outside },
    { "init-array-outside", m_init_array_outside },
    { "init-array-odd", m_init_array_odd },
    { "init-not-code", m_init_not_code },
    { "exidx-outside", m_exidx_outside },
    { "gnu-bucket", m_gnu_bucket },
    { "gnu-bloom", m_gnu_bloom },
    { "gnu-below-offset", m_gnu_below_offset },
    { "two-tls", m_two_tls },
  };
  for (unsigned i = 0; i < sizeof damaged / sizeof *damaged; i++)
    refused(damaged[i].n, damaged[i].m, bad);
  refused("tls-outside", m_tls_outside, "segment outside the file");

  /* whole libraries */
  loaded("whole", NULL);
  loaded("whole-gnu-hash", gnu_hash);
  int made = keysMade;
  Mod *t = loaded("whole-tls", tls);
  check(keysMade == made + 1 && keysDeleted == 0 && t && t->tlsId, "the thread-local key was not made once",
        "whole-tls");

  /* the thread-local key: none deleted when none was made, one when a later step refuses the library */
  keyFail = 1;
  made = keysMade;
  int deleted = keysDeleted;
  count++;
  build();
  tls();
  check(!open_image("key-fails"), "was loaded", "key-fails");
  check(strstr(error_of(), "TLS key") != NULL, "no message about the key", "key-fails");
  check(keysMade == made && keysDeleted == deleted, "a key was deleted that was never made", "key-fails");
  keyFail = 0;
  made = keysMade;
  deleted = keysDeleted;
  refused("key-then-reloc", m_unsupported_reloc, "relocation type 99");
  check(keysMade == made + 1 && keysDeleted == deleted + 1, "the key was not deleted once", "key-then-reloc");

  rmdir(dir);
  printf("tizen-load: %d libraries, %d failures\n", count, failures);
  return failures ? 1 : 0;
}
