# 读内存驱动 DfReader（过 ACE 用）

`DfReader.c` 是一个**最小只读内核驱动**：替外部透视进程读取游戏进程的用户态内存，
绕过 ACE 对普通 `ReadProcessMemory` 的拦截。

## 为什么需要它

三角洲由 ACE 内核驱动保护，用户态 `OpenProcess + ReadProcessMemory` 通常**读不到**游戏内存。
内核里的 `MmCopyVirtualMemory` 可以读，所以用一个只读 `.sys` 代读。

## 编译（需要 WDK）

1. 安装 **Windows Driver Kit (WDK)**（装 VS 2022 的 C++ 工作负载时勾选，或单独装）。
2. 用 Visual Studio 新建 **「Kernel Mode Driver, Empty (KMDF)」** 或空驱动项目，
   把 `DfReader.c` 加进去，编译出 `DfReader.sys`。
3. 或用 WDK 的 `build` 命令行工具编译。

## 加载

```powershell
# 管理员 PowerShell
sc.exe create DfReader type= kernel start= demand binPath= "C:\path\to\DfReader.sys"
sc.exe start DfReader
```

加载后设备路径为 `\\.\DfReader`。

## 用户态调用

透视程序里：
```cpp
HANDLE h = CreateFileW(L"\\\\.\\DfReader", GENERIC_READ|GENERIC_WRITE, ..., OPEN_EXISTING, ...);

DH_READ_REQUEST req{ pid, address, size, 0 };
char buffer[sizeof(DH_READ_REQUEST) + size] = {};
DeviceIoControl(h, IOCTL_DH_READ, &req, sizeof(req), buffer, sizeof(buffer), &returned, nullptr);
// 数据在 buffer + sizeof(DH_READ_REQUEST)
```

## 接进透视程序

1. 在 `src/Memory.hpp` 的 `ReadViaDriver()` 里实现 `DeviceIoControl` 调用（当前是占位回退到 RPM）。
2. 在 `src/main.cpp` 把 `g_mem.SetReaderKind(ReaderKind::kUserRpm)` 改为 `kDriver`。

> ⚠️ 只读驱动特征最小。若担心检测，可后续给驱动加简单混淆/随机设备名。