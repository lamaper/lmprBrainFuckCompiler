//
// Created by lamaper on 2026/3/23.
//

#include "frontend.h"
#include "exceptions.h"
#include <stack>

std::vector<Instruction> Frontend::parse(const std::string& sourceCode) {


    std::vector<Instruction> ir;
    std::stack<size_t> loopStack;
    std::stack<std::pair<size_t, size_t> > syncStack;

    size_t line = 1;
    size_t col = 0;

    for (size_t i = 0; i < sourceCode.length(); ++i) {
        if (sourceCode[i] == '\n') {
            ++line;
            col = 0;
            continue;
        }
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
                syncStack.emplace(col, line);
                break;
            case ']':
                if (loopStack.empty()) {
                    // throw CompileError("Syntax Error: Unmatched ']' at position " + std::to_string(i));
                    throw SyntaxError(line, col, "Unexpected ']' found without a matching '['.");
                }
                size_t startIdx = loopStack.top();
                loopStack.pop();
                syncStack.pop();

                ir.emplace_back(OpType::LoopEnd, 1, startIdx);
                ir[startIdx].jumpTarget = ir.size() - 1;
                break;
        }
    }
    if (!loopStack.empty()) {
        // throw CompileError("Syntax Error: Unmatched '['");
        throw SyntaxError(line, col, "Unexpected ']' found with a matching '['.");
    }

    return ir;
}