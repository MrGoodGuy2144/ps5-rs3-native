// SPDX-License-Identifier: GPL-3.0-or-later
/* Mapping, relocation, protections, constructors of ELF images. */
#define _GNU_SOURCE
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "loader.h"

image g_images[MAX_IMAGES];
int g_nimages;

static void read_at(int fd, void* dst, size_t n, off_t off, const char* path) {
  for (size_t done = 0; done < n;) {
    ssize_t r = pread(fd, (char*)dst + done, n - done, off + (off_t)done);
    if (r <= 0) ldr_die("%s: short read at %#lx", path, (long)off);
    done += (size_t)r;
  }
}

static void parse_dynamic(image* im) {
  const uint32_t* gnu_hash = NULL;
  const uint32_t* sysv_hash = NULL;
  uint64_t initsz = 0, finisz = 0, relasz = 0, pltsz = 0;
#define AT(d) ((void*)(im->base + (d)->d_un.d_ptr))
  for (const Elf64_Dyn* d = im->dyn; d->d_tag != DT_NULL; ++d) switch (d->d_tag) {
    case DT_STRTAB: im->strtab = AT(d); break;
    case DT_SYMTAB: im->symtab = AT(d); break;
    case DT_GNU_HASH: gnu_hash = AT(d); break;
    case DT_HASH: sysv_hash = AT(d); break;
    case DT_VERSYM: im->versym = AT(d); break;
    case DT_VERNEED: im->verneed = AT(d); break;
    case DT_RELA: im->rela = AT(d); break;
    case DT_RELASZ: relasz = d->d_un.d_val; break;
    case DT_JMPREL: im->jmprel = AT(d); break;
    case DT_PLTRELSZ: pltsz = d->d_un.d_val; break;
    case DT_INIT: im->init = (void (*)(void))AT(d); break;
    case DT_FINI: im->fini = (void (*)(void))AT(d); break;
    case DT_INIT_ARRAY: im->init_array = AT(d); break;
    case DT_INIT_ARRAYSZ: initsz = d->d_un.d_val; break;
    case DT_FINI_ARRAY: im->fini_array = AT(d); break;
    case DT_FINI_ARRAYSZ: finisz = d->d_un.d_val; break;
    case DT_RELR: ldr_die("%s: DT_RELR relocations are not supported", im->path);
    case DT_REL: ldr_die("%s: DT_REL relocations are not supported", im->path);
    case DT_TEXTREL: ldr_die("%s: text relocations are not supported", im->path);
  }
#undef AT
  im->nrela = relasz / sizeof(Elf64_Rela);
  im->njmprel = pltsz / sizeof(Elf64_Rela);
  im->ninit = initsz / 8;
  im->nfini = finisz / 8;
  /* Number of dynamic symbols: there is no direct field. The hash table knows the
   * exported ones, the relocations name the imported ones. */
  if (sysv_hash) im->nsyms = sysv_hash[1];
  else if (gnu_hash) {
    uint32_t nb = gnu_hash[0], first = gnu_hash[1], bloom = gnu_hash[2], max = 0;
    const uint32_t* buckets = gnu_hash + 4 + bloom * 2;
    const uint32_t* chain = buckets + nb;
    for (uint32_t i = 0; i < nb; ++i) if (buckets[i] > max) max = buckets[i];
    if (max < first) im->nsyms = first;
    else { while (!(chain[max - first] & 1)) ++max; im->nsyms = max + 1; }
  }
  for (size_t i = 0; i < im->nrela + im->njmprel; ++i) {
    const Elf64_Rela* r = i < im->nrela ? &im->rela[i] : &im->jmprel[i - im->nrela];
    if (ELF64_R_SYM(r->r_info) >= im->nsyms) im->nsyms = (uint32_t)ELF64_R_SYM(r->r_info) + 1;
  }
}

