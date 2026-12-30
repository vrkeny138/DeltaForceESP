// RpmTest.cpp — 纯用户态 ReadProcessMemory 可行性测试（不用驱动）
// 目的：确认 ACE 是否真的挡死用户态读。若这里能读成功，外挂可纯用户态、免签名。
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <tlhelp32.h>
#include <psapi.h>
#include <cstdio>
#include <cstdint>

static const wchar_t* kProc = L"DeltaForceClient-Win64-Shipping.exe";

int main() {
    SetConsoleOutputCP(CP_UTF8);
    printf("==== 纯用户态 RPM 读取测试 ====\n\n");

    // 1) 找进程
    DWORD pid = 0;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    PROCESSENTRY32W pe{ sizeof(pe) };
    if (Process32FirstW(snap, &pe)) {
        do { if (_wcsicmp(pe.szExeFile, kProc) == 0) { pid = pe.th32ProcessID; break; } }
        while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
    if (!pid) { printf("[!] 未找到游戏进程，请先启动游戏。\n"); return 1; }
    printf("[*] PID=%u\n", pid);

    // 2) 打开进程（用户态句柄）
    HANDLE h = OpenProcess(PROCESS_VM_READ | PROCESS_QUERY_INFORMATION | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) { printf("[!] OpenProcess 失败 err=%u\n", GetLastError()); return 1; }
    printf("[*] OpenProcess OK\n");

    // 3) 用 psapi 拿模块基址（这条走内核 loader 数据，不一定被 ACE 挡）
    HMODULE mods[1024]; DWORD cb = 0;
    BOOL enumOk = EnumProcessModulesEx(h, mods, sizeof(mods), &cb, LIST_MODULES_ALL);
    printf("[*] EnumProcessModulesEx: %s (err=%u)\n", enumOk ? "OK" : "FAIL", GetLastError());
    uintptr_t base = 0;
    if (enumOk && cb >= sizeof(HMODULE)) {
        base = (uintptr_t)mods[0];
        char name[MAX_PATH] = {};
        GetModuleBaseNameA(h, mods[0], name, MAX_PATH);
        printf("[*] 模块基址=0x%llX (%s)\n", (unsigned long long)base, name);
    }

    // 4) 关键测试：RPM 读基址处 DOS 头（应为 "MZ"）
    auto tryRead = [&](uintptr_t addr, const char* label) -> bool {
        char buf[64] = {};
        SIZE_T got = 0;
        BOOL ok = ReadProcessMemory(h, (LPCVOID)addr, buf, 16, &got);
        printf("    RPM %-28s addr=0x%llX -> %s (got=%u err=%u) first4=%.4s\n",
               label, (unsigned long long)addr, ok ? "OK" : "FAIL", (unsigned)got, GetLastError(), buf);
        return ok && got == 16;
    };

    bool any = false;
    if (base) any |= tryRead(base, "module base (DOS MZ)");
    // 5) NtQueryInformationProcess 拿 PEB，再 RPM 读 PEB
    typedef LONG NTSTATUS; typedef NTSTATUS(*NtQIP)(HANDLE, int, PVOID, ULONG, PULONG);
    static NtQIP NtQ = (NtQIP)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQueryInformationProcess");
    if (NtQ) {
        struct { PVOID r1; PVOID PebBase; PVOID r3; } pbi{};
        ULONG rl = 0;
        if (NtQ(h, 0, &pbi, sizeof(pbi), &rl) == 0 && pbi.PebBase) {
            printf("[*] PebBaseAddress=0x%llX\n", (unsigned long long)(uintptr_t)pbi.PebBase);
            any |= tryRead((uintptr_t)pbi.PebBase, "PEB");
        } else {
            printf("[*] NtQueryInformationProcess(PEB) fail err=%u\n", GetLastError());
        }
    }
    // 6) 直接读默认映像基址（若 ASLR 没重定位）
    any |= tryRead(0x140000000, "default image base 0x140000000");

    printf("\n==== 结论 ====\n");
    if (any) printf("用户态 RPM **可以读** —— 外挂可纯用户态、无需内核驱动/签名！\n");
    else     printf("用户态 RPM **全失败** —— ACE 挡死，仍需内核驱动（要签名）。\n");
    return any ? 0 : 2;
}