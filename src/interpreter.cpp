//
// Created by lamaper on 2026/3/23.
//
#include "interpreter.h"
#include "frontend.h"
#include "optimizer.h"

#include <iostream>
#include <vector>
#include <stack>

// #include "backend_pe.h"
const size_t DEBUG = 1;
const size_t COMMON = 0;

class VirtualMachine {
private:
    size_t MAXN;
    size_t ptr;
    std::vector<uint8_t> memory;

public:
    explicit VirtualMachine(size_t size)
        : MAXN(size), ptr(0), memory(size, 0) {}

    void execute(std::vector<Instruction>& ir) {

        std::vector<size_t> stack;
        for (size_t i = 0; i < ir.size(); i++) {
            if (ir[i].type == OpType::LoopStart) {
                stack.push_back(i);
            } else if (ir[i].type == OpType::LoopEnd) {
                if (stack.empty()) throw std::runtime_error("Syntax Error: Unmatched ']'");
                size_t startPos = stack.back();
                stack.pop_back();
                ir[startPos].jumpTarget = i;
                ir[i].jumpTarget = startPos;
            }
        }
        if (!stack.empty()) throw std::runtime_error("Syntax Error: Unmatched '['");

        size_t pc = 0;

        while (pc < ir.size()) {
            switch (const Instruction &inst = ir[pc]; inst.type) {
                case OpType::Add:
                    memory[ptr] += inst.argument;
                    // std::cout << "(ptr = " << ptr << ", and value = " << memory[ptr] << ")" << std::endl;
                    break;

                case OpType::Move:
                    ptr += inst.argument;
                    if (ptr >= memory.size()) {
                        throw std::runtime_error("Runtime Error: Memory pointer out of bounds!");
                    }
                    // std::cout << "(ptr = " << ptr << " now)" << std::endl;
                    break;

                case OpType::Output:
                    std::cout << static_cast<char>(memory[ptr]);
                    std::cout << std::flush;
                    break;

                case OpType::Input:
                    if (std::cin.peek() == EOF) {
                        memory[ptr] = 0;
                    } else {
                        memory[ptr] = static_cast<uint8_t>(std::cin.get());
                    }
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
};


void BFshell(size_t size) {
    std::cout << "========================================\n";
    std::cout << "  Welcome to BrainFuck REPL Shell! \n";
    std::cout << "  Type 'exit' or 'quit' to leave.  \n";
    std::cout << "========================================\n";

    VirtualMachine vm(size);

    while (true) {
        std::string line;
        std::cout << "\nbf>> ";

        if (!std::getline(std::cin, line)) {
            break;
        }

        if (line == "exit" || line == "quit") {
            break;
        }
        if (line.empty()) continue;

        try {
            auto ir = Frontend::parse(line);
            auto optmir = Optimizer::optimize(ir);
            vm.execute(optmir);
        } catch (const std::exception& e) {
            std::cerr << "\n[Error] " << e.what() << std::endl;
        }
    }
    std::cout << "\nBye!" << std::endl;
}


