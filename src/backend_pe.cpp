//
// Created by lamaper on 2026/3/23.
//
#include "backend_pe.h"

// 谢谢你 Gemini , 鄙人不善此事

void BackendPE::generateExe(const std::vector<Instruction> &ir, const std::string &outputFilename) {
    std::vector<uint8_t> code;
    auto add32 = [&](uint32_t v) {
        code.push_back(v & 0xFF);
        code.push_back((v >> 8) & 0xFF);
        code.push_back((v >> 16) & 0xFF);
        code.push_back((v >> 24) & 0xFF);
    };
    auto add16 = [&](uint16_t v) {
        code.push_back(v & 0xFF);
        code.push_back((v >> 8) & 0xFF);
    };
    auto addStr = [&](const char *s) {
        while (*s) code.push_back(*s++);
        code.push_back(0); // \0
        while (code.size() % 4 != 0) code.push_back(0); // 4字节对齐
    };
    auto patch32 = [&](size_t offset, uint32_t v) {
        code[offset] = v & 0xFF;
        code[offset + 1] = (v >> 8) & 0xFF;
        code[offset + 2] = (v >> 16) & 0xFF;
        code[offset + 3] = (v >> 24) & 0xFF;
    };

    // 调用 msvcrt.dll 的 putchar 和 exit
    // .text RVA 0x1000 开始

    // 0x1000
    add32(0x104C);
    add32(0x1058);
    add32(0);
    // 0x100C
    add32(0x104C);
    add32(0x1058);
    add32(0);
    // 0x1018 导入目录表
    add32(0x100C);
    add32(0);
    add32(0);
    add32(0x1040);
    add32(0x1000);
    // 0x102C 空目录
    add32(0);
    add32(0);
    add32(0);
    add32(0);
    add32(0);

    // 0x1040
    addStr("msvcrt.dll");
    // 0x104C
    add16(0);
    addStr("putchar");
    // 0x1058
    add16(0);
    addStr("exit");

    //生成汇编机器码

    // 初始化指针 EDI
    code.push_back(0x55); // push ebp
    code.push_back(0x89);
    code.push_back(0xE5); // mov ebp, esp
    code.push_back(0xBF); // mov edi, 0x402000
    add32(0x00402000);

    std::stack<size_t> jumpStack;

    // 核心翻译循环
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
            case OpType::Input:
                // call dword ptr [0x401004]  (调用 getchar)
                code.push_back(0xFF);
                code.push_back(0x15);
                add32(0x00401004);
                // mov byte ptr [edi], al     (把读取到的字符写回内存格子)
                code.push_back(0x88);
                code.push_back(0x07);
                break;
            case OpType::Output:
                // movsx eax, byte ptr [edi]  (将当前内存格子的值读入 eax)
                code.push_back(0x0F);
                code.push_back(0xBE);
                code.push_back(0x07);
                // push eax                   (参数压栈)
                code.push_back(0x50);
                // call dword ptr [0x401000]  (调用 putchar！)
                code.push_back(0xFF);
                code.push_back(0x15);
                add32(0x00401000);
                // add esp, 4                 (清理栈)
                code.push_back(0x83);
                code.push_back(0xC4);
                code.push_back(0x04);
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

    code.push_back(0x6A);
    code.push_back(0x00); // push 0
    code.push_back(0xFF);
    code.push_back(0x15); // call dword ptr [0x401004]
    add32(0x00401004);


    // 封装 PE 文件头


    std::vector<uint8_t> exeFile;
    auto writeData = [&](const void *ptr, size_t size) {
        const uint8_t *p = static_cast<const uint8_t *>(ptr);
        exeFile.insert(exeFile.end(), p, p + size);
    };

    // 1. DOS 头
    IMAGE_DOS_HEADER dosHeader = {0};
    dosHeader.e_magic = IMAGE_DOS_SIGNATURE;
    dosHeader.e_lfanew = sizeof(IMAGE_DOS_HEADER);
    writeData(&dosHeader, sizeof(IMAGE_DOS_HEADER));

    // 2. NT 头
    IMAGE_NT_HEADERS32 ntHeaders = {0};
    ntHeaders.Signature = IMAGE_NT_SIGNATURE;
    ntHeaders.FileHeader.Machine = IMAGE_FILE_MACHINE_I386;
    ntHeaders.FileHeader.NumberOfSections = 1;
    ntHeaders.FileHeader.SizeOfOptionalHeader = sizeof(IMAGE_OPTIONAL_HEADER32);
    ntHeaders.FileHeader.Characteristics = IMAGE_FILE_EXECUTABLE_IMAGE | IMAGE_FILE_32BIT_MACHINE;

    ntHeaders.OptionalHeader.Magic = IMAGE_NT_OPTIONAL_HDR32_MAGIC;
    ntHeaders.OptionalHeader.AddressOfEntryPoint = 0x1060;
    ntHeaders.OptionalHeader.ImageBase = 0x400000;
    ntHeaders.OptionalHeader.SectionAlignment = 0x1000;
    ntHeaders.OptionalHeader.FileAlignment = 0x200;
    ntHeaders.OptionalHeader.MajorSubsystemVersion = 5;
    ntHeaders.OptionalHeader.MinorSubsystemVersion = 1;
    ntHeaders.OptionalHeader.SizeOfImage = 0x11000;
    ntHeaders.OptionalHeader.SizeOfHeaders = 0x200;
    ntHeaders.OptionalHeader.Subsystem = IMAGE_SUBSYSTEM_WINDOWS_CUI;
    ntHeaders.OptionalHeader.NumberOfRvaAndSizes = 16;
    ntHeaders.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress = 0x1018;
    ntHeaders.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].Size = 40;
    writeData(&ntHeaders, sizeof(IMAGE_NT_HEADERS32));

    // .text)
    IMAGE_SECTION_HEADER section = {0};
    memcpy(section.Name, ".text", 5);
    section.VirtualAddress = 0x1000;
    section.Misc.VirtualSize = 0x10000;
    section.SizeOfRawData = (code.size() + 0x1FF) & ~0x1FF;
    section.PointerToRawData = 0x200;
    section.Characteristics = IMAGE_SCN_MEM_EXECUTE | IMAGE_SCN_MEM_READ | IMAGE_SCN_MEM_WRITE;
    writeData(&section, sizeof(IMAGE_SECTION_HEADER));

    // 4. 将整个文件头用 0 填充对齐到 0x200 (512字节)
    while (exeFile.size() < 0x200) exeFile.push_back(0);

    // 5. 拼入我们准备好的核心代码数组
    exeFile.insert(exeFile.end(), code.begin(), code.end());

    // 6. 【修复 4：解决报错的终极杀器】！
    // 物理文件尾部补 0 对齐！如果代码不足 512 字节，必须用 0 填满，不能缺斤少两！
    while (exeFile.size() < 0x200 + section.SizeOfRawData) {
        exeFile.push_back(0);
    }

    std::ofstream file(outputFilename, std::ios::binary);
    file.write(reinterpret_cast<const char *>(exeFile.data()), exeFile.size());
    file.close();
}
