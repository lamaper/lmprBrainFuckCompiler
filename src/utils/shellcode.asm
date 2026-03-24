[BITS 32]
global _start

_start:
    ; =========================================================
    ; 阶段 1：寻找 kernel32.dll 基址 (存入 EBX)
    ; =========================================================
    xor eax, eax
    mov eax, [fs:eax+0x30]
    mov eax, [eax+0x0C]
    mov esi, [eax+0x14]
    lodsd
    xchg eax, esi
    lodsd
    mov ebx, [eax+0x10]     ; EBX = kernel32 base

    ; =========================================================
    ; 阶段 2：解析 EAT 寻找 GetProcAddress (存入 EBP)
    ; =========================================================
    mov eax, [ebx+0x3C]
    add eax, ebx
    mov eax, [eax+0x78]
    add eax, ebx
    mov ecx, [eax+0x18]
    mov edx, [eax+0x20]
    add edx, ebx
    mov ebp, eax            ; EBP 暂存导出表绝对地址

name_loop:
    dec ecx
    jl not_found            ; 找不到就跳到最后报错
    mov esi, [edx+ecx*4]
    add esi, ebx
    xor edi, edi
    cld

hash_loop:
    xor eax, eax
    lodsb
    cmp al, 0
    jz check_hash
    ror edi, 13
    add edi, eax
    jmp hash_loop

check_hash:
    cmp edi, 0x7c0dfcaa     ; GetProcAddress 的 ROR13 哈希
    jnz name_loop

    ; 找到目标！提取绝对地址
    mov edx, [ebp+0x24]
    add edx, ebx
    mov cx, [edx+ecx*2]
    mov edx, [ebp+0x1C]
    add edx, ebx
    mov eax, [edx+ecx*4]
    add eax, ebx
    mov ebp, eax            ; EBP = GetProcAddress 内存地址！

    ; =========================================================
    ; 阶段 3：黑客魔法 - Call-Pop 获取 API (彻底告别乱码)
    ; =========================================================

get_loadlibrary:
    jmp short str_ll
ret_ll:
    ; 此时栈顶自动压入了 "LoadLibraryA\0" 的内存地址！
    push ebx                ; 参数1: kernel32 基址
    call ebp                ; GetProcAddress(kernel32, "LoadLibraryA")
    mov esi, eax            ; ESI = LoadLibraryA 内存地址！

get_msvcrt:
    jmp short str_msvcrt
ret_msvcrt:
    ; 此时栈顶自动压入了 "msvcrt.dll\0" 的内存地址！
    call esi                ; LoadLibraryA("msvcrt.dll")
    mov edi, eax            ; EDI = msvcrt.dll 基址！

get_putchar:
    jmp short str_putchar
ret_putchar:
    ; 此时栈顶自动压入了 "putchar\0" 的内存地址！
    push edi                ; 参数1: msvcrt 基址
    call ebp                ; GetProcAddress(msvcrt, "putchar")
    mov ebp, eax            ; EBP = putchar 内存地址！！！(完成交接)

    ; =========================================================
    ; 阶段 4：初始化环境并平滑过渡到 BF 机器码
    ; =========================================================
    mov edi, 0x402000       ; 把 EDI 恢复为 BF 内存指针
    jmp short bf_start      ; 跳过后面的字符串数据，去执行 C++ 追加的机器码！

    ; --- 数据存储区 (巧妙利用 call 压栈) ---
str_ll:
    call ret_ll             ; call 会把下一行数据的地址压入栈，并跳回 ret_ll
    db 'LoadLibraryA', 0

str_msvcrt:
    call ret_msvcrt
    db 'msvcrt.dll', 0

str_putchar:
    call ret_putchar
    db 'putchar', 0

not_found:
    int 3                   ; 如果发生异常，直接断点停下，方便 x32dbg 捕获

bf_start:
    ; 这里什么都不写。
    ; 你的 C++ 编译器追加的 BF 机器码，将完美拼接在这里！