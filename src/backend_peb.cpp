//
// Created by lamaper on 2026/3/24.
//

#include "backend_peb.h"
#include "shellcode_prologue.h"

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

    code.insert(code.end(), kPebShellcodePrologue, kPebShellcodePrologue + kPebShellcodePrologueSize);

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
                code.push_back(0x6A); code.push_back(0x00); // push 0         ; bytesWritten 临时槽
                code.push_back(0x89); code.push_back(0xE0); // mov eax, esp   ; eax = &bytesWritten
                code.push_back(0x6A); code.push_back(0x00); // push 0         ; lpOverlapped = NULL
                code.push_back(0x50);                       // push eax       ; lpNumberOfBytesWritten
                code.push_back(0x6A); code.push_back(0x01); // push 1         ; nNumberOfBytesToWrite = 1
                code.push_back(0x57);                       // push edi       ; lpBuffer = 当前 cell
                code.push_back(0x56);                       // push esi       ; hFile = stdout HANDLE
                code.push_back(0xFF); code.push_back(0xD5); // call ebp       ; WriteFile(...)
                code.push_back(0x58);                       // pop eax        ; 回收临时槽
                break;
            case OpType::Input:
                code.push_back(0x6A); code.push_back(0x00); // push 0         ; bytesRead 临时槽
                code.push_back(0x89); code.push_back(0xE0); // mov eax, esp   ; eax = &bytesRead
                code.push_back(0x6A); code.push_back(0x00); // push 0         ; lpOverlapped = NULL
                code.push_back(0x50);                       // push eax       ; lpNumberOfBytesRead
                code.push_back(0x6A); code.push_back(0x01); // push 1         ; nNumberOfBytesToRead = 1
                code.push_back(0x57);                       // push edi       ; lpBuffer = 当前 cell
                code.push_back(0xFF); code.push_back(0x35); // push [0x401FF8]; hFile = stdin HANDLE
                add32(0x00401FF8);
                code.push_back(0xFF); code.push_back(0xD3); // call ebx       ; ReadFile(...)
                code.push_back(0x85); code.push_back(0xC0); // test eax, eax  ; 调用是否成功
                code.push_back(0x74); code.push_back(0x06); // jz zero_cell   ; 失败则写 0
                code.push_back(0x83); code.push_back(0x3C); // cmp [esp], 1   ; 是否真的读到 1 字节
                code.push_back(0x24); code.push_back(0x01);
                code.push_back(0x74); code.push_back(0x03); // je keep_input  ; 读到就保留输入值
                code.push_back(0xC6); code.push_back(0x07); // mov [edi], 0   ; 否则当前 cell 置 0
                code.push_back(0x00);
                code.push_back(0x58);                       // pop eax        ; 回收临时槽
                break;
            case OpType::LoopStart:
                code.push_back(0x80);
                code.push_back(0x3F);
                code.push_back(0x00);                       // cmp byte ptr [edi], 0
                code.push_back(0x0F);
                code.push_back(0x84);
                jumpStack.push(code.size());
                add32(0);                                   // jz forward，占位后回填
                break;
            case OpType::LoopEnd: {
                size_t offsetPos = jumpStack.top();
                jumpStack.pop();
                code.push_back(0x80);
                code.push_back(0x3F);
                code.push_back(0x00);                       // cmp byte ptr [edi], 0
                code.push_back(0x0F);
                code.push_back(0x85);
                size_t currentOffsetPos = code.size();
                add32(0);                                   // jnz backward，占位后回填

                int backJump = static_cast<int>(offsetPos + 4) - static_cast<int>(currentOffsetPos + 4);
                int forwardJump = static_cast<int>(currentOffsetPos + 4) - static_cast<int>(offsetPos + 4);

                patch32(offsetPos, forwardJump);
                patch32(currentOffsetPos, backJump);
                break;
            }
            default:
                break;
        }
    }

    const uint8_t shellcode_epilogue[] = {
        0x8B, 0x25, 0xFC, 0x1F, 0x40, 0x00, // mov esp, dword ptr ds:[0x401FFC]
        0x31, 0xC0,                         // xor eax, eax (退出码设为 0)
        0xC3                                // ret
    };
    code.insert(code.end(), shellcode_epilogue, shellcode_epilogue + sizeof(shellcode_epilogue));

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
    ntHeaders.OptionalHeader.AddressOfEntryPoint = 0x1000;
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
