//
// Created by lamaper on 2026/3/23.
//
#include "interpreter.h"

#define MAXN 114514

void execute(const std::vector<Instruction>& ir) {
    std::vector<uint8_t> memory(MAXN, 0);
    size_t ptr = 0; // 数据指针
    size_t pc = 0;  // 指令指针

    while (pc < ir.size()) {
        switch (const Instruction &inst = ir[pc]; inst.type) {
            case OpType::Add:
                memory[ptr] += inst.argument;
                break;

            case OpType::Move:
                ptr += inst.argument;
                if (ptr >= memory.size()) {
                    throw std::runtime_error("Runtime Error: Memory pointer out of bounds!");
                }
                break;

            case OpType::Output:
                std::cout << static_cast<char>(memory[ptr]);
                break;

            case OpType::Input:
                memory[ptr] = static_cast<uint8_t>(std::cin.get());
                break;

            case OpType::LoopStart:
                if (memory[ptr] == 0) {
                    pc = inst.jumpTarget;
                }
                break;

            case OpType::LoopEnd:
                if (memory[ptr] != 0) {
                    pc = inst.jumpTarget;
                }
                break;
        }

        pc++;
    }
}