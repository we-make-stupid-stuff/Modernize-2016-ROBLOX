// ================================
// 	ROBLOX ENGINE REWRITE
//
//	main.cpp - ShaderCompiler: single-shader HLSL -> SPIR-V via dxc.
//	TODOS: pack driver (shaders_spv.pack), glsl3 pack, Rowan CMake wiring.
// ================================

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#ifdef _WIN32
#include <windows.h>
#endif

namespace {

const char* kDefaultDxc = "C:\\VulkanSDK\\1.4.341.1\\Bin\\dxc.exe"; // default dxc (Vulkan SDK 1.4.341.1), override with --dxc

void printUsage(const char* prog) // one usage block, stderr or stdout chosen by caller
{
	std::fprintf(stderr, "usage: %s <input.hlsl> -entry <name> -stage vs|ps|cs|lib -out <file.spv> [--dxc <path>]\n", prog);
}

bool fileExists(const std::string& path) // true when path opens for binary read
{
	std::ifstream in(path.c_str(), std::ios::binary);
	return in.good();
}

long long fileSize(const std::string& path) // byte size, or -1 when unreadable
{
	std::ifstream in(path.c_str(), std::ios::binary | std::ios::ate);
	return in.good() ? (long long)in.tellg() : -1;
}

const char* profileForStage(const std::string& stage) // SM6.0 profiles; null on unknown stage
{
	if (stage == "vs") return "vs_6_0";
	if (stage == "ps") return "ps_6_0";
	if (stage == "cs") return "cs_6_0";
	if (stage == "lib") return "lib_6_0";
	return nullptr;
}

std::string quoteArg(const std::string& arg) // double-quote one arg, escaping embedded quotes
{
	std::string out = "\"";
	for (size_t i = 0; i < arg.size(); ++i)
	{
		if (arg[i] == '"') out += '\\';
		out += arg[i];
	}
	return out + '"';
}

bool isFlag(const std::string& arg, const char* name) // accepts -name and --name spellings
{
	return arg == name || arg == std::string("--") + (name + 1);
}

unsigned long runDxc(const std::string& cmdline) // spawn dxc, inherit std handles, return its exit code (0xFFFFFFFF on spawn fail)
{
#ifdef _WIN32
	STARTUPINFOA si = {};
	si.cb = sizeof(si);
	PROCESS_INFORMATION pi = {};
	std::string mutableCmd = cmdline;
	if (!CreateProcessA(nullptr, mutableCmd.data(), nullptr, nullptr, TRUE, 0, nullptr, nullptr, &si, &pi))
		return 0xFFFFFFFFul;
	WaitForSingleObject(pi.hProcess, INFINITE);
	unsigned long code = 0xFFFFFFFFul;
	GetExitCodeProcess(pi.hProcess, &code);
	CloseHandle(pi.hThread);
	CloseHandle(pi.hProcess);
	return code;
#else
	return (unsigned long)std::system(cmdline.c_str()); // non-Win32 fallback; production target is Win32
#endif
}

} // namespace

int main(int argc, char** argv) // ShaderCompiler <in.hlsl> -entry <n> -stage <s> -out <f.spv> [--dxc <p>]; exits 0/2 usage/3 dxc-missing/dxc-propagated
{
	std::string input, entry, stage, out, dxc = kDefaultDxc;
	for (int i = 1; i < argc; ++i) // single pass over argv
	{
		std::string arg = argv[i];
		auto takeValue = [&]() -> const char* { return (i + 1 < argc) ? argv[++i] : nullptr; }; // next argv or null
		if (isFlag(arg, "-entry")) { const char* v = takeValue(); if (!v) { printUsage(argv[0]); return 2; } entry = v; }
		else if (isFlag(arg, "-stage")) { const char* v = takeValue(); if (!v) { printUsage(argv[0]); return 2; } stage = v; }
		else if (isFlag(arg, "-out")) { const char* v = takeValue(); if (!v) { printUsage(argv[0]); return 2; } out = v; }
		else if (isFlag(arg, "-dxc")) { const char* v = takeValue(); if (!v) { printUsage(argv[0]); return 2; } dxc = v; }
		else if (arg == "-h" || arg == "--help") { std::fprintf(stdout, "usage: %s <input.hlsl> -entry <name> -stage vs|ps|cs|lib -out <file.spv> [--dxc <path>]\n", argv[0]); return 0; }
		else if (!arg.empty() && arg[0] != '-') { if (!input.empty()) { printUsage(argv[0]); return 2; } input = arg; }
		else { printUsage(argv[0]); return 2; }
	}
	if (input.empty() || entry.empty() || stage.empty() || out.empty()) { printUsage(argv[0]); return 2; } // all four required
	const char* profile = profileForStage(stage);
	if (!profile) { std::fprintf(stderr, "shaderc: invalid stage '%s' (want vs|ps|cs|lib)\n", stage.c_str()); printUsage(argv[0]); return 2; }
	if (!fileExists(input)) { std::fprintf(stderr, "shaderc: input not found: %s\n", input.c_str()); printUsage(argv[0]); return 2; }
	if (!fileExists(dxc)) { std::fprintf(stderr, "shaderc: dxc not found: %s\n", dxc.c_str()); return 3; }
	std::string cmdline = quoteArg(dxc) + " " + quoteArg(input) + " -E " + quoteArg(entry) + " -T " + profile + " -spirv -Fo " + quoteArg(out); // dxc <in> -E <entry> -T <profile> -spirv -Fo <out>
	unsigned long dxcExit = runDxc(cmdline);
	if (dxcExit == 0xFFFFFFFFul) { std::fprintf(stderr, "shaderc: failed to launch dxc: %s\n", dxc.c_str()); return 3; }
	long long bytes = fileSize(out);
	if (bytes < 0) bytes = 0;
	std::printf("shaderc %s -> %s bytes=%lld dxcExit=%lu\n", input.c_str(), out.c_str(), bytes, dxcExit);
	return (int)dxcExit;
}
