//
// Created by lamaper on 2026/3/24.
//

#include "backend_peb.h"
#include "exceptions.h"
#include "shellcode_prologue.h"

#include <fstream>
#include <stack>
#include <stdexcept>
#include <cstdlib>
#include <ctime>
#include <windows.h>

void BackendPEB::generateExe(const std::vector<Instruction>& ir, const std::string& outputFilename) {
    constexpr uint32_t imageBase = 0x400000;
    constexpr uint32_t sectionRva = 0x1000;
    constexpr uint32_t sectionAlignment = 0x1000;
    constexpr uint32_t fileAlignment = 0x200;
    constexpr uint32_t headersSize = 0x200;
    constexpr uint32_t sectionVirtualSize = 0x20000;
    constexpr uint32_t sizeOfImage = sectionRva + sectionVirtualSize;
    constexpr uint32_t kernel32SlotVa = 0x407FEC;
    constexpr uint32_t exitProcessSlotVa = 0x407FF0;
    constexpr uint32_t stdinHandleSlotVa = 0x407FF8;
    constexpr uint32_t savedEspSlotVa = 0x407FFC;
    constexpr uint32_t reservedScratchVa = kernel32SlotVa;
    constexpr size_t decryptLengthImmediateOffset = 5;
    constexpr size_t decryptXorImmediateOffset = 11;
    constexpr size_t maxPayloadSize = reservedScratchVa - (imageBase + sectionRva);

    std::vector<uint8_t> code;
    
    srand(static_cast<unsigned int>(time(nullptr)));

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
       
        if (rand() % 100 < 30) {
            code.push_back(0xEB); 
            code.push_back(0x01); 
            code.push_back(0xE8);
        }

        switch (inst.type) {
            case OpType::Add:
                if (inst.argument > 0) {
                    code.push_back(0x80);
                    code.push_back(0x07); 
                    code.push_back(static_cast<uint8_t>(inst.argument));
                } else {
                    code.push_back(0x80);
                    code.push_back(0x2F); 
                    code.push_back(static_cast<uint8_t>(-inst.argument));
                }
                break;
            case OpType::Move:
                if (inst.argument > 0) {
                    code.push_back(0x81);
                    code.push_back(0xC7); 
                    add32(inst.argument);
                } else {
                    code.push_back(0x81);
                    code.push_back(0xEF); 
                    add32(-inst.argument);
                }
                break;
            case OpType::SetZero:
                code.push_back(0xC6);
                code.push_back(0x07);
                code.push_back(0x00); 
                break;
            case OpType::Output:
                code.push_back(0x6A); code.push_back(0x00); 
                code.push_back(0x89); code.push_back(0xE0); 
                code.push_back(0x6A); code.push_back(0x00); 
                code.push_back(0x50);                       
                code.push_back(0x6A); code.push_back(0x01); 
                code.push_back(0x57);                       
                code.push_back(0x56);                       
                code.push_back(0xFF); code.push_back(0xD5); 
                code.push_back(0x58);                       
                break;
            case OpType::Input:
                code.push_back(0x6A); code.push_back(0x00); 
                code.push_back(0x89); code.push_back(0xE0); 
                code.push_back(0x6A); code.push_back(0x00); 
                code.push_back(0x50);                       
                code.push_back(0x6A); code.push_back(0x01); 
                code.push_back(0x57);                       
                code.push_back(0xFF); code.push_back(0x35); 
                add32(stdinHandleSlotVa);
                code.push_back(0xFF); code.push_back(0xD3); 
                code.push_back(0x85); code.push_back(0xC0); 
                code.push_back(0x74); code.push_back(0x06); 
                code.push_back(0x83); code.push_back(0x3C); 
                code.push_back(0x24); code.push_back(0x01);
                code.push_back(0x74); code.push_back(0x03); 
                code.push_back(0xC6); code.push_back(0x07); 
                code.push_back(0x00);
                code.push_back(0x58);                       
                break;
            case OpType::LoopStart:
                code.push_back(0x80);
                code.push_back(0x3F);
                code.push_back(0x00);                       
                code.push_back(0x0F);
                code.push_back(0x84);
                jumpStack.push(code.size());
                add32(0);                                   
                break;
            case OpType::LoopEnd: {
                size_t offsetPos = jumpStack.top();
                jumpStack.pop();
                code.push_back(0x80);
                code.push_back(0x3F);
                code.push_back(0x00);                       
                code.push_back(0x0F);
                code.push_back(0x85);
                size_t currentOffsetPos = code.size();
                add32(0);                                   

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

    code.push_back(0x8B);
    code.push_back(0x25);
    add32(savedEspSlotVa);
    code.push_back(0x6A);
    code.push_back(0x00);
    code.push_back(0xA1);
    add32(exitProcessSlotVa);
    code.push_back(0xFF);
    code.push_back(0xD0);

    uint8_t xor_key = static_cast<uint8_t>((rand() % 255) + 1);


    for (size_t i = 0; i < code.size(); ++i) {
        code[i] ^= xor_key;
    }

    std::vector<uint8_t> final_code = {
        0xEB, 0x0F,                        
        // decrypt:
        0x5E,                               // pop esi
        0x56,                               // push esi
        0xB9, 0x00, 0x00, 0x00, 0x00,       // mov ecx, 0x00000000
        // decode_loop:
        0x80, 0x36, 0x00,                   // xor byte ptr [esi], 0x00
        0x46,                               // inc esi
        0x49,                               // dec ecx
        0x75, 0xF9,                         // jnz decode_loop
        0xC3,                               // ret
        // get_payload:
        0xE8, 0xEC, 0xFF, 0xFF, 0xFF        // call decrypt
    };

    const uint32_t payload_size = static_cast<uint32_t>(code.size());
    final_code[decryptLengthImmediateOffset] = payload_size & 0xFF;
    final_code[decryptLengthImmediateOffset + 1] = (payload_size >> 8) & 0xFF;
    final_code[decryptLengthImmediateOffset + 2] = (payload_size >> 16) & 0xFF;
    final_code[decryptLengthImmediateOffset + 3] = (payload_size >> 24) & 0xFF;
    final_code[decryptXorImmediateOffset] = xor_key;

    final_code.insert(final_code.end(), code.begin(), code.end());
    code = final_code;

    if (code.size() > maxPayloadSize) {
        throw BackendError(
            "PEB backend payload is too large and would overwrite the reserved scratch/tape area near 0x407FEC/0x408000.");
    }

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
    ntHeaders.OptionalHeader.AddressOfEntryPoint = sectionRva;
    ntHeaders.OptionalHeader.ImageBase = imageBase;
    ntHeaders.OptionalHeader.SectionAlignment = sectionAlignment;
    ntHeaders.OptionalHeader.FileAlignment = fileAlignment;
    ntHeaders.OptionalHeader.MajorSubsystemVersion = 5;
    ntHeaders.OptionalHeader.MinorSubsystemVersion = 1;
    ntHeaders.OptionalHeader.SizeOfImage = sizeOfImage;
    ntHeaders.OptionalHeader.SizeOfHeaders = headersSize;
    ntHeaders.OptionalHeader.Subsystem = IMAGE_SUBSYSTEM_WINDOWS_CUI;
    ntHeaders.OptionalHeader.NumberOfRvaAndSizes = 16;
    writeData(&ntHeaders, sizeof(IMAGE_NT_HEADERS32));

    IMAGE_SECTION_HEADER section = {0};
    memcpy(section.Name, ".lmprbfc", 8);
    section.VirtualAddress = sectionRva;
    section.Misc.VirtualSize = sectionVirtualSize;
    section.SizeOfRawData = (static_cast<uint32_t>(code.size()) + (fileAlignment - 1)) & ~(fileAlignment - 1);
    section.PointerToRawData = headersSize;
    section.Characteristics = IMAGE_SCN_MEM_EXECUTE | IMAGE_SCN_MEM_READ | IMAGE_SCN_MEM_WRITE;
    writeData(&section, sizeof(IMAGE_SECTION_HEADER));

    while (exeFile.size() < headersSize) exeFile.push_back(0);
    exeFile.insert(exeFile.end(), code.begin(), code.end());
    while (exeFile.size() < headersSize + section.SizeOfRawData) exeFile.push_back(0);

    std::ofstream file(outputFilename, std::ios::binary);
    file.write(reinterpret_cast<const char*>(exeFile.data()), exeFile.size());
    file.close();
}
