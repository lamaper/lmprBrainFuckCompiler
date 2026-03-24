//
// Created by lamaper on 2026/3/24.
//

#include "backend_peb.h"

#include <fstream>
#include <stack>
#include <stdexcept>
#include <windows.h>

void BackendPEB::generateExe(const std::vector<Instruction>& ir, const std::string& outputFilename) {
    std::vector<uint8_t> code;

    auto add32 = [&](uint32_t v) {
        code.push_back(v & 0xFF); code.push_back((v >> 8) & 0xFF);
        code.push_back((v >> 16) & 0xFF); code.push_back((v >> 24) & 0xFF);
    };
    auto patch32 = [&](size_t offset, uint32_t v) {
        code[offset] = v & 0xFF; code[offset+1] = (v >> 8) & 0xFF;
        code[offset+2] = (v >> 16) & 0xFF; code[offset+3] = (v >> 24) & 0xFF;
    };

    const uint8_t shellcode_prologue[] = {
        0x89, 0x25, 0xFC, 0x1F, 0x40, 0x00, // mov dword ptr ds:[0x401FFC], esp
        // [阶段 1] 找到 kernel32.dll 基址 (存入 EBX)
        0x31, 0xC0, 0x64, 0x8B, 0x40, 0x30, 0x8B, 0x40, 0x0C, 0x8B, 0x70, 0x14,
        0xAD, 0x96, 0xAD, 0x8B, 0x58, 0x10,

        // [阶段 2] 动态解析出 GetProcAddress
        0x8B, 0x43, 0x3C, 0x01, 0xD8, 0x8B, 0x40, 0x78, 0x01, 0xD8, 0x89, 0xC5,
        0x8B, 0x4D, 0x18, 0x8B, 0x55, 0x20, 0x01, 0xDA, 0x49, 0x8B, 0x34, 0x8A,
        0x01, 0xDE, 0x31, 0xFF, 0xFC, 0x31, 0xC0, 0xAC, 0x3C, 0x00, 0x74, 0x07,
        0xC1, 0xCF, 0x0D, 0x01, 0xC7, 0xEB, 0xF2, 0x81, 0xFF, 0xAA, 0xFC, 0x0D,
        0x7C, 0x75, 0xE1, 0x8B, 0x55, 0x24, 0x01, 0xDA, 0x66, 0x8B, 0x0C, 0x4A,
        0x8B, 0x55, 0x1C, 0x01, 0xDA, 0x8B, 0x04, 0x8A, 0x01, 0xD8, 0x89, 0xC5,

        // Call-Pop 内联字符串获取原生 API
        0xEB, 0x19,                               // jmp short str_gsh
        0x53,                                     // ret_gsh: push ebx (kernel32)
        0xFF, 0xD5,                               // call ebp (GetProcAddress)
        0x89, 0xC6,                               // mov esi, eax (ESI = GetStdHandle)
        0xEB, 0x24,                               // jmp short str_wf
        0x53,                                     // ret_wf: push ebx
        0xFF, 0xD5,                               // call ebp
        0x89, 0xC5,                               // mov ebp, eax (EBP = WriteFile)

        // 初始化控制台句柄与内存环境
        0x6A, 0xF5,                               // push -11 (STD_OUTPUT_HANDLE)
        0xFF, 0xD6,                               // call esi (调用 GetStdHandle)
        0x89, 0xC6,                               // mov esi, eax (把输出句柄存在 ESI 备用)
        0xBF, 0x00, 0x20, 0x40, 0x00,             // mov edi, 0x402000 (初始化 BF 内存指针)
        0xEB, 0x22,                               // jmp short bf_start (跳过字符串，去执行你的机器码)

        // 内联字符串数据
        0xE8, 0xE2, 0xFF, 0xFF, 0xFF,             // call ret_gsh
        'G', 'e', 't', 'S', 't', 'd', 'H', 'a', 'n', 'd', 'l', 'e', 0x00,
        0xE8, 0xD7, 0xFF, 0xFF, 0xFF,             // call ret_wf
        'W', 'r', 'i', 't', 'e', 'F', 'i', 'l', 'e', 0x00,
        0xCC                                      // not_found 容错断点
    };

    code.insert(code.end(), shellcode_prologue, shellcode_prologue + sizeof(shellcode_prologue));

    std::stack<size_t> jumpStack;

    for (const auto &inst: ir) {
        switch (inst.type) {
            case OpType::Add:
                if (inst.argument > 0) {
                    code.push_back(0x80);
                    code.push_back(0x07); // add byte ptr [edi], val
                    code.push_back(static_cast<uint8_t>(inst.argument));
                } else {
                    code.push_back(0x80);
                    code.push_back(0x2F); // sub byte ptr [edi], val
                    code.push_back(static_cast<uint8_t>(-inst.argument));
                }
                break;
            case OpType::Move:
                if (inst.argument > 0) {
                    code.push_back(0x81);
                    code.push_back(0xC7); // add edi, val
                    add32(inst.argument);
                } else {
                    code.push_back(0x81);
                    code.push_back(0xEF); // sub edi, val
                    add32(-inst.argument);
                }
                break;
            case OpType::SetZero:
                code.push_back(0xC6);
                code.push_back(0x07);
                code.push_back(0x00); // mov byte ptr [edi], 0
                break;
            case OpType::Output:
                // 汇编原意: WriteFile(hOut(ESI), Buffer(EDI), 1, dummy_esp, NULL)
                code.push_back(0x6A); code.push_back(0x00); // push 0 (在栈上分配 4 字节的 dummy 变量用来接返回值)
                code.push_back(0x89); code.push_back(0xE0); // mov eax, esp (让 eax 指向这 4 个字节)
                code.push_back(0x6A); code.push_back(0x00); // push 0 (lpOverlapped = NULL)
                code.push_back(0x50);                           // push eax (lpNumberOfBytesWritten)
                code.push_back(0x6A); code.push_back(0x01); // push 1 (nNumberOfBytesToWrite = 1)
                code.push_back(0x57);                           // push edi (lpBuffer，指向我们的格子)
                code.push_back(0x56);                           // push esi (hFile，我们在前面存好的输出句柄)
                code.push_back(0xFF); code.push_back(0xD5); // call ebp (调用 WriteFile！)
                code.push_back(0x58);                           // pop eax (清理前面分配的 4 字节，保持栈平衡)
                break;
            case OpType::LoopStart:
                // cmp byte ptr [edi], 0
                code.push_back(0x80);
                code.push_back(0x3F);
                code.push_back(0x00);
                // jz <占位符>
                code.push_back(0x0F);
                code.push_back(0x84);
                jumpStack.push(code.size());
                add32(0); // 填入 4 字节的 0 占位
                break;
            case OpType::LoopEnd: {
                size_t offsetPos = jumpStack.top();
                jumpStack.pop();
                // cmp byte ptr [edi], 0
                code.push_back(0x80);
                code.push_back(0x3F);
                code.push_back(0x00);
                // jnz <占位符>
                code.push_back(0x0F);
                code.push_back(0x85);
                size_t currentOffsetPos = code.size();
                add32(0); // 填入 4 字节的 0 占位

                // ★ 机器码跳转核心算法：目标指令地址 - 当前指令下一条的地址
                int backJump = static_cast<int>(offsetPos + 4) - static_cast<int>(currentOffsetPos + 4);
                int forwardJump = static_cast<int>(currentOffsetPos + 4) - static_cast<int>(offsetPos + 4);

                // 时光倒流打补丁！
                patch32(offsetPos, forwardJump);
                patch32(currentOffsetPos, backJump);
                break;
            }
            default: break; // 忽略 Input 等未实现指令
        }
    }

    // code.push_back(0xEB);
    // code.push_back(0xFE);
    const uint8_t shellcode_epilogue[] = {
        0x8B, 0x25, 0xFC, 0x1F, 0x40, 0x00, // mov esp, dword ptr ds:[0x401FFC]
        0x31, 0xC0,                         // xor eax, eax (退出码设为 0)
        0xC3                                // ret
    };
    code.insert(code.end(), shellcode_epilogue, shellcode_epilogue + sizeof(shellcode_epilogue));

    // 封装PE头
    std::vector<uint8_t> exeFile;
    auto writeData = [&](const void* ptr, size_t size) {
        const uint8_t* p = static_cast<const uint8_t*>(ptr);
        exeFile.insert(exeFile.end(), p, p + size);
    };

    IMAGE_DOS_HEADER dosHeader = {0};
    dosHeader.e_magic = IMAGE_DOS_SIGNATURE;
    dosHeader.e_lfanew = sizeof(IMAGE_DOS_HEADER);
    writeData(&dosHeader, sizeof(IMAGE_DOS_HEADER));

    IMAGE_NT_HEADERS32 ntHeaders = {0};
    ntHeaders.Signature = IMAGE_NT_SIGNATURE;
    ntHeaders.FileHeader.Machine = IMAGE_FILE_MACHINE_I386;
    ntHeaders.FileHeader.NumberOfSections = 1;
    ntHeaders.FileHeader.SizeOfOptionalHeader = sizeof(IMAGE_OPTIONAL_HEADER32);
    ntHeaders.FileHeader.Characteristics = IMAGE_FILE_EXECUTABLE_IMAGE | IMAGE_FILE_32BIT_MACHINE;
    ntHeaders.OptionalHeader.Magic = IMAGE_NT_OPTIONAL_HDR32_MAGIC;
    ntHeaders.OptionalHeader.AddressOfEntryPoint = 0x1000;  // 直接从 0x1000 执行！
    ntHeaders.OptionalHeader.ImageBase = 0x400000;
    ntHeaders.OptionalHeader.SectionAlignment = 0x1000;
    ntHeaders.OptionalHeader.FileAlignment = 0x200;
    ntHeaders.OptionalHeader.MajorSubsystemVersion = 5;
    ntHeaders.OptionalHeader.MinorSubsystemVersion = 1;
    ntHeaders.OptionalHeader.SizeOfImage = 0x11000;
    ntHeaders.OptionalHeader.SizeOfHeaders = 0x200;
    ntHeaders.OptionalHeader.Subsystem = IMAGE_SUBSYSTEM_WINDOWS_CUI;
    ntHeaders.OptionalHeader.NumberOfRvaAndSizes = 16;
    writeData(&ntHeaders, sizeof(IMAGE_NT_HEADERS32));

    IMAGE_SECTION_HEADER section = {0};
    memcpy(section.Name, ".lmprbfc", 8);
    section.VirtualAddress = 0x1000;
    section.Misc.VirtualSize = 0x10000;
    section.SizeOfRawData = (code.size() + 0x1FF) & ~0x1FF;
    section.PointerToRawData = 0x200;
    section.Characteristics = IMAGE_SCN_MEM_EXECUTE | IMAGE_SCN_MEM_READ | IMAGE_SCN_MEM_WRITE;
    writeData(&section, sizeof(IMAGE_SECTION_HEADER));

    while (exeFile.size() < 0x200) exeFile.push_back(0);
    exeFile.insert(exeFile.end(), code.begin(), code.end());
    while (exeFile.size() < 0x200 + section.SizeOfRawData) exeFile.push_back(0);

    std::ofstream file(outputFilename, std::ios::binary);
    file.write(reinterpret_cast<const char*>(exeFile.data()), exeFile.size());
    file.close();
}