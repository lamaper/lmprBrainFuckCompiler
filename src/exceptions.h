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


class BFCException : public std::runtime_error {
public:
    explicit BFCException(const std::string& message)
        : std::runtime_error(message) {}
};

class FileError : public BFCException {
public:
    explicit FileError(const std::string& filename, const std::string& detail = "File not found or access denied.")
        : BFCException("FileError: Cannot open file '" + filename + "'. " + detail) {}
};

class SyntaxError : public BFCException {
public:
    SyntaxError(size_t line, size_t col, const std::string& detail)
        : BFCException("SyntaxError at " + std::to_string(line) + ":" + std::to_string(col) + " -> " + detail),
          line_(line), col_(col) {}

    [[nodiscard]] size_t getLine() const { return line_; }
    [[nodiscard]] size_t getCol() const { return col_; }

private:
    size_t line_;
    size_t col_;
};

class BackendError : public BFCException {
public:
    explicit BackendError(const std::string& detail)
        : BFCException("BackendError: " + detail) {}
};