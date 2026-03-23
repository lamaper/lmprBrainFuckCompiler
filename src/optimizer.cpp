//
// Created by lamaper on 2026/3/23.
//
#include "optimizer.h"
#include <stack>

std::vector<Instruction> Optimizer::optimize(const std::vector<Instruction>& ir) {
    std::vector<Instruction> optimized;

    for (size_t i = 0; i < ir.size(); ) {
        // 识别 [+] 和 [-]
        if (ir[i].type == OpType::LoopStart && i + 2 < ir.size()) {
            if (ir[i+1].type == OpType::Add && (ir[i+1].argument == -1 || ir[i+1].argument == 1)) {
                if (ir[i+2].type == OpType::LoopEnd) {
                    optimized.emplace_back(OpType::SetZero);
                    i += 3;
                    continue;
                }
            }
        }

        // 合并连续的 + - < >
        if (ir[i].type == OpType::Add || ir[i].type == OpType::Move) {
            OpType currentType = ir[i].type;
            int sum = ir[i].argument;

            size_t j = i + 1;
            while (j < ir.size() && ir[j].type == currentType) {
                sum += ir[j].argument;
                j++;
            }
            if (sum != 0) {
                optimized.emplace_back(currentType, sum);
            }
            i = j;
            continue;
        }

        optimized.push_back(ir[i]);
        i++;
    }

    std::stack<size_t> loopStack;
    for (size_t i = 0; i < optimized.size(); ++i) {
        if (optimized[i].type == OpType::LoopStart) {
            loopStack.push(i);
        } else if (optimized[i].type == OpType::LoopEnd) {
            size_t startIdx = loopStack.top();
            loopStack.pop();

            optimized[i].jumpTarget = startIdx; // ] 指向 [
            optimized[startIdx].jumpTarget = i; // [ 指向 ]
        }
    }

    return optimized;
}