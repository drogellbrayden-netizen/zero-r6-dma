#pragma once
#include <cstdint>
#include <vector>
#include <string>
#include <optional>
#include <sstream>
#include "../dependencies/dmalib/vmmdll.h"

// ================================================================
//  IDA-style pattern scanner — auto-discovers at runtime:
//    1. GameManager static offset  (GAMEMANAGER_STATIC)
//    2. XOR decryption key          (g_xor_key)
//    3. ROL rotation bits           (g_rol_bits)
//
//  Reads .text section via MemProcFS scatter reads.
//  Anchors on the XOR+ROL instruction sequence around the known
//  GameManager access pattern.
//
//  Pattern (x64 assembly bytes):
//    48 8B 05 ?? ?? ?? ??   — mov rax, [rip + disp32]   ← static load
//    48 33 05 ?? ?? ?? ??   — xor rax, [rip + disp32]   ← XOR key
//    48 C1 C0 ??            — rol rax, imm8              ← ROL bits
// ================================================================

struct scan_result_t {
    uint64_t static_offset = 0;
    uint64_t xor_key       = 0;
    int      rol_bits      = 0;
    bool     valid         = false;
};

class c_sigscan
{
public:
    // Run full auto-discovery; patches decryption::g_xor_key / g_rol_bits
    // and offsets::GAMEMANAGER_STATIC (via returned result).
    static scan_result_t run(VMM_HANDLE vmm, DWORD pid, uint64_t module_base, uint64_t module_size);

private:
    // Parse an IDA-style pattern string ("48 8B ? ? ? ? ?") into bytes + mask
    struct pattern_t {
        std::vector<uint8_t> bytes;
        std::vector<bool>    mask;   // true = match, false = wildcard
    };

    static pattern_t parse_pattern(const std::string& pat);

    // Scatter-read a chunk of the .text section
    static std::vector<uint8_t> read_section(VMM_HANDLE vmm, DWORD pid,
                                              uint64_t base, size_t size);

    // Find first occurrence of pattern in buffer; returns offset or -1
    static ptrdiff_t find_pattern(const std::vector<uint8_t>& buf,
                                  const pattern_t& pat);

    // Extract the rip-relative disp32 and resolve absolute VA
    static uint64_t resolve_rip_rel(uint64_t instr_va, uint64_t module_base,
                                    const std::vector<uint8_t>& buf,
                                    ptrdiff_t disp_offset_in_buf,
                                    ptrdiff_t instr_len);

    // .text section bounds detection via PE header
    static bool get_text_section(VMM_HANDLE vmm, DWORD pid,
                                 uint64_t module_base,
                                 uint64_t& out_offset, uint64_t& out_size);
};

// ================================================================
//  IMPLEMENTATION
// ================================================================
inline c_sigscan::pattern_t c_sigscan::parse_pattern(const std::string& pat)
{
    pattern_t out;
    std::istringstream ss(pat);
    std::string token;
    while (ss >> token) {
        if (token == "?" || token == "??") {
            out.bytes.push_back(0x00);
            out.mask.push_back(false);
        } else {
            out.bytes.push_back(static_cast<uint8_t>(std::stoul(token, nullptr, 16)));
            out.mask.push_back(true);
        }
    }
    return out;
}

inline std::vector<uint8_t> c_sigscan::read_section(
    VMM_HANDLE vmm, DWORD pid, uint64_t base, size_t size)
{
    // Chunk into 4 MB scatter reads to stay within MemProcFS limits
    constexpr size_t CHUNK = 4 * 1024 * 1024;
    std::vector<uint8_t> buf(size, 0);

    for (size_t off = 0; off < size; off += CHUNK) {
        size_t to_read = std::min(CHUNK, size - off);
        DWORD bytes_read = 0;
        VMMDLL_MemReadEx(vmm, pid,
                         base + off,
                         buf.data() + off,
                         static_cast<DWORD>(to_read),
                         &bytes_read,
                         VMMDLL_FLAG_NOCACHE);
    }
    return buf;
}

inline ptrdiff_t c_sigscan::find_pattern(const std::vector<uint8_t>& buf,
                                          const pattern_t& pat)
{
    if (pat.bytes.empty() || buf.size() < pat.bytes.size())
        return -1;

    const size_t len = pat.bytes.size();
    for (size_t i = 0; i <= buf.size() - len; ++i) {
        bool match = true;
        for (size_t j = 0; j < len; ++j) {
            if (pat.mask[j] && buf[i + j] != pat.bytes[j]) {
                match = false;
                break;
            }
        }
        if (match) return static_cast<ptrdiff_t>(i);
    }
    return -1;
}

inline uint64_t c_sigscan::resolve_rip_rel(
    uint64_t instr_va, uint64_t /*module_base*/,
    const std::vector<uint8_t>& buf,
    ptrdiff_t disp_offset_in_buf,
    ptrdiff_t instr_len)
{
    // Read 4-byte signed displacement
    int32_t disp = 0;
    std::memcpy(&disp, buf.data() + disp_offset_in_buf, 4);
    // rip = VA of next instruction
    uint64_t rip = instr_va + static_cast<uint64_t>(instr_len);
    return rip + static_cast<uint64_t>(static_cast<int64_t>(disp));
}

