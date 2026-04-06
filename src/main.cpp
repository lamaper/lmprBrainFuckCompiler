#include <iostream>
#include <algorithm>
#include <cctype>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "backend_pe.h"
#include "frontend.h"
#include "optimizer.h"
#include "backend_peb.h"
#include "exceptions.h"
#include "interpreter.h"

enum class CompileMode {
    PE,
    PEB,
    PEDBG
};

#ifdef BFC_TENLINE_COMPETITION
constexpr bool kDefaultOptimizationEnabled = true;
constexpr CompileMode kDefaultCompileMode = CompileMode::PE;
constexpr const char* kDefaultBuildProfileName = "Ten-Line Competition";
#else
constexpr bool kDefaultOptimizationEnabled = false;
constexpr CompileMode kDefaultCompileMode = CompileMode::PEB;
constexpr const char* kDefaultBuildProfileName = "Standard";
#endif

std::string normalizeModeName(std::string mode) {
    std::transform(mode.begin(), mode.end(), mode.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    return mode;
}

bool parseCompileMode(const std::string& rawMode, CompileMode& compileMode) {
    const std::string mode = normalizeModeName(rawMode);
    if (mode == "pe") {
        compileMode = CompileMode::PE;
        return true;
    }

    if (mode == "peb") {
        compileMode = CompileMode::PEB;
        return true;
    }

    if (mode == "pedbg" || mode == "pe-debug" || mode == "pe_debug") {
        compileMode = CompileMode::PEDBG;
        return true;
    }

    return false;
}

const char* compileModeName(CompileMode compileMode) {
    switch (compileMode) {
        case CompileMode::PE:
            return "PE";
        case CompileMode::PEB:
            return "PEB";
        case CompileMode::PEDBG:
            return "PE-DBG";
        default:
            return "UNKNOWN";
    }
}

void printHelp(const char* progName) {
    std::cout << "lamaper's Brainfuck Native Compiler (for Windows x86)\n"
              << "Build Profile: " << kDefaultBuildProfileName << "\n"
              << "Usage: " << progName << " <source.bf> [options]\n\n"
              << "Options:\n"
              << "  -o <file>     Specify output executable name (default: default.exe)\n"
              << "  -O2           Enable instruction folding and loop optimizations"
              << (kDefaultOptimizationEnabled ? " (default: on)\n" : "\n")
              << "  -c <mode>     Choose compile mode: pe, peb or pedbg (default: "
              << normalizeModeName(compileModeName(kDefaultCompileMode)) << ")\n"
              << "  --config <mode> Also accepts -c=pe, --config=peb, --config=pedbg\n"
              << "  -s, --shell   Run a BrainFuck Shell\n"
              << "  -h, --help    Show this help message\n";
}

int main(int argc, char* argv[]) {
    if (argc < 2) {
        printHelp(argv[0]);
        return 1;
    }

    std::string inputFile = "";
    std::string outputFile = "default.exe";
    bool enableOptimization = kDefaultOptimizationEnabled;
    CompileMode compileMode = kDefaultCompileMode;

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];

        if (arg == "-h" || arg == "--help") {
            printHelp(argv[0]);
            return 0;
        } else if (arg == "-s" || arg == "--shell") {
            BFshell(30000);
            return 0;
        } else if (arg == "-o") {
            if (i + 1 < argc) {
                outputFile = argv[++i];
            } else {
                std::cerr << "Error: '-o' option requires an output filename." << std::endl;
                return 1;
            }
        } else if (arg == "-O2") {
            enableOptimization = true;
        } else if (arg == "-c" || arg == "--config") {
            if (i + 1 >= argc) {
                std::cerr << "Error: '" << arg << "' option requires a mode: pe, peb or pedbg." << std::endl;
                return 1;
            }

            if (!parseCompileMode(argv[++i], compileMode)) {
                std::cerr << "Error: Unsupported compile mode '" << argv[i] << "'. Use 'pe', 'peb' or 'pedbg'." << std::endl;
                return 1;
            }
        } else if (arg.rfind("-c=", 0) == 0 || arg.rfind("--config=", 0) == 0) {
            const size_t separator = arg.find('=');
            const std::string modeValue = separator == std::string::npos ? "" : arg.substr(separator + 1);

            if (modeValue.empty()) {
                std::cerr << "Error: '" << arg << "' option requires a mode: pe, peb or pedbg." << std::endl;
                return 1;
            }

            if (!parseCompileMode(modeValue, compileMode)) {
                std::cerr << "Error: Unsupported compile mode '" << modeValue << "'. Use 'pe', 'peb' or 'pedbg'." << std::endl;
                return 1;
            }
        } else if (inputFile.empty() && arg[0] != '-') {
            inputFile = arg;
        } else {
            std::cerr << "Error: Unknown argument '" << arg << "'" << std::endl;
            return 1;
        }

    }

    if (inputFile.empty()) {
        // std::cerr << "Error: No input source file specified." << std::endl;
        throw FileError(inputFile, "No input source file specified.");
        return 1;
    }

    std::ifstream fs(inputFile);
    if (!fs.is_open()) {
        // std::cerr << "Error: Could not open source file '" << inputFile << "'" << std::endl;
        throw FileError(inputFile, "Could not open source file");
        return 1;
    }

    std::stringstream buffer;
    buffer << fs.rdbuf();
    std::string sourceCode = buffer.str();
    fs.close();

    try {
        std::cout << "[1/3] Parsing file: " << inputFile << " ..." << std::endl;
        auto ir = Frontend::parse(sourceCode);

        if (enableOptimization) {
            std::cout << "[2/3] Applying -O2 optimizations..." << std::endl;
            ir = Optimizer::optimize(ir);
        } else {
            std::cout << "[2/3] Skipping optimizations (Use -O2 to enable)..." << std::endl;
        }

        std::cout << "[3/3] Generating native Windows Executable (" << compileModeName(compileMode) << ")..." << std::endl;
        if (compileMode == CompileMode::PE) {
            BackendPE::generateExe(ir, outputFile);
        } else if (compileMode == CompileMode::PEDBG) {
            BackendPE::generateDebugExe(ir, outputFile);
        } else {
            BackendPEB::generateExe(ir, outputFile);
        }

        std::cout << "\n>>> SUCCESS! Compiled to: " << outputFile << " <<<" << std::endl;

    } catch (const SyntaxError& e) {
        std::cerr << "\n[COMPILATION FAILED] Syntax Error" << std::endl;
        std::cerr << "  --> File: " << inputFile << std::endl;
        std::cerr << "  --> Location: Line " << e.getLine() << ", Column " << e.getCol() << std::endl;
        std::cerr << "  --> Details: " << e.what() << std::endl;
        return 1;

    } catch (const FileError& e) {
        std::cerr << "\n[COMPILATION FAILED] File Error" << std::endl;
        std::cerr << "  --> " << e.what() << std::endl;
        return 1;

    } catch (const BFCException& e) {
        std::cerr << "\n[COMPILATION FAILED] Inside Error" << std::endl;
        std::cerr << "  --> " << e.what() << std::endl;
        return 1;

    } catch (const std::exception& e) {
        std::cerr << "\n[FATAL ERROR] Unknown Error: " << e.what() << std::endl;
        return 1;
    }

    return 0;
}
