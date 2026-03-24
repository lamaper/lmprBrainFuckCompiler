//
// Created by lamaper on 2026/3/24.
//

#pragma once
#include <vector>
#include <string>
#include "frontend.h"

class BackendPEB {
public:
    static void generateExe(const std::vector<Instruction>& ir, const std::string& outputFilename);
};