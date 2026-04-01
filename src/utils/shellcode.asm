[BITS 32]
global _start

STD_INPUT_HANDLE  equ -10
STD_OUTPUT_HANDLE equ -11
BF_KERNEL32_SLOT  equ 0x407FEC
BF_EXIT_SLOT      equ 0x407FF0
BF_TAPE_BASE      equ 0x408000
BF_STDOUT_SLOT    equ 0x407FF4
BF_STDIN_SLOT     equ 0x407FF8
BF_SAVED_ESP_SLOT equ 0x407FFC

_start:
    mov [BF_SAVED_ESP_SLOT], esp   ; 保存入口 ESP，退出前恢复栈顶

    xor eax, eax                   ; EAX = 0
    mov eax, [fs:eax + 0x30]       ; EAX = PEB
    mov eax, [eax + 0x0C]          ; EAX = PEB_LDR_DATA
    mov esi, [eax + 0x14]          ; ESI = InMemoryOrderModuleList
    lodsd                          ; 跳到下一个 LDR_DATA_TABLE_ENTRY
    xchg eax, esi                  ; 交换，准备继续沿链表前进
    lodsd                          ; 再走一步，定位 kernel32 项
    mov ebx, [eax + 0x10]          ; EBX = kernel32.dll 基址
    mov [BF_KERNEL32_SLOT], ebx    ; 保存 kernel32 基址，后续统一从内存取

    mov eax, [ebx + 0x3C]          ; EAX = DOS.e_lfanew
    add eax, ebx                   ; EAX = NT Headers
    mov eax, [eax + 0x78]          ; EAX = Export Directory RVA
    add eax, ebx                   ; EAX = Export Directory VA
    mov ebp, eax                   ; EBP = Export Directory VA
    mov ecx, [eax + 0x18]          ; ECX = 导出函数数量
    mov edx, [eax + 0x20]          ; EDX = AddressOfNames RVA
    add edx, ebx                   ; EDX = AddressOfNames VA

find_name_loop:
    dec ecx                        ; 倒序扫描导出名称表
    jl not_found                   ; 没找到就断到 not_found
    mov esi, [edx + ecx * 4]       ; ESI = 当前导出名 RVA
    add esi, ebx                   ; ESI = 当前导出名 VA
    xor edi, edi                   ; EDI = 当前字符串哈希值
    cld                            ; 让 lodsb 递增 ESI

hash_loop:
    xor eax, eax                   ; 清空 EAX，准备吃一个字符
    lodsb                          ; AL = *ESI++
    test al, al                    ; 是否读到 '\0'
    jz compare_hash                ; 是就进入哈希比对
    ror edi, 13                    ; ROR13 滚动哈希
    add edi, eax                   ; 把当前字符并入哈希
    jmp hash_loop                  ; 继续处理下一个字符

compare_hash:
    cmp edi, 0x7C0DFCAA            ; ROR13("GetProcAddress")
    jne find_name_loop             ; 不是目标，继续扫描

    mov edx, [ebp + 0x24]          ; EDX = AddressOfNameOrdinals RVA
    add edx, ebx                   ; EDX = AddressOfNameOrdinals VA
    mov cx, [edx + ecx * 2]        ; CX = 当前名字对应的 ordinal
    mov edx, [ebp + 0x1C]          ; EDX = AddressOfFunctions RVA
    add edx, ebx                   ; EDX = AddressOfFunctions VA
    mov eax, [edx + ecx * 4]       ; EAX = GetProcAddress RVA
    add eax, ebx                   ; EAX = GetProcAddress VA
    mov ebp, eax                   ; EBP = GetProcAddress

    jmp short str_gsh              ; 跳到内联字符串区
ret_gsh:
    push dword [BF_KERNEL32_SLOT]  ; 参数 1: kernel32 基址
    call ebp                       ; GetProcAddress(kernel32, "GetStdHandle")
    mov esi, eax                   ; ESI = GetStdHandle
    jmp short str_wf               ; 继续取 "WriteFile"

ret_wf:
    push dword [BF_KERNEL32_SLOT]  ; 参数 1: kernel32 基址
    call ebp                       ; GetProcAddress(kernel32, "WriteFile")
    mov edi, eax                   ; EDI = WriteFile
    jmp short str_rf               ; 继续取 "ReadFile"

ret_rf:
    push dword [BF_KERNEL32_SLOT]  ; 参数 1: kernel32 基址
    call ebp                       ; GetProcAddress(kernel32, "ReadFile")
    mov ebx, eax                   ; EBX = ReadFile
    jmp short str_ep               ; 继续取 "ExitProcess"

ret_ep:
    push dword [BF_KERNEL32_SLOT]  ; 参数 1: kernel32 基址
    call ebp                       ; GetProcAddress(kernel32, "ExitProcess")
    mov [BF_EXIT_SLOT], eax        ; 保存 ExitProcess
    

    push byte STD_OUTPUT_HANDLE    ; 参数 1: STD_OUTPUT_HANDLE
    call esi                       ; GetStdHandle(STD_OUTPUT_HANDLE)
    mov [BF_STDOUT_SLOT], eax      ; 保存 stdout HANDLE

    push byte STD_INPUT_HANDLE     ; 参数 1: STD_INPUT_HANDLE
    call esi                       ; GetStdHandle(STD_INPUT_HANDLE)
    mov [BF_STDIN_SLOT], eax       ; 保存 stdin HANDLE

    mov esi, [BF_STDOUT_SLOT]      ; ESI = stdout HANDLE
    mov ebp, edi                   ; EBP = WriteFile
    mov edi, BF_TAPE_BASE          ; EDI = BrainFuck tape 指针
    jmp short bf_start             ; 跳入 C++ 追加的 BF 机器码

str_gsh:
    call ret_gsh                   ; 压入 "GetStdHandle" 地址并回跳
    db 'GetStdHandle', 0           ; GetProcAddress 的参数字符串

str_wf:
    call ret_wf                    ; 压入 "WriteFile" 地址并回跳
    db 'WriteFile', 0              ; GetProcAddress 的参数字符串

str_rf:
    call ret_rf                    ; 压入 "ReadFile" 地址并回跳
    db 'ReadFile', 0               ; GetProcAddress 的参数字符串

str_ep:
    call ret_ep                    ; 压入 "ExitProcess" 地址并回跳
    db 'ExitProcess', 0            ; GetProcAddress 的参数字符串

not_found:
    int 3                          ; 调试断点，方便直接进调试器

bf_start:
