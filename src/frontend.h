//
// Created by lamaper on 2026/3/23.
//
#pragma once
#include <vector>
#include <string>
#include <stdexcept>

enum class OpType {
// 基础类型
    Add,        // > 0 is +
                // < 0 is -

    Move,       // > 0 is right
                // < 0 is left

    LoopStart,  // [
    LoopEnd,    // ]
    Input,      // ,
    Output,     // .

// 优化类型
    SetZero
};

// IR
struct Instruction {
    OpType type;
    int argument;
    size_t jumpTarget;

    Instruction(OpType t, int arg = 1, size_t jump = 0)
        : type(t), argument(arg), jumpTarget(jump) {}
};


class Frontend {

public:
    static std::vector<Instruction> parse(const std::string& sourceCode);
};