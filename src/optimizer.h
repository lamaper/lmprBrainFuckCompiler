//
// Created by lamaper on 2026/3/23.
//
#pragma once
#include <vector>
#include "frontend.h"

class Optimizer {
public:
    static std::vector<Instruction> optimize(const std::vector<Instruction>& ir);
};