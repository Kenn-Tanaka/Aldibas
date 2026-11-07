#include "HandleStream.h"
#include <atomic>
#include <algorithm>
#include <new>

namespace aldibas {
#ifdef ALDIBAS_TEST_HANDLE_STREAM
HRESULT testHandleStream(int stage,HRESULT result);
#endif
namespace {
class HandleStream final : public IStream {
public:
    explicit HandleStream(HANDLE handle):handle_(handle){}
    ~HandleStream(){if(handle_!=INVALID_HANDLE_VALUE)CloseHandle(handle_);}
    HRESULT finish(){
        if(handle_==INVALID_HANDLE_VALUE)return STG_E_REVERTED;
        auto flushed=FlushFileBuffers(handle_)?S_OK:HRESULT_FROM_WIN32(GetLastError());
#ifdef ALDIBAS_TEST_HANDLE_STREAM
        flushed=testHandleStream(1,flushed);
#endif
        if(FAILED(flushed))return flushed;
        auto closed=CloseHandle(handle_)?S_OK:HRESULT_FROM_WIN32(GetLastError());
        if(SUCCEEDED(closed))handle_=INVALID_HANDLE_VALUE;
#ifdef ALDIBAS_TEST_HANDLE_STREAM
        closed=testHandleStream(2,closed);
#endif
        if(FAILED(closed))return closed;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id,void** out) override {
        if(!out)return E_POINTER;
        *out=nullptr;
        if(id==IID_IUnknown || id==IID_ISequentialStream || id==IID_IStream){
            *out=static_cast<IStream*>(this);AddRef();return S_OK;
        }
        return E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override{return ++references_;}
    ULONG STDMETHODCALLTYPE Release() override{auto count=--references_;if(!count)delete this;return count;}
    HRESULT STDMETHODCALLTYPE Read(void* data,ULONG count,ULONG* read) override {
        DWORD actual{};
        if(!ReadFile(handle_,data,count,&actual,nullptr))return HRESULT_FROM_WIN32(GetLastError());
        if(read)*read=actual;
        return actual==count?S_OK:S_FALSE;
    }
    HRESULT STDMETHODCALLTYPE Write(const void* data,ULONG count,ULONG* written) override {
        DWORD actual{};
        auto result=WriteFile(handle_,data,count,&actual,nullptr)?S_OK:HRESULT_FROM_WIN32(GetLastError());
#ifdef ALDIBAS_TEST_HANDLE_STREAM
        result=testHandleStream(0,result);
#endif
        if(FAILED(result))return result;
        if(written)*written=actual;
        return actual==count?S_OK:STG_E_MEDIUMFULL;
    }
    HRESULT STDMETHODCALLTYPE Seek(LARGE_INTEGER offset,DWORD origin,ULARGE_INTEGER* position) override {
        LARGE_INTEGER result{};
        if(origin>STREAM_SEEK_END)return STG_E_INVALIDFUNCTION;
        if(!SetFilePointerEx(handle_,offset,&result,origin))return HRESULT_FROM_WIN32(GetLastError());
        if(position)position->QuadPart=result.QuadPart;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE SetSize(ULARGE_INTEGER size) override {
        if(size.QuadPart>INT64_MAX)return STG_E_INVALIDFUNCTION;
        LARGE_INTEGER zero{},old{},target{};target.QuadPart=size.QuadPart;
        if(!SetFilePointerEx(handle_,zero,&old,FILE_CURRENT) ||
           !SetFilePointerEx(handle_,target,nullptr,FILE_BEGIN))return HRESULT_FROM_WIN32(GetLastError());
        const auto ok=SetEndOfFile(handle_);const auto error=GetLastError();
        if(!SetFilePointerEx(handle_,old,nullptr,FILE_BEGIN))return HRESULT_FROM_WIN32(GetLastError());
        return ok?S_OK:HRESULT_FROM_WIN32(error);
    }
    HRESULT STDMETHODCALLTYPE CopyTo(IStream* target,ULARGE_INTEGER count,ULARGE_INTEGER* read,ULARGE_INTEGER* written) override {
        if(!target)return E_POINTER;
        ULONGLONG totalRead{},totalWritten{};BYTE buffer[16384];
        while(totalRead<count.QuadPart){
            const ULONG size=ULONG(std::min<ULONGLONG>(sizeof(buffer),count.QuadPart-totalRead));
            ULONG got{},put{};const auto hr=Read(buffer,size,&got);totalRead+=got;
            if(FAILED(hr)){if(read)read->QuadPart=totalRead;if(written)written->QuadPart=totalWritten;return hr;}
            const auto whr=target->Write(buffer,got,&put);totalWritten+=put;
            if(FAILED(whr) || put!=got){if(read)read->QuadPart=totalRead;if(written)written->QuadPart=totalWritten;return FAILED(whr)?whr:STG_E_MEDIUMFULL;}
            if(got<size)break;
        }
        if(read)read->QuadPart=totalRead;if(written)written->QuadPart=totalWritten;
        return totalRead==count.QuadPart?S_OK:S_FALSE;
    }
    HRESULT STDMETHODCALLTYPE Commit(DWORD) override{return FlushFileBuffers(handle_)?S_OK:HRESULT_FROM_WIN32(GetLastError());}
    HRESULT STDMETHODCALLTYPE Revert() override{return STG_E_REVERTED;}
    HRESULT STDMETHODCALLTYPE LockRegion(ULARGE_INTEGER,ULARGE_INTEGER,DWORD) override{return STG_E_INVALIDFUNCTION;}
    HRESULT STDMETHODCALLTYPE UnlockRegion(ULARGE_INTEGER,ULARGE_INTEGER,DWORD) override{return STG_E_INVALIDFUNCTION;}
    HRESULT STDMETHODCALLTYPE Stat(STATSTG* stat,DWORD) override {
        if(!stat)return E_POINTER;
        *stat={};LARGE_INTEGER size{};
        if(!GetFileSizeEx(handle_,&size))return HRESULT_FROM_WIN32(GetLastError());
        stat->type=STGTY_STREAM;stat->cbSize.QuadPart=size.QuadPart;stat->grfMode=STGM_READWRITE;return S_OK;
    }
    HRESULT STDMETHODCALLTYPE Clone(IStream**) override{return E_NOTIMPL;}
private:
    std::atomic<ULONG> references_{1};
    HANDLE handle_;
};
}
HRESULT createHandleStream(HANDLE handle,IStream** result){
    if(!result)return E_POINTER;
    *result=nullptr;HANDLE duplicate{};
    if(!DuplicateHandle(GetCurrentProcess(),handle,GetCurrentProcess(),&duplicate,0,FALSE,DUPLICATE_SAME_ACCESS))
        return HRESULT_FROM_WIN32(GetLastError());
    auto stream=new(std::nothrow) HandleStream(duplicate);
    if(!stream){CloseHandle(duplicate);return E_OUTOFMEMORY;}
    *result=stream;return S_OK;
}
HRESULT finishHandleStream(IStream* stream){
    if(!stream)return E_POINTER;
    return static_cast<HandleStream*>(stream)->finish();
}
}
