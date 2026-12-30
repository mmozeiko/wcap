// wcap_dx11_inject32/64.exe <pid> : loads the timer dll of the same bitness into the process. Exit code 0 = done
#include <windows.h>
#include <stdlib.h>
#include <wchar.h>
#ifdef _WIN64
#define DLL L"wcap_dx11_64.dll"
#else
#define DLL L"wcap_dx11_32.dll"
#endif
int WINAPI wWinMain(HINSTANCE I, HINSTANCE P, PWSTR Args, int Show)
{
	(void)I; (void)P; (void)Show;
	DWORD Pid = wcstoul(Args, NULL, 10);
	WCHAR Path[MAX_PATH];
	DWORD n = GetModuleFileNameW(NULL, Path, MAX_PATH);
	while (n && Path[n - 1] != L'\\') n--;
	if (!Pid || !n || n + 20 >= MAX_PATH) return 1;
	wcscpy(Path + n, DLL);
	if (GetFileAttributesW(Path) == INVALID_FILE_ATTRIBUTES) return 2;
	HANDLE Process = OpenProcess(PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION | PROCESS_VM_OPERATION | PROCESS_VM_WRITE | PROCESS_VM_READ, FALSE, Pid);
	if (!Process) return 3;
	SIZE_T Size = (wcslen(Path) + 1) * sizeof(WCHAR);
	void* Remote = VirtualAllocEx(Process, NULL, Size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
	if (!Remote || !WriteProcessMemory(Process, Remote, Path, Size, NULL)) return 4;
	LPTHREAD_START_ROUTINE Load = (LPTHREAD_START_ROUTINE)(void*)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "LoadLibraryW");
	HANDLE Thread = CreateRemoteThread(Process, NULL, 0, Load, Remote, 0, NULL);
	if (!Thread) return 5;
	if (WaitForSingleObject(Thread, 5000) != WAIT_OBJECT_0) return 6;
	DWORD Module = 0;
	GetExitCodeThread(Thread, &Module);
	VirtualFreeEx(Process, Remote, 0, MEM_RELEASE);
	return Module ? 0 : 7;
}
