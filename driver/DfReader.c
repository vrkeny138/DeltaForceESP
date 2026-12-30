/*
 * DfReader.c — 最小只读内核驱动（过 ACE 用）
 *
 * 作用：替外部透视进程读取"目标游戏进程"的用户态内存。
 *       ACE 会拦普通 ReadProcessMemory，但内核里的 MmCopyVirtualMemory 能读。
 *
 * 用法（用户态）：
 *   1. CreateFile(L"\\\\.\\DfReader") 打开设备
 *   2. DeviceIoControl(hDev, IOCTL_DH_READ, &req{pid,addr,size}, ..., outBuf, ...)
 *      outBuf 里返回读到的数据。
 *
 * 编译：需要 Windows Driver Kit (WDK)。可用 Visual Studio 建"Kernel Mode Driver"项目，
 *       或参考 driver/README.md。
 *
 * ⚠️ 这是"只读"驱动：只提供读，不提供写，特征最小、最隐蔽。
 */

#include <ntifs.h>

#define DEVICE_NAME  L"DfReader"
#define LINK_NAME    L"\\DosDevices\\DfReader"

// IOCTL：读请求。请求头 + 数据 走 METHOD_BUFFERED。
#define IOCTL_DH_READ \
    CTL_CODE(FILE_DEVICE_UNKNOWN, 0x800, METHOD_BUFFERED, FILE_ANY_ACCESS)

// 读请求结构（放在缓冲区头部，数据紧随其后）
typedef struct _DH_READ_REQUEST {
    ULONG64 Pid;       // 目标进程 PID
    ULONG64 Address;   // 目标进程内虚拟地址
    ULONG   Size;      // 要读的字节数
    ULONG   Reserved;
} DH_READ_REQUEST;

static UNICODE_STRING devName, linkName;
static DEVICE_OBJECT* devObj = NULL;

// MmCopyVirtualMemory 未在公共 WDK 头中声明；它是 ntoskrnl 导出的内核函数，手动声明。
extern "C" NTSTATUS MmCopyVirtualMemory(
    PEPROCESS SourceProcess,
    PVOID SourceAddress,
    PEPROCESS TargetProcess,
    PVOID TargetAddress,
    SIZE_T BufferSize,
    KPROCESSOR_MODE PreviousMode,
    PSIZE_T ReturnSize);

// 由 PID 拿 EPROCESS
static PEPROCESS PidToEprocess(ULONG64 pid) {
    PEPROCESS epp = NULL;
    if (NT_SUCCESS(PsLookupProcessByProcessId((HANDLE)pid, &epp)))
        return epp;
    return NULL;
}

// 从目标进程虚拟地址读 Size 字节到 dest（内核缓冲）
static NTSTATUS ReadTargetMemory(ULONG64 pid, ULONG64 addr, void* dest, ULONG size) {
    PEPROCESS target = PidToEprocess(pid);
    if (!target) return STATUS_INVALID_PARAMETER;

    KAPC_STATE apc;
    NTSTATUS st = STATUS_SUCCESS;
    SIZE_T returned = 0;

    // 附着到目标进程上下文，再读它自己的用户地址到内核缓冲
    KeStackAttachProcess(target, &apc);
    st = MmCopyVirtualMemory(
        target,               // 源进程
        (PVOID)addr,          // 源地址（目标进程内）
        PsGetCurrentProcess(),// 目标=当前（系统/驱动）
        dest,                 // 目标缓冲
        size,
        KernelMode,
        &returned);
    KeUnstackDetachProcess(&apc);

    ObDereferenceObject(target);
    return NT_SUCCESS(st) ? STATUS_SUCCESS : st;
}

