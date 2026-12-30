// RpmTest2.cpp — 第二轮用户态读尝试：换多种机制找 ACE 的漏网入口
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
    printf("==== 第二轮用户态读尝试 ====\n\n");

    DWORD pid = 0;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    PROCESSENTRY32W pe{ sizeof(pe) };
    if (Process32FirstW(snap, &pe)) { do { if (_wcsicmp(pe.szExeFile,kProc)==0){pid=pe.th32ProcessID;break;} } while (Process32NextW(snap,&pe)); }
    CloseHandle(snap);
    if (!pid) { printf("[!] 无游戏进程\n"); return 1; }
    printf("[*] PID=%u\n", pid);

    // 方法A: Toolhelp 模块快照拿基址（与 psapi 不同的机制）
    uintptr_t base = 0;
    HANDLE msnap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
    if (msnap != INVALID_HANDLE_VALUE) {
        MODULEENTRY32W me{ sizeof(me) };
        if (Module32FirstW(msnap, &me)) {
            do { if (_wcsicmp(me.szModule, kProc)==0 || _wcsicmp(me.szModule, L"DeltaForceClient-Win64-Shipping.exe")==0) { base=(uintptr_t)me.modBaseAddr; break; } } while (Module32NextW(msnap,&me));
        }
        CloseHandle(msnap);
    }
    printf("[A] Toolhelp 模块快照基址: %s (0x%llX)\n", base?"OK":"FAIL(可能err=%u)", (unsigned long long)base, GetLastError());

    // 方法B: PROCESS_ALL_ACCESS 句柄
    HANDLE hAll = OpenProcess(PROCESS_ALL_ACCESS, FALSE, pid);
    printf("[B] OpenProcess(ALL_ACCESS): %s (err=%u)\n", hAll?"OK":"FAIL", GetLastError());

    // 方法C: 原生 NtReadVirtualMemory（绕过 kernel32 RPM 包装）
    typedef LONG NTSTATUS;
    typedef NTSTATUS(*NtRVM)(HANDLE, PVOID, PVOID, SIZE_T, PSIZE_T);
    static NtRVM NtR = (NtRVM)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtReadVirtualMemory");
    auto ntRead = [&](HANDLE h, uintptr_t addr)->bool {
        if (!NtR || !h) return false;
        char buf[16]={}; SIZE_T got=0;
        NTSTATUS st = NtR(h, (PVOID)addr, buf, 16, &got);
        printf("    NtReadVirtualMemory addr=0x%llX -> st=0x%08X got=%u %.4s\n",
               (unsigned long long)addr,(unsigned)st,(unsigned)got,buf);
        return st==0 && got==16;
    };
    auto rpm = [&](HANDLE h, uintptr_t addr)->bool {
        if (!h) return false;
        char buf[16]={}; SIZE_T got=0;
        BOOL ok = ReadProcessMemory(h,(LPCVOID)addr,buf,16,&got);
        printf("    RPM(ALL_ACCESS) addr=0x%llX -> %s err=%u %.4s\n",(unsigned long long)addr,ok?"OK":"FAIL",GetLastError(),buf);
        return ok&&got==16;
    };

    uintptr_t cand = base ? base : 0x140000000;
    bool any=false;
    printf("--- 用候选地址 0x%llX 试读 ---\n",(unsigned long long)cand);
    any |= ntRead(hAll, cand);
    any |= rpm(hAll, cand);
    if (hAll) CloseHandle(hAll);

    // 方法D: 即使没基址，试读几个固定系统/堆地址看是否全拒
    printf("--- 固定地址试探 ---\n");
    HANDLE h2 = OpenProcess(PROCESS_VM_READ, FALSE, pid);
    any |= ntRead(h2, 0x140000000);
    if (h2) CloseHandle(h2);

    printf("\n==== 结论 ====\n");
    if (any) printf("存在可用的用户态读入口！\n");
    else     printf("所有用户态读法全失败 —— ACE 彻底挡死，必须内核驱动。\n");
    return any?0:2;
}