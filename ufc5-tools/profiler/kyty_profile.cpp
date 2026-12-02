// Sampling profiler for kyty_emulator.exe. Run it during gameplay: it picks the emulator's busiest
// threads, samples their instruction pointer and call stack about 1000 times a second for 20
// seconds and writes profile.txt next to itself, with the functions where each thread spends
// its time (self) and the functions on its stack (inclusive).
//
// Symbols come from kyty_emulator.pdb, searched next to the emulator, next to this program and in
// %LOCALAPPDATA%\KytyPS5-UFC5-build\lto (the build tree it was linked in).

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define _CRT_SECURE_NO_WARNINGS
#include <windows.h>

#include <dbghelp.h>
#include <timeapi.h>
#include <psapi.h>
#include <tlhelp32.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

#pragma comment(lib, "dbghelp.lib")
#pragma comment(lib, "winmm.lib")
#pragma comment(lib, "psapi.lib")

namespace {

constexpr DWORD  SampleSeconds = 20;
constexpr size_t ThreadsToSample = 3;
constexpr int    MaxFrames      = 32;

struct ThreadInfo {
	DWORD    id      = 0;
	HANDLE   handle  = nullptr;
	uint64_t cpu_100ns = 0;
	double   cpu_percent = 0.0;
	uint64_t samples   = 0;
	std::unordered_map<uint64_t, uint64_t> self;      // address -> samples
	std::unordered_map<uint64_t, uint64_t> inclusive; // function start -> samples
	std::vector<std::vector<uint64_t>>     stacks;
};

DWORD FindProcess(const wchar_t* name) {
	HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
	PROCESSENTRY32W entry {sizeof(entry)};
	DWORD           pid = 0;
	for (BOOL ok = Process32FirstW(snapshot, &entry); ok; ok = Process32NextW(snapshot, &entry)) {
		if (_wcsicmp(entry.szExeFile, name) == 0) {
			pid = entry.th32ProcessID;
			break;
		}
	}
	CloseHandle(snapshot);
	return pid;
}

uint64_t ThreadCpu(HANDLE thread) {
	FILETIME created, exited, kernel, user;
	if (!GetThreadTimes(thread, &created, &exited, &kernel, &user)) return 0;
	const auto to64 = [](FILETIME t) { return (uint64_t {t.dwHighDateTime} << 32) | t.dwLowDateTime; };
	return to64(kernel) + to64(user);
}

std::wstring ExeFolder() {
	wchar_t path[MAX_PATH];
	GetModuleFileNameW(nullptr, path, MAX_PATH);
	std::wstring folder(path);
	return folder.substr(0, folder.find_last_of(L"\\/"));
}

} // namespace

