//
// Created by lamaper on 2026/3/23.
//

#include "frontend.h"
#include "exceptions.h"
#include <stack>

std::vector<Instruction> Frontend::parse(const std::string& sourceCode) {

    std::vector<Instruction> ir;
    std::stack<size_t> loopStack;

    for (size_t i = 0; i < sourceCode.length(); ++i) {
        char c = sourceCode[i];
        switch (c) {
            case '+': ir.emplace_back(OpType::Add, 1); break;
            case '-': ir.emplace_back(OpType::Add, -1); break;
            case '>': ir.emplace_back(OpType::Move, 1); break;
            case '<': ir.emplace_back(OpType::Move, -1); break;
            case '.': ir.emplace_back(OpType::Output); break;
            case ',': ir.emplace_back(OpType::Input); break;
            case '[':
                ir.emplace_back(OpType::LoopStart);
                loopStack.push(ir.size() - 1);
                break;
            case ']':
                if (loopStack.empty()) {
                    throw CompileError("Syntax Error: Unmatched ']' at position " + std::to_string(i));
                }
                size_t startIdx = loopStack.top();
                loopStack.pop();

                ir.emplace_back(OpType::LoopEnd, 1, startIdx);
                ir[startIdx].jumpTarget = ir.size() - 1;
                break;
        }
    }
    if (!loopStack.empty()) {
        throw CompileError("Syntax Error: Unmatched '['");
    }

    return ir;
}