inline bool c_sigscan::get_text_section(
    VMM_HANDLE vmm, DWORD pid, uint64_t module_base,
    uint64_t& out_offset, uint64_t& out_size)
{
    // Read DOS header → e_lfanew
    uint8_t dos[0x40] = {};
    DWORD br = 0;
    VMMDLL_MemReadEx(vmm, pid, module_base, dos, sizeof(dos), &br, VMMDLL_FLAG_NOCACHE);
    int32_t e_lfanew = 0;
    std::memcpy(&e_lfanew, dos + 0x3C, 4);

    // Read PE header
    uint8_t pe[0x200] = {};
    VMMDLL_MemReadEx(vmm, pid, module_base + e_lfanew, pe, sizeof(pe), &br, VMMDLL_FLAG_NOCACHE);

    // SizeOfOptionalHeader (at offset 0x14 in COFF)
    uint16_t opt_size = 0;
    std::memcpy(&opt_size, pe + 0x14, 2);

    // Section table starts after COFF header (0x18) + optional header
    uint32_t sec_table_off = 0x18 + opt_size;

    uint16_t num_sections = 0;
    std::memcpy(&num_sections, pe + 0x06, 2);

    // Each section header is 40 bytes
    for (uint16_t i = 0; i < num_sections && sec_table_off + i * 40 + 40 <= sizeof(pe); ++i) {
        const uint8_t* sec = pe + sec_table_off + i * 40;
        char name[9] = {};
        std::memcpy(name, sec, 8);
        if (std::string(name) == ".text") {
            uint32_t vsize = 0, vaddr = 0;
            std::memcpy(&vsize, sec + 16, 4);
            std::memcpy(&vaddr, sec + 12, 4);
            out_offset = vaddr;
            out_size   = vsize;
            return true;
        }
    }
    return false;
}

inline scan_result_t c_sigscan::run(
    VMM_HANDLE vmm, DWORD pid, uint64_t module_base, uint64_t /*module_size*/)
{
    scan_result_t result{};

    uint64_t text_off = 0, text_size = 0;
    if (!get_text_section(vmm, pid, module_base, text_off, text_size))
        return result;

    // Cap read to 64 MB to avoid huge alloc on massive executables
    constexpr uint64_t MAX_READ = 64ULL * 1024 * 1024;
    if (text_size > MAX_READ) text_size = MAX_READ;

    auto buf = read_section(vmm, pid, module_base + text_off, static_cast<size_t>(text_size));
    if (buf.empty()) return result;

    // ---- Pattern: MOV RAX,[rip+??]  XOR RAX,[rip+??]  ROL RAX,?? ----
    // 48 8B 05 ?? ?? ?? ??   (7 bytes)
    // 48 33 05 ?? ?? ?? ??   (7 bytes, immediately follows)
    // 48 C1 C0 ??            (4 bytes, immediately follows)
    const pattern_t pat = parse_pattern(
        "48 8B 05 ?? ?? ?? ?? "
        "48 33 05 ?? ?? ?? ?? "
        "48 C1 C0 ??");

    ptrdiff_t pos = find_pattern(buf, pat);
    if (pos < 0) return result;

    // VA of the MOV instruction
    uint64_t mov_va  = module_base + text_off + static_cast<uint64_t>(pos);
    // VA of the XOR instruction (7 bytes after MOV)
    uint64_t xor_va  = mov_va + 7;
    // VA of the ROL instruction (14 bytes after MOV)
    uint64_t rol_va  = mov_va + 14;

    // Resolve the static pointer address (the address the MOV reads from)
    uint64_t static_ptr_va = resolve_rip_rel(mov_va, module_base, buf,
                                              pos + 3, 7);
    // Resolve the XOR key address (the address the XOR reads from)
    uint64_t xor_key_va    = resolve_rip_rel(xor_va, module_base, buf,
                                              pos + 10, 7);
    (void)rol_va;

    // ROL imm8 is the last byte of the pattern
    uint8_t rol_bits = buf[pos + 17];

    // Read the actual XOR key from game memory
    uint64_t xor_key = 0;
    DWORD br = 0;
    VMMDLL_MemReadEx(vmm, pid, xor_key_va, reinterpret_cast<PBYTE>(&xor_key),
                     8, &br, VMMDLL_FLAG_NOCACHE);

    // xor_key == 0 is definitely bad (means no encryption or bad read).
    // rol_bits == 0 is VALID — ROL 0 is a no-op, some builds skip rotation.
    // We only reject zero xor_key.
    if (xor_key == 0) return result;

    // Sanity: static pointer VA must be above module_base and within
    // a plausible range (not some garbage rip-relative resolve).
    if (static_ptr_va <= module_base || static_ptr_va - module_base > 0x0FFFFFFF)
        return result;

    result.static_offset = static_ptr_va - module_base;
    result.xor_key       = xor_key;
    result.rol_bits      = static_cast<int>(rol_bits);
    result.valid         = true;

    // Patch runtime decryption globals
    decryption::g_xor_key  = xor_key;
    decryption::g_rol_bits = rol_bits;

    return result;
}

// Note: c_sigscan has only static methods; no global instance is needed.