int main() {
	std::printf("KytyPS5 profiler: start this while a fight is running.\n");
	const DWORD pid = FindProcess(L"kyty_emulator.exe");
	if (pid == 0) {
		std::printf("kyty_emulator.exe is not running. Start the game first.\n");
		std::system("pause");
		return 1;
	}
	HANDLE process = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, pid);
	if (process == nullptr) {
		std::printf("Cannot open kyty_emulator.exe (error %lu).\n", GetLastError());
		std::system("pause");
		return 1;
	}

	// Symbol search path: emulator folder, this folder, the LTO build tree.
	wchar_t exe_path[MAX_PATH] {};
	DWORD   exe_len = MAX_PATH;
	QueryFullProcessImageNameW(process, 0, exe_path, &exe_len);
	std::wstring emulator_folder(exe_path);
	emulator_folder = emulator_folder.substr(0, emulator_folder.find_last_of(L"\\/"));
	wchar_t local[MAX_PATH] {};
	GetEnvironmentVariableW(L"LOCALAPPDATA", local, MAX_PATH);
	const std::wstring search =
	    emulator_folder + L";" + ExeFolder() + L";" + std::wstring(local) + L"\\KytyPS5-UFC5-build\\lto";
	SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS | SYMOPT_FAIL_CRITICAL_ERRORS);
	if (!SymInitializeW(process, search.c_str(), TRUE)) {
		std::printf("SymInitialize failed (error %lu).\n", GetLastError());
	}

	// Busiest threads over one second.
	std::vector<ThreadInfo> threads;
	{
		HANDLE        snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
		THREADENTRY32 entry {sizeof(entry)};
		for (BOOL ok = Thread32First(snapshot, &entry); ok; ok = Thread32Next(snapshot, &entry)) {
			if (entry.th32OwnerProcessID != pid) continue;
			HANDLE thread = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT |
			                               THREAD_QUERY_INFORMATION,
			                           FALSE, entry.th32ThreadID);
			if (thread == nullptr) continue;
			ThreadInfo info;
			info.id        = entry.th32ThreadID;
			info.handle    = thread;
			info.cpu_100ns = ThreadCpu(thread);
			threads.push_back(std::move(info));
		}
		CloseHandle(snapshot);
	}
	std::printf("Measuring thread activity for 1 s...\n");
	Sleep(1000);
	for (auto& thread: threads) {
		thread.cpu_percent = static_cast<double>(ThreadCpu(thread.handle) - thread.cpu_100ns) / 1e5;
	}
	std::sort(threads.begin(), threads.end(),
	          [](const ThreadInfo& a, const ThreadInfo& b) { return a.cpu_percent > b.cpu_percent; });

	const size_t sampled = std::min(ThreadsToSample, threads.size());
	std::printf("Sampling the %zu busiest threads for %lu s. Keep playing...\n", sampled, SampleSeconds);
	timeBeginPeriod(1);
	const DWORD start = GetTickCount();
	while (GetTickCount() - start < SampleSeconds * 1000) {
		for (size_t t = 0; t < sampled; t++) {
			auto& thread = threads[t];
			if (SuspendThread(thread.handle) == static_cast<DWORD>(-1)) continue;
			CONTEXT context {};
			context.ContextFlags = CONTEXT_FULL;
			if (GetThreadContext(thread.handle, &context)) {
				STACKFRAME64 frame {};
				frame.AddrPC.Offset    = context.Rip;
				frame.AddrPC.Mode      = AddrModeFlat;
				frame.AddrFrame.Offset = context.Rbp;
				frame.AddrFrame.Mode   = AddrModeFlat;
				frame.AddrStack.Offset = context.Rsp;
				frame.AddrStack.Mode   = AddrModeFlat;
				std::vector<uint64_t> stack;
				for (int i = 0; i < MaxFrames; i++) {
					if (!StackWalk64(IMAGE_FILE_MACHINE_AMD64, process, thread.handle, &frame, &context,
					                 nullptr, SymFunctionTableAccess64, SymGetModuleBase64, nullptr) ||
					    frame.AddrPC.Offset == 0) {
						break;
					}
					stack.push_back(frame.AddrPC.Offset);
				}
				if (stack.empty()) stack.push_back(context.Rip);
				thread.stacks.push_back(std::move(stack));
				thread.samples++;
			}
			ResumeThread(thread.handle);
		}
		Sleep(1);
	}
	timeEndPeriod(1);
	std::printf("Resolving symbols...\n");

	// Address -> function (start address and name), cached.
	std::unordered_map<uint64_t, std::pair<uint64_t, std::string>> cache;
	const auto resolve = [&](uint64_t address) -> const std::pair<uint64_t, std::string>& {
		if (auto it = cache.find(address); it != cache.end()) return it->second;
		alignas(SYMBOL_INFO) char buffer[sizeof(SYMBOL_INFO) + 512] {};
		auto* symbol         = reinterpret_cast<SYMBOL_INFO*>(buffer);
		symbol->SizeOfStruct = sizeof(SYMBOL_INFO);
		symbol->MaxNameLen   = 511;
		DWORD64 displacement = 0;
		std::pair<uint64_t, std::string> result;
		if (SymFromAddr(process, address, &displacement, symbol)) {
			result = {symbol->Address, symbol->Name};
		} else {
			char text[64];
			std::snprintf(text, sizeof(text), "?? 0x%llx", static_cast<unsigned long long>(address));
			result = {address, text};
		}
		return cache.emplace(address, std::move(result)).first->second;
	};

	// Raw stacks with the module list, for offline symbolization (tools\profiler\analyze.py).
	{
		const std::wstring raw_path = ExeFolder() + L"\\profile-raw.txt";
		if (FILE* raw = _wfopen(raw_path.c_str(), L"w")) {
			HMODULE modules[1024];
			DWORD   needed = 0;
			if (EnumProcessModulesEx(process, modules, sizeof(modules), &needed, LIST_MODULES_64BIT)) {
				for (DWORD i = 0; i < std::min<DWORD>(needed / sizeof(HMODULE), 1024); i++) {
					MODULEINFO info {};
					char       name[MAX_PATH] {};
					if (GetModuleInformation(process, modules[i], &info, sizeof(info)) &&
					    GetModuleBaseNameA(process, modules[i], name, MAX_PATH)) {
						std::fprintf(raw, "module %s %llx %lx\n", name,
						             static_cast<unsigned long long>(
						                 reinterpret_cast<uintptr_t>(info.lpBaseOfDll)),
						             info.SizeOfImage);
					}
				}
			}
			for (size_t t = 0; t < sampled; t++) {
				const auto& thread = threads[t];
				std::fprintf(raw, "thread %lu %.1f\n", thread.id, thread.cpu_percent);
				for (const auto& stack: thread.stacks) {
					std::fputc('s', raw);
					for (const auto address: stack) {
						std::fprintf(raw, " %llx", static_cast<unsigned long long>(address));
					}
					std::fputc('\n', raw);
				}
			}
			std::fclose(raw);
		}
	}

	const std::wstring report_path = ExeFolder() + L"\\profile.txt";
	FILE*              out         = _wfopen(report_path.c_str(), L"w");
	if (out == nullptr) {
		std::printf("Cannot write profile.txt\n");
		std::system("pause");
		return 1;
	}
	std::fprintf(out, "KytyPS5 profile: %lu s, about 1000 samples/s per thread\n\n", SampleSeconds);
	std::fprintf(out, "Busiest threads (CPU over 1 s):\n");
	for (size_t t = 0; t < std::min<size_t>(8, threads.size()); t++) {
		std::fprintf(out, "  thread %5lu  %5.1f%%%s\n", threads[t].id, threads[t].cpu_percent,
		             t < sampled ? "  (sampled)" : "");
	}
	for (size_t t = 0; t < sampled; t++) {
		auto& thread = threads[t];
		std::map<std::string, uint64_t> self, inclusive;
		for (const auto& stack: thread.stacks) {
			self[resolve(stack.front()).second]++;
			std::set<std::string> seen;
			for (const auto address: stack) {
				const auto& name = resolve(address).second;
				if (seen.insert(name).second) inclusive[name]++;
			}
		}
		const auto print = [&](const char* title, const std::map<std::string, uint64_t>& counts, size_t top) {
			std::vector<std::pair<uint64_t, std::string>> sorted;
			for (const auto& [name, count]: counts) sorted.emplace_back(count, name);
			std::sort(sorted.rbegin(), sorted.rend());
			std::fprintf(out, "\n  %s:\n", title);
			for (size_t i = 0; i < std::min(top, sorted.size()); i++) {
				std::fprintf(out, "    %6.2f%%  %s\n",
				             100.0 * static_cast<double>(sorted[i].first) /
				                 static_cast<double>(std::max<uint64_t>(thread.samples, 1)),
				             sorted[i].second.c_str());
			}
		};
		std::fprintf(out, "\n==== thread %lu: %.1f%% CPU, %llu samples ====\n", thread.id,
		             thread.cpu_percent, static_cast<unsigned long long>(thread.samples));
		print("Self time (where the thread is)", self, 60);
		print("Inclusive time (on the stack)", inclusive, 80);
	}
	std::fclose(out);
	std::wprintf(L"Done. Report written to %ls\n", report_path.c_str());
	std::system("pause");
	return 0;
}
