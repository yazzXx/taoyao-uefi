import struct,sys
def phdrs(p):
    d=open(p,'rb').read()
    is64=d[4]==2; e='<'
    if is64:
        e_type,e_machine,e_ver,e_entry,e_phoff,e_shoff,e_flags,eh,phent,phnum,_,_,_=struct.unpack_from(e+'HHIQQQIHHHHHH',d,16)
    else:
        e_type,e_machine,e_ver,e_entry,e_phoff,e_shoff,e_flags,eh,phent,phnum,_,_,_=struct.unpack_from(e+'HHIIIIIHHHHHH',d,16)
    print(f"== {p}  cls={'64' if is64 else '32'} entry={e_entry:#x} phnum={phnum} phentsize={phent}")
    for i in range(phnum):
        o=e_phoff+i*phent
        if is64:
            p_type,p_flags,p_offset,p_vaddr,p_paddr,p_filesz,p_memsz,p_align=struct.unpack_from(e+'IIQQQQQQ',d,o)
        else:
            p_type,p_offset,p_vaddr,p_paddr,p_filesz,p_memsz,p_flags,p_align=struct.unpack_from(e+'IIIIIIII',d,o)
        print(f"  [{i}] type={p_type} off={p_offset:#x} vaddr={p_vaddr:#x} paddr={p_paddr:#x} filesz={p_filesz:#x} memsz={p_memsz:#x} flags={p_flags:#x} align={p_align:#x}")
for p in sys.argv[1:]: phdrs(p)