image* image_load(const char* path) {
  if (g_nimages == MAX_IMAGES) ldr_die("too many images");
  image* im = &g_images[g_nimages];
  int fd = open(path, O_RDONLY | O_CLOEXEC);
  if (fd < 0) ldr_die("cannot open %s", path);
  Elf64_Ehdr eh;
  read_at(fd, &eh, sizeof eh, 0, path);
  if (memcmp(eh.e_ident, ELFMAG, SELFMAG) || eh.e_ident[EI_CLASS] != ELFCLASS64 ||
      eh.e_machine != EM_X86_64 || eh.e_type != ET_DYN || eh.e_phnum > 64)
    ldr_die("%s is not a position-independent x86-64 ELF file", path);
  Elf64_Phdr ph[64];
  read_at(fd, ph, eh.e_phnum * sizeof *ph, (off_t)eh.e_phoff, path);

  uint64_t end = 0, phaddr = 0;
  for (int i = 0; i < eh.e_phnum; ++i) if (ph[i].p_type == PT_LOAD) {
    if (ph[i].p_vaddr + ph[i].p_memsz > end) end = ph[i].p_vaddr + ph[i].p_memsz;
    if (ph[i].p_offset <= eh.e_phoff && eh.e_phoff < ph[i].p_offset + ph[i].p_filesz)
      phaddr = eh.e_phoff - ph[i].p_offset + ph[i].p_vaddr;
  }
  if (!phaddr) ldr_die("%s: program headers are not loaded", path);
  im->span = (end + LDR_PAGE - 1) & ~(uint64_t)(LDR_PAGE - 1);
  im->base = plat_reserve(im->span);
  if (!im->base) ldr_die("%s: no memory for %#lx bytes", path, (unsigned long)im->span);
  /* Copied, not file-mapped: file offsets are not 16 KB aligned. */
  for (int i = 0; i < eh.e_phnum; ++i) if (ph[i].p_type == PT_LOAD)
    read_at(fd, im->base + ph[i].p_vaddr, ph[i].p_filesz, (off_t)ph[i].p_offset, path);
  close(fd);

  strncpy(im->path, path, sizeof im->path - 1);
  const char* slash = strrchr(path, '/');
  strncpy(im->name, slash ? slash + 1 : path, sizeof im->name - 1);
  im->phdr = (const Elf64_Phdr*)(im->base + phaddr);
  im->phnum = eh.e_phnum;
  im->entry = im->base + eh.e_entry;
  for (int i = 0; i < im->phnum; ++i) if (im->phdr[i].p_type == PT_DYNAMIC)
    im->dyn = (const Elf64_Dyn*)(im->base + im->phdr[i].p_vaddr);
  if (!im->dyn) ldr_die("%s: no dynamic section", path);
  parse_dynamic(im);
  ++g_nimages;
  tls_check_image(im);
  ldr_log("mapped %s at %p, %#lx bytes", im->name, (void*)im->base, (unsigned long)im->span);
  return im;
}

void* image_export(const char* name, const image* skip, const image** owner, int* type) {
  for (int k = 0; k < g_nimages; ++k) {
    const image* im = &g_images[k];
    if (im == skip) continue;
    for (uint32_t i = 1; i < im->nsyms; ++i) {
      const Elf64_Sym* s = &im->symtab[i];
      if (s->st_shndx == SHN_UNDEF || ELF64_ST_BIND(s->st_info) == STB_LOCAL) continue;
      if (im->versym && (im->versym[i] & 0x8000)) continue; /* old, hidden version */
      if (strcmp(im->strtab + s->st_name, name)) continue;
      if (owner) *owner = im;
      if (type) *type = ELF64_ST_TYPE(s->st_info);
      return im->base + s->st_value;
    }
  }
  return NULL;
}

