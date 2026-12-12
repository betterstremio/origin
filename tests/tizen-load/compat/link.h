/* A stand-in for glibc's <link.h> on a machine without one (the test only needs the types to compile elfload.c). */
#ifndef TIZEN_LOAD_COMPAT_LINK_H
#define TIZEN_LOAD_COMPAT_LINK_H
#include <elf.h>
#include <stddef.h>
#define ElfW(type) Elf32_##type
struct dl_phdr_info {
  Elf32_Addr dlpi_addr;
  const char *dlpi_name;
  const Elf32_Phdr *dlpi_phdr;
  Elf32_Half dlpi_phnum;
};
#endif
