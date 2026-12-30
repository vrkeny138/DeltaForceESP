// Memory.hpp — 进程内存读取（外部只读）
// 默认用 ReadProcessMemory(RPM)。三角洲被 ACE 内核保护时 RPM 会被拦（已实测），
// 此时切到 kDriver，通过只读驱动 DfReader.sys 读取。接口不变。
#ifndef NOMINMAX
#define NOMINMAX
#endif
#pragma once
#include <windows.h>
#include <cstdint>
#include <vector>
#include <string>
#include <cstring>
#include <cctype>
#include <cstdio>
#include <TlHelp32.h>

// ---- 与 driver/DfReader.c 约定的 IOCTL 与请求结构 ----
#ifndef IOCTL_DH_READ
#define IOCTL_DH_READ CTL_CODE(FILE_DEVICE_UNKNOWN, 0x800, METHOD_BUFFERED, FILE_ANY_ACCESS)
#endif
#pragma pack(push, 1)
struct DhReadRequest {
    uint64_t Pid;       // 目标进程 PID
    uint64_t Address;   // 目标进程内虚拟地址
    uint32_t Size;      // 要读的字节数
    uint32_t Reserved;
};
#pragma pack(pop)

enum class ReaderKind {
    kUserRpm,   // 用户态 ReadProcessMemory（未加保护/其它游戏可用）
    kDriver     // 通过读驱动 DfReader.sys 读取（三角洲用这个）
};