void image_relocate(image* im) {
  void** cache = calloc(im->nsyms + 1, sizeof *cache); /* one answer per symbol */
  const Elf64_Rela* sets[2] = {im->rela, im->jmprel};
  size_t counts[2] = {im->nrela, im->njmprel};
  for (int s = 0; s < 2; ++s) for (size_t i = 0; i < counts[s]; ++i) {
    const Elf64_Rela* r = &sets[s][i];
    uint64_t* where = (uint64_t*)(im->base + r->r_offset);
    uint32_t type = (uint32_t)ELF64_R_TYPE(r->r_info), sym = (uint32_t)ELF64_R_SYM(r->r_info);
    if (r->r_offset + 8 > im->span) ldr_die("%s: relocation outside the image", im->name);
    if (type == R_X86_64_RELATIVE) { *where = (uint64_t)(im->base + r->r_addend); continue; }
    if (type != R_X86_64_64 && type != R_X86_64_GLOB_DAT && type != R_X86_64_JUMP_SLOT)
      ldr_die("%s: relocation type %u is not supported", im->name, type);
    if (sym >= im->nsyms) ldr_die("%s: bad symbol number %u", im->name, sym);
    if (!cache[sym]) {
      const Elf64_Sym* sy = &im->symtab[sym];
      cache[sym] = sy->st_shndx != SHN_UNDEF ? (void*)(im->base + sy->st_value) : import_bind(im, sym);
    }
    *where = (uint64_t)cache[sym] + (type == R_X86_64_64 ? (uint64_t)r->r_addend : 0);
  }
  free(cache);
}

void image_protect(image* im) {
  pp_range r[64], relro = {0, 0, 0};
  size_t n = 0, npages = im->span / LDR_PAGE;
  for (int i = 0; i < im->phnum; ++i) {
    const Elf64_Phdr* p = &im->phdr[i];
    pp_range x = {p->p_vaddr, p->p_vaddr + p->p_memsz,
                  (p->p_flags & PF_R ? PP_R : 0) | (p->p_flags & PF_W ? PP_W : 0) | (p->p_flags & PF_X ? PP_X : 0)};
    if (p->p_type == PT_LOAD) r[n++] = x;
    if (p->p_type == PT_GNU_RELRO) relro = x;
  }
  uint8_t* prot = malloc(npages);
  if (pp_compute(r, n, &relro, LDR_PAGE, prot, npages))
    ldr_die("%s: a %u KB page would need write and execute together", im->name, LDR_PAGE / 1024);
  for (size_t i = 0, j; i < npages; i = j) {
    for (j = i; j < npages && prot[j] == prot[i]; ++j) {}
    if (plat_protect(im->base + i * LDR_PAGE, (j - i) * LDR_PAGE, prot[i]))
      ldr_die("%s: cannot set protection %d", im->name, prot[i]);
  }
  free(prot);
}

void image_run_init(image* im, int argc, char** argv, char** envp) {
  im->fini_ready = 1;
  if (im->init) im->init();
  for (size_t i = 0; i < im->ninit; ++i)
    if (im->init_array[i] && im->init_array[i] != (void*)-1) im->init_array[i](argc, argv, envp);
}

void image_run_fini(image* im) {
  if (!im->fini_ready) return;
  im->fini_ready = 0;
  for (size_t i = im->nfini; i-- > 0;) if (im->fini_array[i]) im->fini_array[i]();
  if (im->fini) im->fini();
}

image* image_from_addr(const void* p) {
  for (int i = 0; i < g_nimages; ++i)
    if ((const uint8_t*)p >= g_images[i].base && (const uint8_t*)p < g_images[i].base + g_images[i].span)
      return &g_images[i];
  return NULL;
}

const Elf64_Sym* image_nearest(const image* im, const void* p) {
  uint64_t off = (uint64_t)((const uint8_t*)p - im->base);
  for (uint32_t i = 1; i < im->nsyms; ++i) {
    const Elf64_Sym* s = &im->symtab[i];
    if (s->st_shndx != SHN_UNDEF && s->st_value <= off && off < s->st_value + (s->st_size ? s->st_size : 1)) return s;
  }
  return NULL;
}
