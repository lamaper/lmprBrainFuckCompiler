//
// Created by lamaper on 2026/3/23.
//

#include <vector>
#include <string>
#include <fstream>
#include <stack>
#include <stdexcept>
#include <windows.h>
#include "frontend.h"

struct PEDebugOptions {
    bool enableInstrumentation = false;
    uint32_t stepBudget = 50000000;
};

class BackendPE {
public:
    static void generateExe(const std::vector<Instruction>& ir, const std::string& outputFilename);
    static void generateDebugExe(
        const std::vector<Instruction>& ir,
        const std::string& outputFilename,
        const PEDebugOptions& debugOptions = {});
};