class Memory {
public:
    // 按进程名附加（取第一个匹配进程）。失败返回 false。
    bool AttachByName(const std::wstring& procName) {
        hProc_ = nullptr;
        pid_ = FindProcess(procName);
        if (!pid_) return false;
        hProc_ = OpenProcess(PROCESS_ALL_ACCESS, FALSE, pid_);
        if (!hProc_) hProc_ = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, pid_);
        base_ = GetModuleBase(procName);
        attached_ = (pid_ != 0);
        return attached_;
    }

    bool attached() const { return attached_; }
    uint32_t pid()   const { return pid_; }
    uintptr_t base() const { return base_; }

    void SetReaderKind(ReaderKind k) { kind_ = k; }

    // 打开读驱动设备（惰性，切到 kDriver 时调用）
    bool OpenDriver(const std::wstring& devicePath = L"\\\\.\\DfReader") {
        if (hDriver_ && hDriver_ != INVALID_HANDLE_VALUE) return true;
        hDriver_ = CreateFileW(devicePath.c_str(), GENERIC_READ | GENERIC_WRITE,
                               FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                               OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        driverOk_ = (hDriver_ != INVALID_HANDLE_VALUE);
        return driverOk_;
    }

    // ---------- 基础读 ----------
    bool ReadRaw(void* dest, size_t size, uintptr_t addr) {
        if (!attached_ || !addr) return false;
        if (kind_ == ReaderKind::kDriver) return ReadViaDriver(dest, size, addr);

        SIZE_T got = 0;
        return ReadProcessMemory(hProc_, (LPCVOID)addr, dest, size, &got) && got == size;
    }

    template <typename T>
    T Read(uintptr_t addr) {
        T v{};
        ReadRaw(&v, sizeof(T), addr);
        return v;
    }

    // 指针链：从 addr 开始，依次读 [cur + offset] 并跟随，返回最终指针/值。
    uintptr_t ReadPtr(uintptr_t addr, const std::vector<uintptr_t>& offsets) {
        uintptr_t cur = addr;
        for (uintptr_t off : offsets) {
            if (!cur) return 0;
            cur = Read<uintptr_t>(cur + off);
        }
        return cur;
    }

    uintptr_t ReadPtrObj(uintptr_t addr, const std::vector<uintptr_t>& offsets) {
        return ReadPtr(addr, offsets);
    }

    // 读一块内存到 vector（批量读，减少 IOCTL 次数，效率更高）
    bool ReadBlock(std::vector<uint8_t>& out, uintptr_t addr, size_t size) {
        out.assign(size, 0);
        return ReadRaw(out.data(), size, addr);
    }

    // ---------- AOB 模式扫描（在 [start, start+size) 范围内找 pattern） ----------
    // pattern 形如 "48 8B 35 ? ? ? ? EB ?"，'?' 为通配。返回所有命中地址。
    bool ScanRange(std::vector<uintptr_t>& hits, uintptr_t start, size_t size,
                   const std::string& pattern, size_t maxHits = 64) {
        hits.clear();
        if (!size) return false;

        // 解析 pattern
        std::vector<int> pat; // -1 = 通配，否则字节值
        {
            const char* p = pattern.c_str();
            while (*p) {
                if (*p == '?') { pat.push_back(-1); }
                else if (isxdigit((unsigned char)*p) && isxdigit((unsigned char)p[1])) {
                    int v = 0;
                    sscanf(p, "%02x", &v);
                    pat.push_back(v);
                    p++; // 跳过第二个 hex 字符
                }
                p++;
            }
        }
        if (pat.empty()) return false;
        const size_t ps = pat.size();

        // 分块读取（每块 1MB，重叠 ps-1 字节防止跨块漏匹配）
        const size_t CHUNK = 1024 * 1024;
        std::vector<uint8_t> buf;
        for (size_t off = 0; off < size; ) {
            size_t want = (size - off < CHUNK + ps) ? (size - off) : (CHUNK + ps);
            if (!ReadBlock(buf, start + off, want)) { off += CHUNK; continue; }
            size_t usable = (off + want <= size) ? want : (size - off);
            for (size_t j = 0; j + ps <= usable; ++j) {
                bool m = true;
                for (size_t k = 0; k < ps; ++k) {
                    if (pat[k] >= 0 && buf[j + k] != (uint8_t)pat[k]) { m = false; break; }
                }
                if (m) {
                    hits.push_back(start + off + j);
                    if (hits.size() >= maxHits) return true;
                }
            }
            off += CHUNK;
        }
        return true;
    }

    // 取模块 .text 段范围（读 PE 头）。失败返回 false。
    bool GetTextSection(uintptr_t& outStart, size_t& outSize) {
        IMAGE_DOS_HEADER dos{};
        if (!ReadRaw(&dos, sizeof(dos), base_)) return false;
        if (dos.e_magic != IMAGE_DOS_SIGNATURE) return false;

        uintptr_t nt = base_ + dos.e_lfanew;
        IMAGE_NT_HEADERS64 ntd{};
        if (!ReadRaw(&ntd, sizeof(ntd), nt)) return false;
        if (ntd.Signature != IMAGE_NT_SIGNATURE) return false;

        // 第一个 section 通常是 .text
        uintptr_t secStart = nt + offsetof(IMAGE_NT_HEADERS64, OptionalHeader)
                           + ntd.FileHeader.SizeOfOptionalHeader;
        IMAGE_SECTION_HEADER sec{};
        if (!ReadRaw(&sec, sizeof(sec), secStart)) return false;
        // 跳过非 .text（按名字找）
        for (int i = 0; i < ntd.FileHeader.NumberOfSections; ++i) {
            if (!ReadRaw(&sec, sizeof(sec), secStart + i * sizeof(IMAGE_SECTION_HEADER))) break;
            char name[9] = {};
            memcpy(name, sec.Name, 8);
            if (strcmp(name, ".text") == 0) {
                outStart = base_ + sec.VirtualAddress;
                outSize  = sec.Misc.VirtualSize;
                return true;
            }
        }
        // 找不到就用第一个段
        outStart = base_ + sec.VirtualAddress;
        outSize  = sec.Misc.VirtualSize;
        return outSize != 0;
    }

private:
    // ---- 通过驱动读取（METHOD_BUFFERED：请求头 + 数据区）----
    bool ReadViaDriver(void* dest, size_t size, uintptr_t addr) {
        if (!OpenDriver()) return false;

        // 缓冲区 = 请求头 + 数据区
        std::vector<uint8_t> buf(sizeof(DhReadRequest) + size, 0);
        DhReadRequest* req = (DhReadRequest*)buf.data();
        req->Pid = pid_;
        req->Address = addr;
        req->Size = (uint32_t)size;
        req->Reserved = 0;

        DWORD returned = 0;
        BOOL ok = DeviceIoControl(hDriver_, IOCTL_DH_READ,
                                  buf.data(), (DWORD)buf.size(),
                                  buf.data(), (DWORD)buf.size(),
                                  &returned, nullptr);
        if (!ok || returned <= sizeof(DhReadRequest)) return false;

        // 数据在 请求头之后
        size_t got = returned - sizeof(DhReadRequest);
        if (got > size) got = size;
        memcpy(dest, buf.data() + sizeof(DhReadRequest), got);
        return got == size;
    }

    static uint32_t FindProcess(const std::wstring& name) {
        HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (snap == INVALID_HANDLE_VALUE) return 0;
        PROCESSENTRY32W pe{ sizeof(pe) };
        uint32_t pid = 0;
        if (Process32FirstW(snap, &pe)) {
            do {
                if (_wcsicmp(pe.szExeFile, name.c_str()) == 0) { pid = pe.th32ProcessID; break; }
            } while (Process32NextW(snap, &pe));
        }
        CloseHandle(snap);
        return pid;
    }

    uintptr_t GetModuleBase(const std::wstring& modName) {
        uintptr_t base = 0;
        HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid_);
        if (snap == INVALID_HANDLE_VALUE) return 0;
        MODULEENTRY32W me{ sizeof(me) };
        if (Module32FirstW(snap, &me)) {
            do {
                if (_wcsicmp(me.szModule, modName.c_str()) == 0) { base = (uintptr_t)me.modBaseAddr; break; }
            } while (Module32NextW(snap, &me));
        }
        CloseHandle(snap);
        return base;
    }

    HANDLE    hProc_ = nullptr;
    HANDLE    hDriver_ = nullptr;
    bool      driverOk_ = false;
    uint32_t  pid_ = 0;
    uintptr_t base_ = 0;
    bool      attached_ = false;
    ReaderKind kind_ = ReaderKind::kUserRpm;
};