//
// Created by lamaper on 2026/3/23.
//
#include "backend_pe.h"

namespace {

void generateExeImpl(
    const std::vector<Instruction>& ir,
    const std::string& outputFilename,
    const PEDebugOptions& debugOptions) {
    constexpr uint32_t imageBase = 0x400000;
    constexpr uint32_t fileAlignment = 0x200;
    constexpr uint32_t sectionAlignment = 0x1000;
    constexpr uint32_t textRva = 0x1000;
    constexpr uint16_t sectionCount = 3;
    constexpr uint32_t headersSize = 0x200;
    constexpr uint32_t minTapeSize = 0x10000000;
    constexpr uint32_t tapeHeadroom = 0x04000000;
    constexpr int32_t stdoutHandleValue = -11;
    constexpr int32_t stdinHandleValue = -10;
    constexpr uint32_t debugScratchSize = 0x1000;
    constexpr uint32_t memCommitReserve = 0x3000;
    constexpr uint32_t pageReadWrite = 0x04;

    auto alignUp = [](uint32_t value, uint32_t alignment) {
        return (value + alignment - 1) & ~(alignment - 1);
    };

    int32_t pointer = 0;
    int32_t minPointer = 0;
    int32_t maxPointer = 0;
    for (const auto& inst : ir) {
        if (inst.type != OpType::Move) {
            continue;
        }

        pointer += inst.argument;
        if (pointer < minPointer) {
            minPointer = pointer;
        }
        if (pointer > maxPointer) {
            maxPointer = pointer;
        }
    }

    const bool enableInstrumentation = debugOptions.enableInstrumentation;
    const uint32_t scratchSize = debugScratchSize;
    const uint32_t tapeSpan = static_cast<uint32_t>(maxPointer - minPointer + 1);
    const uint32_t tapeSize = alignUp(
        tapeSpan + tapeHeadroom * 2 > minTapeSize ? tapeSpan + tapeHeadroom * 2 : minTapeSize,
        sectionAlignment);
    const uint32_t tapeBaseOffset = tapeHeadroom + (minPointer < 0 ? static_cast<uint32_t>(-minPointer) : 0);
    constexpr uint32_t allocBaseSlotOffset = 0;
    constexpr uint32_t allocEndSlotOffset = 4;
    constexpr uint32_t debugBudgetSlotOffset = 8;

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
    addImport32(0);
    addImport32(0);

    const size_t importAddressTableOffset = importData.size();
    addImport32(0);
    addImport32(0);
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
    addImportStr("kernel32.dll");

    const size_t getStdHandleNameOffset = importData.size();
    addImport16(0);
    addImportStr("GetStdHandle");

    const size_t writeFileNameOffset = importData.size();
    addImport16(0);
    addImportStr("WriteFile");

    const size_t readFileNameOffset = importData.size();
    addImport16(0);
    addImportStr("ReadFile");

    const size_t virtualAllocNameOffset = importData.size();
    addImport16(0);
    addImportStr("VirtualAlloc");

    const size_t exitProcessNameOffset = importData.size();
    addImport16(0);
    addImportStr("ExitProcess");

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

    std::vector<size_t> getStdHandleIatReferences;
    std::vector<size_t> writeFileIatReferences;
    std::vector<size_t> readFileIatReferences;
    std::vector<size_t> virtualAllocIatReferences;
    std::vector<size_t> exitProcessIatReferences;
    std::vector<size_t> budgetSlotReferences;
    std::vector<size_t> allocBaseSlotReferences;
    std::vector<size_t> allocEndSlotReferences;
    std::stack<size_t> jumpStack;

    code.push_back(0x6A);
    code.push_back(pageReadWrite); // push PAGE_READWRITE
    code.push_back(0x68);
    addCode32(memCommitReserve); // push MEM_COMMIT | MEM_RESERVE
    code.push_back(0x68);
    addCode32(tapeSize); // push dwSize
    code.push_back(0x6A);
    code.push_back(0x00); // push lpAddress = nullptr
    code.push_back(0xFF);
    code.push_back(0x15); // call dword ptr [VirtualAlloc]
    virtualAllocIatReferences.push_back(code.size());
    addCode32(0);

    code.push_back(0x85);
    code.push_back(0xC0); // test eax, eax
    code.push_back(0x75);
    code.push_back(0x0B); // jnz alloc_ok
    code.push_back(0x68);
    addCode32(0xE4000001u);
    code.push_back(0xFF);
    code.push_back(0x15); // call dword ptr [ExitProcess]
    exitProcessIatReferences.push_back(code.size());
    addCode32(0);

    code.push_back(0xA3); // mov [allocBase], eax
    allocBaseSlotReferences.push_back(code.size());
    addCode32(0);
    code.push_back(0x89);
    code.push_back(0xC7); // mov edi, eax
    code.push_back(0x81);
    code.push_back(0xC7); // add edi, tapeBaseOffset
    addCode32(tapeBaseOffset);
    code.push_back(0x05); // add eax, tapeSize
    addCode32(tapeSize);
    code.push_back(0xA3); // mov [allocEnd], eax
    allocEndSlotReferences.push_back(code.size());
    addCode32(0);

    code.push_back(0x6A);
    code.push_back(static_cast<uint8_t>(stdoutHandleValue)); // push STD_OUTPUT_HANDLE
    code.push_back(0xFF);
    code.push_back(0x15); // call dword ptr [GetStdHandle]
    getStdHandleIatReferences.push_back(code.size());
    addCode32(0);
    code.push_back(0x89);
    code.push_back(0xC6); // mov esi, eax

    code.push_back(0x6A);
    code.push_back(static_cast<uint8_t>(stdinHandleValue)); // push STD_INPUT_HANDLE
    code.push_back(0xFF);
    code.push_back(0x15); // call dword ptr [GetStdHandle]
    getStdHandleIatReferences.push_back(code.size());
    addCode32(0);
    code.push_back(0x89);
    code.push_back(0xC3); // mov ebx, eax

    if (enableInstrumentation) {
        code.push_back(0xC7);
        code.push_back(0x05); // mov dword ptr [budget], imm32
        budgetSlotReferences.push_back(code.size());
        addCode32(0);
        addCode32(debugOptions.stepBudget);
    }

    for (size_t instIndex = 0; instIndex < ir.size(); ++instIndex) {
        const auto& inst = ir[instIndex];
        if (enableInstrumentation) {
            const uint32_t timeoutExitCode = 0xE1000000u | (static_cast<uint32_t>(instIndex) & 0x00FFFFFFu);
            code.push_back(0x83);
            code.push_back(0x2D); // sub dword ptr [budget], 1
            budgetSlotReferences.push_back(code.size());
            addCode32(0);
            code.push_back(0x01);
            code.push_back(0x75);
            code.push_back(0x0B); // jnz continue
            code.push_back(0x68); // push timeoutExitCode
            addCode32(timeoutExitCode);
            code.push_back(0xFF);
            code.push_back(0x15); // call dword ptr [ExitProcess]
            exitProcessIatReferences.push_back(code.size());
            addCode32(0);
        }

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
                    addCode32(static_cast<uint32_t>(inst.argument));
                } else {
                    code.push_back(0x81);
                    code.push_back(0xEF); // sub edi, imm32
                    addCode32(static_cast<uint32_t>(-inst.argument));
                }
                if (enableInstrumentation) {
                    const uint32_t lowBoundExitCode = 0xE2000000u | (static_cast<uint32_t>(instIndex) & 0x00FFFFFFu);
                    const uint32_t highBoundExitCode = 0xE3000000u | (static_cast<uint32_t>(instIndex) & 0x00FFFFFFu);

                    code.push_back(0x3B);
                    code.push_back(0x3D); // cmp edi, dword ptr [allocBase]
                    allocBaseSlotReferences.push_back(code.size());
                    addCode32(0);
                    code.push_back(0x73);
                    code.push_back(0x0B); // jae skip_low_bound_fail
                    code.push_back(0x68);
                    addCode32(lowBoundExitCode);
                    code.push_back(0xFF);
                    code.push_back(0x15); // call dword ptr [ExitProcess]
                    exitProcessIatReferences.push_back(code.size());
                    addCode32(0);

                    code.push_back(0x3B);
                    code.push_back(0x3D); // cmp edi, dword ptr [allocEnd]
                    allocEndSlotReferences.push_back(code.size());
                    addCode32(0);
                    code.push_back(0x72);
                    code.push_back(0x0B); // jb skip_high_bound_fail
                    code.push_back(0x68);
                    addCode32(highBoundExitCode);
                    code.push_back(0xFF);
                    code.push_back(0x15); // call dword ptr [ExitProcess]
                    exitProcessIatReferences.push_back(code.size());
                    addCode32(0);
                }
                break;
            case OpType::SetZero:
                code.push_back(0xC6);
                code.push_back(0x07);
                code.push_back(0x00); // mov byte ptr [edi], 0
                break;
            case OpType::Input:
                code.push_back(0x6A);
                code.push_back(0x00); // push 0
                code.push_back(0x89);
                code.push_back(0xE0); // mov eax, esp
                code.push_back(0x6A);
                code.push_back(0x00); // push 0
                code.push_back(0x50); // push eax
                code.push_back(0x6A);
                code.push_back(0x01); // push 1
                code.push_back(0x57); // push edi
                code.push_back(0x53); // push ebx
                code.push_back(0xFF);
                code.push_back(0x15); // call dword ptr [ReadFile]
                readFileIatReferences.push_back(code.size());
                addCode32(0);
                code.push_back(0x85);
                code.push_back(0xC0); // test eax, eax
                code.push_back(0x74);
                code.push_back(0x06); // jz zero_cell
                code.push_back(0x83);
                code.push_back(0x3C);
                code.push_back(0x24);
                code.push_back(0x01); // cmp dword ptr [esp], 1
                code.push_back(0x74);
                code.push_back(0x03); // je keep_input
                code.push_back(0xC6);
                code.push_back(0x07);
                code.push_back(0x00); // mov [edi], 0
                code.push_back(0x58); // pop eax
                break;
            case OpType::Output:
                code.push_back(0x6A);
                code.push_back(0x00); // push 0
                code.push_back(0x89);
                code.push_back(0xE0); // mov eax, esp
                code.push_back(0x6A);
                code.push_back(0x00); // push 0
                code.push_back(0x50); // push eax
                code.push_back(0x6A);
                code.push_back(0x01); // push 1
                code.push_back(0x57); // push edi
                code.push_back(0x56); // push esi
                code.push_back(0xFF);
                code.push_back(0x15); // call dword ptr [WriteFile]
                writeFileIatReferences.push_back(code.size());
                addCode32(0);
                code.push_back(0x58); // pop eax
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
    code.push_back(0x15); // call dword ptr [ExitProcess]
    exitProcessIatReferences.push_back(code.size());
    addCode32(0);

    const uint32_t textVirtualSize = static_cast<uint32_t>(code.size());
    const uint32_t textRawSize = alignUp(textVirtualSize, fileAlignment);
    const uint32_t idataRva = alignUp(textRva + textVirtualSize, sectionAlignment);
    const uint32_t idataVirtualSize = static_cast<uint32_t>(importData.size());
    const uint32_t idataRawSize = alignUp(idataVirtualSize, fileAlignment);
    const uint32_t bssRva = alignUp(idataRva + idataVirtualSize, sectionAlignment);
    const uint32_t bssVirtualSize = scratchSize;
    const uint32_t sizeOfImage = alignUp(bssRva + bssVirtualSize, sectionAlignment);

    auto importRva = [&](size_t offset) {
        return idataRva + static_cast<uint32_t>(offset);
    };
    auto importVa = [&](size_t offset) {
        return imageBase + importRva(offset);
    };

    patchImport32(importLookupTableOffset, importRva(getStdHandleNameOffset));
    patchImport32(importLookupTableOffset + sizeof(uint32_t), importRva(writeFileNameOffset));
    patchImport32(importLookupTableOffset + sizeof(uint32_t) * 2, importRva(readFileNameOffset));
    patchImport32(importLookupTableOffset + sizeof(uint32_t) * 3, importRva(virtualAllocNameOffset));
    patchImport32(importLookupTableOffset + sizeof(uint32_t) * 4, importRva(exitProcessNameOffset));

    patchImport32(importAddressTableOffset, importRva(getStdHandleNameOffset));
    patchImport32(importAddressTableOffset + sizeof(uint32_t), importRva(writeFileNameOffset));
    patchImport32(importAddressTableOffset + sizeof(uint32_t) * 2, importRva(readFileNameOffset));
    patchImport32(importAddressTableOffset + sizeof(uint32_t) * 3, importRva(virtualAllocNameOffset));
    patchImport32(importAddressTableOffset + sizeof(uint32_t) * 4, importRva(exitProcessNameOffset));

    patchImport32(importDescriptorOffset, importRva(importLookupTableOffset));
    patchImport32(importDescriptorOffset + 12, importRva(dllNameOffset));
    patchImport32(importDescriptorOffset + 16, importRva(importAddressTableOffset));

    const uint32_t getStdHandleIatVa = importVa(importAddressTableOffset);
    const uint32_t writeFileIatVa = importVa(importAddressTableOffset + sizeof(uint32_t));
    const uint32_t readFileIatVa = importVa(importAddressTableOffset + sizeof(uint32_t) * 2);
    const uint32_t virtualAllocIatVa = importVa(importAddressTableOffset + sizeof(uint32_t) * 3);
    const uint32_t exitProcessIatVa = importVa(importAddressTableOffset + sizeof(uint32_t) * 4);
    const uint32_t bssVa = imageBase + bssRva;
    const uint32_t allocBaseSlotVa = bssVa + allocBaseSlotOffset;
    const uint32_t allocEndSlotVa = bssVa + allocEndSlotOffset;
    const uint32_t debugBudgetVa = bssVa + debugBudgetSlotOffset;

    for (size_t offset : getStdHandleIatReferences) {
        patchCode32(offset, getStdHandleIatVa);
    }
    for (size_t offset : writeFileIatReferences) {
        patchCode32(offset, writeFileIatVa);
    }
    for (size_t offset : readFileIatReferences) {
        patchCode32(offset, readFileIatVa);
    }
    for (size_t offset : virtualAllocIatReferences) {
        patchCode32(offset, virtualAllocIatVa);
    }
    for (size_t offset : exitProcessIatReferences) {
        patchCode32(offset, exitProcessIatVa);
    }
    for (size_t offset : budgetSlotReferences) {
        patchCode32(offset, debugBudgetVa);
    }
    for (size_t offset : allocBaseSlotReferences) {
        patchCode32(offset, allocBaseSlotVa);
    }
    for (size_t offset : allocEndSlotReferences) {
        patchCode32(offset, allocEndSlotVa);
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
    ntHeaders.OptionalHeader.SizeOfUninitializedData = bssVirtualSize;
    ntHeaders.OptionalHeader.BaseOfCode = textRva;
    ntHeaders.OptionalHeader.BaseOfData = idataRva;
    ntHeaders.OptionalHeader.SizeOfImage = sizeOfImage;
    ntHeaders.OptionalHeader.SizeOfHeaders = headersSize;
    ntHeaders.OptionalHeader.Subsystem = IMAGE_SUBSYSTEM_WINDOWS_CUI;
    ntHeaders.OptionalHeader.SizeOfStackReserve = 0x00100000;
    ntHeaders.OptionalHeader.SizeOfStackCommit = 0x00001000;
    ntHeaders.OptionalHeader.SizeOfHeapReserve = 0x00100000;
    ntHeaders.OptionalHeader.SizeOfHeapCommit = 0x00001000;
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
    bssSection.Misc.VirtualSize = bssVirtualSize;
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

} // namespace

void BackendPE::generateExe(const std::vector<Instruction>& ir, const std::string& outputFilename) {
    generateExeImpl(ir, outputFilename, PEDebugOptions{});
}

void BackendPE::generateDebugExe(
    const std::vector<Instruction>& ir,
    const std::string& outputFilename,
    const PEDebugOptions& debugOptions) {
    PEDebugOptions options = debugOptions;
    options.enableInstrumentation = true;
    generateExeImpl(ir, outputFilename, options);
}