// IRP_MJ_DEVICE_CONTROL
static NTSTATUS OnDeviceControl(DEVICE_OBJECT* dev, IRP* irp) {
    IO_STACK_LOCATION* stack = IoGetCurrentIrpStackLocation(irp);
    ULONG ctl = stack->Parameters.DeviceIoControl.IoControlCode;
    if (ctl != IOCTL_DH_READ) {
        irp->IoStatus.Status = STATUS_INVALID_DEVICE_REQUEST;
        irp->IoStatus.Information = 0;
        IoCompleteRequest(irp, IO_NO_INCREMENT);
        return STATUS_INVALID_DEVICE_REQUEST;
    }

    // SYSTEM_BUFFER 里：前面是请求头，后面是返回数据区
    char* buf = (char*)irp->AssociatedIrp.SystemBuffer;
    ULONG inLen  = stack->Parameters.DeviceIoControl.InputBufferLength;
    ULONG outLen = stack->Parameters.DeviceIoControl.OutputBufferLength;

    if (inLen < sizeof(DH_READ_REQUEST)) {
        irp->IoStatus.Status = STATUS_BUFFER_TOO_SMALL;
        irp->IoStatus.Information = 0;
        IoCompleteRequest(irp, IO_NO_INCREMENT);
        return STATUS_BUFFER_TOO_SMALL;
    }

    DH_READ_REQUEST* req = (DH_READ_REQUEST*)buf;
    char* outData = buf + sizeof(DH_READ_REQUEST);
    ULONG dataSpace = outLen - sizeof(DH_READ_REQUEST);
    ULONG toRead = (req->Size < dataSpace) ? req->Size : dataSpace;

    // 先清零返回区，读失败时用户态能看到全 0
    RtlZeroMemory(outData, dataSpace);

    NTSTATUS st = ReadTargetMemory(req->Pid, req->Address, outData, toRead);

    irp->IoStatus.Status = st;
    irp->IoStatus.Information = NT_SUCCESS(st) ? (sizeof(DH_READ_REQUEST) + toRead) : 0;
    IoCompleteRequest(irp, IO_NO_INCREMENT);
    return st;
}

static NTSTATUS OnCreate(DEVICE_OBJECT* dev, IRP* irp) {
    irp->IoStatus.Status = STATUS_SUCCESS;
    irp->IoStatus.Information = 0;
    IoCompleteRequest(irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

static NTSTATUS OnClose(DEVICE_OBJECT* dev, IRP* irp) {
    irp->IoStatus.Status = STATUS_SUCCESS;
    irp->IoStatus.Information = 0;
    IoCompleteRequest(irp, IO_NO_INCREMENT);
    return STATUS_SUCCESS;
}

static void OnUnload(DRIVER_OBJECT* drv) {
    if (devObj) IoDeleteDevice(devObj);
    IoDeleteSymbolicLink(&linkName);
    DbgPrint("[DfReader] unloaded\n");
}

extern "C" NTSTATUS DriverEntry(DRIVER_OBJECT* drv, UNICODE_STRING* regPath) {
    UNREFERENCED_PARAMETER(regPath);

    RtlInitUnicodeString(&devName,  L"\\Device\\DfReader");
    RtlInitUnicodeString(&linkName, LINK_NAME);

    NTSTATUS st = IoCreateSymbolicLink(&linkName, &devName);
    if (!NT_SUCCESS(st)) return st;

    st = IoCreateDevice(drv, 0, &devName, FILE_DEVICE_UNKNOWN,
                        FILE_DEVICE_SECURE_OPEN, FALSE, &devObj);
    if (!NT_SUCCESS(st)) {
        IoDeleteSymbolicLink(&linkName);
        return st;
    }

    drv->MajorFunction[IRP_MJ_CREATE]         = OnCreate;
    drv->MajorFunction[IRP_MJ_CLOSE]          = OnClose;
    drv->MajorFunction[IRP_MJ_DEVICE_CONTROL] = OnDeviceControl;
    drv->DriverUnload = OnUnload;

    devObj->Flags |= DO_BUFFERED_IO;
    devObj->Flags &= ~DO_DEVICE_INITIALIZING;

    DbgPrint("[DfReader] loaded\n");
    return STATUS_SUCCESS;
}