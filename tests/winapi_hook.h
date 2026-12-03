#pragma once
#include <windows.h>
#include <cstring>

namespace check {
inline ULONG_PTR *ImportSlot(const char *function) {
    auto *base=reinterpret_cast<BYTE *>(GetModuleHandleW(nullptr));
    auto *dos=reinterpret_cast<IMAGE_DOS_HEADER *>(base);
    auto *nt=reinterpret_cast<IMAGE_NT_HEADERS *>(base+dos->e_lfanew);
    const auto directory=nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    for(auto *entry=reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR *>(base+directory.VirtualAddress);entry->Name;++entry) {
        if(!entry->OriginalFirstThunk)continue;
        auto *names=reinterpret_cast<IMAGE_THUNK_DATA *>(base+entry->OriginalFirstThunk);
        auto *addresses=reinterpret_cast<IMAGE_THUNK_DATA *>(base+entry->FirstThunk);
        for(;names->u1.AddressOfData;++names,++addresses) {
            if(IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal))continue;
            auto *name=reinterpret_cast<IMAGE_IMPORT_BY_NAME *>(base+names->u1.AddressOfData);
            if(std::strcmp(reinterpret_cast<const char *>(name->Name),function)==0)return &addresses->u1.Function;
        }
    }
    return nullptr;
}
class ImportHook {
public:
    ImportHook(const char *name,ULONG_PTR replacement):slot_(ImportSlot(name)) {
        DWORD protection=0;
        if(slot_&&VirtualProtect(slot_,sizeof(*slot_),PAGE_READWRITE,&protection)) {
            original_=*slot_;*slot_=replacement;
            DWORD ignored=0;VirtualProtect(slot_,sizeof(*slot_),protection,&ignored);
        } else slot_=nullptr;
    }
    ~ImportHook() {
        DWORD protection=0;
        if(slot_&&VirtualProtect(slot_,sizeof(*slot_),PAGE_READWRITE,&protection)) {
            *slot_=original_;
            DWORD ignored=0;VirtualProtect(slot_,sizeof(*slot_),protection,&ignored);
        }
    }
    ImportHook(const ImportHook &)=delete;
    explicit operator bool() const{return slot_!=nullptr;}
    ULONG_PTR Original() const{return original_;}
private:
    ULONG_PTR *slot_=nullptr,original_=0;
};
}
