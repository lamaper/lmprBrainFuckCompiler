//
// Created by lamaper on 2026/3/23.
//
#pragma once
#include <stdexcept>
#include <string>

class CompileError : public std::runtime_error {
public:
    explicit CompileError(const std::string& message)
        : std::runtime_error("Compile Error: " + message) {}
};
