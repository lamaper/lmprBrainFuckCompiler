//
// Created by lamaper on 2026/3/23.
//
#include "backend_pe.h"

void BackendPE::generateExe(const std::vector<Instruction>& ir, const std::string& outputFilename) {
    constexpr uint32_t imageBase = 0x400000;
    constexpr uint32_t fileAlignment = 0x200;
    constexpr uint32_t sectionAlignment = 0x1000;
    constexpr uint32_t textRva = 0x1000;
    constexpr uint32_t tapeSize = 0x8000;
    constexpr uint16_t sectionCount = 3;
    constexpr uint32_t headersSize = 0x200;

    auto alignUp = [](uint32_t value, uint32_t alignment) {
        return (value + alignment - 1) & ~(alignment - 1);
    };

    std::vector<uint8_t> importData;
    auto addImport32 = [&](uint32_t value) {
        importData.push_back(value & 0xFF);
        importData.push_back((value >> 8) & 0xFF);
        importData.push_back((value >> 16) & 0xFF);
        importData.push_back((value >> 24) & 0xFF);
    };
    auto addImport16 = [&](uint16_t value) {
        importData.push_back(value & 0xFF);
        importData.push_back((value >> 8) & 0xFF);
    };
    auto addImportStr = [&](const char* s) {
        while (*s) {
            importData.push_back(*s++);
        }
        importData.push_back(0);
        while (importData.size() % 4 != 0) {
            importData.push_back(0);
        }
    };
    auto patchImport32 = [&](size_t offset, uint32_t value) {
        importData[offset] = value & 0xFF;
        importData[offset + 1] = (value >> 8) & 0xFF;
        importData[offset + 2] = (value >> 16) & 0xFF;
        importData[offset + 3] = (value >> 24) & 0xFF;
    };

    const size_t importLookupTableOffset = importData.size();
    addImport32(0);
    addImport32(0);
    addImport32(0);
    addImport32(0);

    const size_t importAddressTableOffset = importData.size();
    addImport32(0);
    addImport32(0);
    addImport32(0);
    addImport32(0);

    const size_t importDescriptorOffset = importData.size();
    addImport32(0);
    addImport32(0);
    addImport32(0);
    addImport32(0);
    addImport32(0);

    addImport32(0);
    addImport32(0);
    addImport32(0);
    addImport32(0);
    addImport32(0);

    const size_t dllNameOffset = importData.size();
    addImportStr("msvcrt.dll");

    const size_t putcharNameOffset = importData.size();
    addImport16(0);
    addImportStr("putchar");

    const size_t getcharNameOffset = importData.size();
    addImport16(0);
    addImportStr("getchar");

    const size_t exitNameOffset = importData.size();
    addImport16(0);
    addImportStr("exit");

    std::vector<uint8_t> code;
    auto addCode32 = [&](uint32_t value) {
        code.push_back(value & 0xFF);
        code.push_back((value >> 8) & 0xFF);
        code.push_back((value >> 16) & 0xFF);
        code.push_back((value >> 24) & 0xFF);
    };
    auto patchCode32 = [&](size_t offset, uint32_t value) {
        code[offset] = value & 0xFF;
        code[offset + 1] = (value >> 8) & 0xFF;
        code[offset + 2] = (value >> 16) & 0xFF;
        code[offset + 3] = (value >> 24) & 0xFF;
    };

    const size_t entryPointOffset = code.size();
    code.push_back(0x55); // push ebp
    code.push_back(0x89);
    code.push_back(0xE5); // mov ebp, esp
    code.push_back(0xBF); // mov edi, tape
    const size_t tapePointerImmediateOffset = code.size();
    addCode32(0);

    std::vector<size_t> putcharIatReferences;
    std::vector<size_t> getcharIatReferences;
    std::vector<size_t> exitIatReferences;
    std::stack<size_t> jumpStack;

    for (const auto& inst : ir) {
        switch (inst.type) {
            case OpType::Add:
                if (inst.argument > 0) {
                    code.push_back(0x80);
                    code.push_back(0x07); // add byte ptr [edi], imm8
                    code.push_back(static_cast<uint8_t>(inst.argument));
                } else {
                    code.push_back(0x80);
                    code.push_back(0x2F); // sub byte ptr [edi], imm8
                    code.push_back(static_cast<uint8_t>(-inst.argument));
                }
                break;
            case OpType::Move:
                if (inst.argument > 0) {
                    code.push_back(0x81);
                    code.push_back(0xC7); // add edi, imm32
                    addCode32(inst.argument);
                } else {
                    code.push_back(0x81);
                    code.push_back(0xEF); // sub edi, imm32
                    addCode32(-inst.argument);
                }
                break;
            case OpType::SetZero:
                code.push_back(0xC6);
                code.push_back(0x07);
                code.push_back(0x00); // mov byte ptr [edi], 0
                break;
            case OpType::Input:
                code.push_back(0xFF);
                code.push_back(0x15); // call dword ptr [getchar]
                getcharIatReferences.push_back(code.size());
                addCode32(0);
                code.push_back(0x88);
                code.push_back(0x07); // mov byte ptr [edi], al
                break;
            case OpType::Output:
                code.push_back(0x0F);
                code.push_back(0xBE);
                code.push_back(0x07); // movsx eax, byte ptr [edi]
                code.push_back(0x50); // push eax
                code.push_back(0xFF);
                code.push_back(0x15); // call dword ptr [putchar]
                putcharIatReferences.push_back(code.size());
                addCode32(0);
                code.push_back(0x83);
                code.push_back(0xC4);
                code.push_back(0x04); // add esp, 4
                break;
            case OpType::LoopStart:
                code.push_back(0x80);
                code.push_back(0x3F);
                code.push_back(0x00); // cmp byte ptr [edi], 0
                code.push_back(0x0F);
                code.push_back(0x84); // jz rel32
                jumpStack.push(code.size());
                addCode32(0);
                break;
            case OpType::LoopEnd: {
                const size_t forwardPatchOffset = jumpStack.top();
                jumpStack.pop();

                code.push_back(0x80);
                code.push_back(0x3F);
                code.push_back(0x00); // cmp byte ptr [edi], 0
                code.push_back(0x0F);
                code.push_back(0x85); // jnz rel32
                const size_t backwardPatchOffset = code.size();
                addCode32(0);

                const int backwardJump =
                    static_cast<int>(forwardPatchOffset + 4) - static_cast<int>(backwardPatchOffset + 4);
                const int forwardJump =
                    static_cast<int>(backwardPatchOffset + 4) - static_cast<int>(forwardPatchOffset + 4);

                patchCode32(forwardPatchOffset, static_cast<uint32_t>(forwardJump));
                patchCode32(backwardPatchOffset, static_cast<uint32_t>(backwardJump));
                break;
            }
            default:
                break;
        }
    }

    code.push_back(0x6A);
    code.push_back(0x00); // push 0
    code.push_back(0xFF);
    code.push_back(0x15); // call dword ptr [exit]
    exitIatReferences.push_back(code.size());
    addCode32(0);

    const uint32_t textVirtualSize = static_cast<uint32_t>(code.size());
    const uint32_t textRawSize = alignUp(textVirtualSize, fileAlignment);
    const uint32_t idataRva = alignUp(textRva + textVirtualSize, sectionAlignment);
    const uint32_t idataVirtualSize = static_cast<uint32_t>(importData.size());
    const uint32_t idataRawSize = alignUp(idataVirtualSize, fileAlignment);
    const uint32_t bssRva = alignUp(idataRva + idataVirtualSize, sectionAlignment);
    const uint32_t sizeOfImage = alignUp(bssRva + tapeSize, sectionAlignment);

    auto importRva = [&](size_t offset) {
        return idataRva + static_cast<uint32_t>(offset);
    };
    auto importVa = [&](size_t offset) {
        return imageBase + importRva(offset);
    };

    patchImport32(importLookupTableOffset, importRva(putcharNameOffset));
    patchImport32(importLookupTableOffset + sizeof(uint32_t), importRva(getcharNameOffset));
    patchImport32(importLookupTableOffset + sizeof(uint32_t) * 2, importRva(exitNameOffset));

    patchImport32(importAddressTableOffset, importRva(putcharNameOffset));
    patchImport32(importAddressTableOffset + sizeof(uint32_t), importRva(getcharNameOffset));
    patchImport32(importAddressTableOffset + sizeof(uint32_t) * 2, importRva(exitNameOffset));

    patchImport32(importDescriptorOffset, importRva(importLookupTableOffset));
    patchImport32(importDescriptorOffset + 12, importRva(dllNameOffset));
    patchImport32(importDescriptorOffset + 16, importRva(importAddressTableOffset));

    const uint32_t putcharIatVa = importVa(importAddressTableOffset);
    const uint32_t getcharIatVa = importVa(importAddressTableOffset + sizeof(uint32_t));
    const uint32_t exitIatVa = importVa(importAddressTableOffset + sizeof(uint32_t) * 2);
    const uint32_t tapeVa = imageBase + bssRva;

    patchCode32(tapePointerImmediateOffset, tapeVa);
    for (size_t offset : putcharIatReferences) {
        patchCode32(offset, putcharIatVa);
    }
    for (size_t offset : getcharIatReferences) {
        patchCode32(offset, getcharIatVa);
    }
    for (size_t offset : exitIatReferences) {
        patchCode32(offset, exitIatVa);
    }

    const uint32_t textRawPointer = headersSize;
    const uint32_t idataRawPointer = textRawPointer + textRawSize;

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
    ntHeaders.FileHeader.NumberOfSections = sectionCount;
    ntHeaders.FileHeader.SizeOfOptionalHeader = sizeof(IMAGE_OPTIONAL_HEADER32);
    ntHeaders.FileHeader.Characteristics = IMAGE_FILE_EXECUTABLE_IMAGE | IMAGE_FILE_32BIT_MACHINE;

    ntHeaders.OptionalHeader.Magic = IMAGE_NT_OPTIONAL_HDR32_MAGIC;
    ntHeaders.OptionalHeader.AddressOfEntryPoint = textRva + static_cast<uint32_t>(entryPointOffset);
    ntHeaders.OptionalHeader.ImageBase = imageBase;
    ntHeaders.OptionalHeader.SectionAlignment = sectionAlignment;
    ntHeaders.OptionalHeader.FileAlignment = fileAlignment;
    ntHeaders.OptionalHeader.MajorSubsystemVersion = 5;
    ntHeaders.OptionalHeader.MinorSubsystemVersion = 1;
    ntHeaders.OptionalHeader.SizeOfCode = textRawSize;
    ntHeaders.OptionalHeader.SizeOfInitializedData = idataRawSize;
    ntHeaders.OptionalHeader.SizeOfUninitializedData = tapeSize;
    ntHeaders.OptionalHeader.BaseOfCode = textRva;
    ntHeaders.OptionalHeader.BaseOfData = idataRva;
    ntHeaders.OptionalHeader.SizeOfImage = sizeOfImage;
    ntHeaders.OptionalHeader.SizeOfHeaders = headersSize;
    ntHeaders.OptionalHeader.Subsystem = IMAGE_SUBSYSTEM_WINDOWS_CUI;
    ntHeaders.OptionalHeader.NumberOfRvaAndSizes = 16;
    ntHeaders.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress = importRva(importDescriptorOffset);
    ntHeaders.OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].Size =
        sizeof(IMAGE_IMPORT_DESCRIPTOR) * 2;
    writeData(&ntHeaders, sizeof(IMAGE_NT_HEADERS32));

    IMAGE_SECTION_HEADER textSection = {0};
    memcpy(textSection.Name, ".text", 5);
    textSection.Misc.VirtualSize = textVirtualSize;
    textSection.VirtualAddress = textRva;
    textSection.SizeOfRawData = textRawSize;
    textSection.PointerToRawData = textRawPointer;
    textSection.Characteristics = IMAGE_SCN_CNT_CODE | IMAGE_SCN_MEM_EXECUTE | IMAGE_SCN_MEM_READ;
    writeData(&textSection, sizeof(IMAGE_SECTION_HEADER));

    IMAGE_SECTION_HEADER idataSection = {0};
    memcpy(idataSection.Name, ".idata", 6);
    idataSection.Misc.VirtualSize = idataVirtualSize;
    idataSection.VirtualAddress = idataRva;
    idataSection.SizeOfRawData = idataRawSize;
    idataSection.PointerToRawData = idataRawPointer;
    idataSection.Characteristics = IMAGE_SCN_CNT_INITIALIZED_DATA | IMAGE_SCN_MEM_READ | IMAGE_SCN_MEM_WRITE;
    writeData(&idataSection, sizeof(IMAGE_SECTION_HEADER));

    IMAGE_SECTION_HEADER bssSection = {0};
    memcpy(bssSection.Name, ".bss", 4);
    bssSection.Misc.VirtualSize = tapeSize;
    bssSection.VirtualAddress = bssRva;
    bssSection.SizeOfRawData = 0;
    bssSection.PointerToRawData = 0;
    bssSection.Characteristics = IMAGE_SCN_CNT_UNINITIALIZED_DATA | IMAGE_SCN_MEM_READ | IMAGE_SCN_MEM_WRITE;
    writeData(&bssSection, sizeof(IMAGE_SECTION_HEADER));

    while (exeFile.size() < headersSize) {
        exeFile.push_back(0);
    }

    exeFile.insert(exeFile.end(), code.begin(), code.end());
    while (exeFile.size() < textRawPointer + textRawSize) {
        exeFile.push_back(0);
    }

    exeFile.insert(exeFile.end(), importData.begin(), importData.end());
    while (exeFile.size() < idataRawPointer + idataRawSize) {
        exeFile.push_back(0);
    }

    std::ofstream file(outputFilename, std::ios::binary);
    file.write(reinterpret_cast<const char*>(exeFile.data()), exeFile.size());
    file.close();
}
