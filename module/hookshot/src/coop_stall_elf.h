// SPDX-License-Identifier: GPL-3.0-or-later
// The stall watch's way to the runtime's own thread dump (host/hos_thread.c hos_thread_dump: every guest thread's name,
// registers and guest frame chain). Longshot does not export it, but its executable keeps a full .symtab: the function's
// address in the file, read here in small pieces (the game's .symtab is 12 MB, its .strtab 9 MB), plus the executable's
// load bias. Linux, 64-bit little-endian ELF only; 0 whenever anything does not fit (the dump goes on without it).
// Tests: tests/hookshot/stall_watch_test.cpp. Credit: ChaoticSPARTAN1.
#ifndef COOP_STALL_ELF_H
#define COOP_STALL_ELF_H

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

#if defined(__linux__)
#include <elf.h>
#endif

namespace CoopStallElf {

#if defined(__linux__)
namespace detail {
inline bool ReadAt(std::FILE* f, std::uint64_t off, void* out, std::size_t n) {
    return fseeko(f, static_cast<off_t>(off), SEEK_SET) == 0 && std::fread(out, 1, n, f) == n;
}
}   // namespace detail

// The file offset-free value (st_value) of the defined function `name` in the ELF file's .symtab, or 0
inline std::uint64_t FindFunction(const char* path, const char* name) {
    std::FILE* f = std::fopen(path, "rb");
    if (f == nullptr) return 0;
    std::uint64_t found = 0;
    Elf64_Ehdr eh{};
    std::vector<Elf64_Shdr> sh;
    if (detail::ReadAt(f, 0, &eh, sizeof eh) && std::memcmp(eh.e_ident, ELFMAG, SELFMAG) == 0 &&
        eh.e_ident[EI_CLASS] == ELFCLASS64 && eh.e_ident[EI_DATA] == ELFDATA2LSB && eh.e_shentsize == sizeof(Elf64_Shdr) &&
        eh.e_shnum > 0 && eh.e_shnum < 4096) {
        sh.resize(eh.e_shnum);
        if (!detail::ReadAt(f, eh.e_shoff, sh.data(), sh.size() * sizeof(Elf64_Shdr))) sh.clear();
    }
    const Elf64_Shdr* sym = nullptr;
    for (const Elf64_Shdr& s : sh)
        if (s.sh_type == SHT_SYMTAB && s.sh_entsize == sizeof(Elf64_Sym) && s.sh_link < sh.size()) sym = &s;
    if (sym != nullptr) {
        const Elf64_Shdr& str = sh[sym->sh_link];
        // 1: where "name\0" is in .strtab, read in pieces that overlap by the name's length. Every place counts: the
        // linker shares string tails (a symbol's name may be the end of a longer one, "_GLOBAL__sub_I_<name>")
        const std::string want = std::string(name) + std::string(1, '\0');
        std::vector<char> buf(1 << 16);
        std::vector<std::uint64_t> offs;
        for (std::uint64_t at = 0; at < str.sh_size && offs.size() < 64;) {
            const std::size_t n = static_cast<std::size_t>(std::min<std::uint64_t>(buf.size(), str.sh_size - at));
            if (!detail::ReadAt(f, str.sh_offset + at, buf.data(), n)) break;
            const std::string_view piece(buf.data(), n);
            for (std::size_t hit = piece.find(want); hit != std::string_view::npos; hit = piece.find(want, hit + 1))
                if (offs.empty() || offs.back() != at + hit) offs.push_back(at + hit);
            if (at + n >= str.sh_size || n <= want.size()) break;
            at += n - want.size();
        }
        // 2: the defined function with that name
        if (!offs.empty()) {
            std::vector<Elf64_Sym> syms(4096);
            const std::uint64_t count = sym->sh_size / sizeof(Elf64_Sym);
            for (std::uint64_t i = 0; i < count && found == 0;) {
                const std::size_t n = static_cast<std::size_t>(std::min<std::uint64_t>(syms.size(), count - i));
                if (!detail::ReadAt(f, sym->sh_offset + i * sizeof(Elf64_Sym), syms.data(), n * sizeof(Elf64_Sym))) break;
                for (std::size_t k = 0; k < n; ++k)
                    if (std::find(offs.begin(), offs.end(), syms[k].st_name) != offs.end() && ELF64_ST_TYPE(syms[k].st_info) == STT_FUNC &&
                        syms[k].st_shndx != SHN_UNDEF && syms[k].st_value != 0 && syms[k].st_size != 0) {
                        found = syms[k].st_value;
                        break;
                    }
                i += n;
            }
        }
    }
    std::fclose(f);
    return found;
}
#else
inline std::uint64_t FindFunction(const char*, const char*) { return 0; }
#endif

} // namespace CoopStallElf

#endif
