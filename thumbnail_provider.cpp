#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <thumbcache.h>
#include <propsys.h>
#include <shobjidl.h>
#include <wrl/client.h>

#include "thumbnail.hpp"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <memory>
#include <new>
#include <string>
#include <vector>

namespace {
constexpr CLSID providerId{0xb3ce426e, 0x97ef, 0x46c8, {0xa8, 0x47, 0xf1, 0x83, 0xf2, 0xc3, 0x71, 0x62}};
constexpr CLSID pathProviderId{0x71ef995a, 0xace8, 0x4561, {0xb4, 0x16, 0xcc, 0x3e, 0x46, 0x50, 0xf3, 0x19}};
constexpr GUID shellItemStream{0x1cebb3ab, 0x7c10, 0x499a, {0xa4, 0x17, 0x92, 0xca, 0x16, 0xc4, 0xcb, 0x83}};
HINSTANCE instance{};
std::atomic<long> objects{};
using Microsoft::WRL::ComPtr;

struct Handle {
    HANDLE value{};
    ~Handle() { if (value) CloseHandle(value); }
};

struct View {
    thumbnail::Request* value{};
    ~View() { if (value) UnmapViewOfFile(value); }
};

struct TaskAllocator {
    void operator()(wchar_t* value) const { CoTaskMemFree(value); }
};

HRESULT render(HANDLE mapping) {
    std::wstring executable(32768, L'\0');
    const DWORD len = GetModuleFileNameW(instance, executable.data(), DWORD(executable.size()));
    if (!len || len >= executable.size()) return E_FAIL;
    executable.resize(executable.rfind(L'\\') + 1);
    const auto directory = executable;
    executable += L"Kontur3D.exe";
    auto command = L"\"" + executable + L"\" --thumbnail " + std::to_wstring(reinterpret_cast<std::uintptr_t>(mapping));

    SIZE_T size{};
    InitializeProcThreadAttributeList(nullptr, 1, 0, &size);
    if (!size) return E_FAIL;
    std::vector<std::max_align_t> storage((size + sizeof(std::max_align_t) - 1) / sizeof(std::max_align_t));
    auto attributes = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(storage.data());
    if (!InitializeProcThreadAttributeList(attributes, 1, 0, &size)) return HRESULT_FROM_WIN32(GetLastError());
    const auto cleanup = std::unique_ptr<std::remove_pointer_t<LPPROC_THREAD_ATTRIBUTE_LIST>,
        decltype(&DeleteProcThreadAttributeList)>(attributes, DeleteProcThreadAttributeList);
    if (!UpdateProcThreadAttribute(attributes, 0, PROC_THREAD_ATTRIBUTE_HANDLE_LIST, &mapping,
                                   sizeof(mapping), nullptr, nullptr)) return HRESULT_FROM_WIN32(GetLastError());
    STARTUPINFOEXW startup{};
    startup.StartupInfo.cb = sizeof(startup);
    startup.lpAttributeList = attributes;
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(executable.c_str(), command.data(), nullptr, nullptr, TRUE,
                        EXTENDED_STARTUPINFO_PRESENT | CREATE_NO_WINDOW, nullptr, directory.c_str(),
                        &startup.StartupInfo, &process)) return HRESULT_FROM_WIN32(GetLastError());
    const Handle thread{process.hThread}, child{process.hProcess};
    if (WaitForSingleObject(child.value, thumbnail::timeoutMs) != WAIT_OBJECT_0) {
        TerminateProcess(child.value, 1);
        return HRESULT_FROM_WIN32(ERROR_TIMEOUT);
    }
    DWORD code{};
    return GetExitCodeProcess(child.value, &code) && code == 0 ? S_OK : E_FAIL;
}

HRESULT getThumbnail(IStream* stream, const wchar_t* path, UINT edge, HBITMAP* bitmap) {
    STATSTG stat{};
    if (stream) {
        const auto status = stream->Stat(&stat, STATFLAG_DEFAULT);
        if (FAILED(status)) return status;
        if (!stat.cbSize.QuadPart || stat.cbSize.QuadPart > thumbnail::maxInput) {
            CoTaskMemFree(stat.pwcsName);
            return E_FAIL;
        }
    }
    const std::unique_ptr<wchar_t, TaskAllocator> name(stat.pwcsName);
    const auto bytes = static_cast<unsigned>(stat.cbSize.QuadPart);
    const auto length = DWORD(sizeof(thumbnail::Request) + bytes);
    SECURITY_ATTRIBUTES security{sizeof(security), nullptr, TRUE};
    const Handle mapping{CreateFileMappingW(INVALID_HANDLE_VALUE, &security, PAGE_READWRITE, 0, length, nullptr)};
    if (!mapping.value) return HRESULT_FROM_WIN32(GetLastError());
    const View view{static_cast<thumbnail::Request*>(MapViewOfFile(mapping.value, FILE_MAP_WRITE, 0, 0, length))};
    if (!view.value) return HRESULT_FROM_WIN32(GetLastError());
    auto& request = *view.value;
    request.edge = std::min(edge, thumbnail::maxEdge);
    request.size = bytes;
    if (path || name) wcsncpy_s(request.path, std::size(request.path), path ? path : name.get(), _TRUNCATE);
    if (stream) {
        LARGE_INTEGER start{};
        if (const auto hr = stream->Seek(start, STREAM_SEEK_SET, nullptr); FAILED(hr)) return hr;
        unsigned copied = 0;
        auto* data = reinterpret_cast<std::uint8_t*>(&request + 1);
        while (copied < bytes) {
            ULONG read{};
            const auto hr = stream->Read(data + copied, std::min(bytes - copied, 1024u * 1024), &read);
            if (FAILED(hr)) return hr;
            if (!read) return STG_E_READFAULT;
            copied += read;
        }
    }
    if (const auto hr = render(mapping.value); FAILED(hr)) return hr;
    BITMAPINFO info{};
    info.bmiHeader.biSize = sizeof(info.bmiHeader);
    info.bmiHeader.biWidth = LONG(request.edge);
    info.bmiHeader.biHeight = -LONG(request.edge);
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;
    void* pixels{};
    *bitmap = CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &pixels, nullptr, 0);
    if (!*bitmap) return HRESULT_FROM_WIN32(GetLastError());
    std::memcpy(pixels, request.pixels, size_t(request.edge) * request.edge * sizeof(thumbnail::Pixel));
    return S_OK;
}

class Provider final : public IThumbnailProvider, public IInitializeWithStream,
                       public IInitializeWithItem, public IInitializeWithFile {
public:
    explicit Provider(bool pathBased) : pathBased(pathBased) { ++objects; }
    ~Provider() { --objects; }

    STDMETHODIMP QueryInterface(REFIID id, void** object) override {
        if (!object) return E_POINTER;
        *object = nullptr;
        if (id == IID_IUnknown || id == __uuidof(IThumbnailProvider)) *object = static_cast<IThumbnailProvider*>(this);
        else if (!pathBased && id == __uuidof(IInitializeWithStream)) *object = static_cast<IInitializeWithStream*>(this);
        else if (pathBased && id == __uuidof(IInitializeWithItem)) *object = static_cast<IInitializeWithItem*>(this);
        else if (pathBased && id == __uuidof(IInitializeWithFile)) *object = static_cast<IInitializeWithFile*>(this);
        else return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return ++refs; }
    STDMETHODIMP_(ULONG) Release() override {
        const auto left = --refs;
        if (!left) delete this;
        return left;
    }
    STDMETHODIMP Initialize(IStream* data, DWORD) override {
        if (!data) return E_POINTER;
        if (stream) return HRESULT_FROM_WIN32(ERROR_ALREADY_INITIALIZED);
        stream = data;
        return S_OK;
    }
    STDMETHODIMP Initialize(IShellItem* item, DWORD mode) override {
        if (!item) return E_POINTER;
        if (stream || path) return HRESULT_FROM_WIN32(ERROR_ALREADY_INITIALIZED);
        PWSTR file{};
        if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &file))) {
            path.reset(file);
            return S_OK;
        }
        ComPtr<IStream> data;
        const auto hr = item->BindToHandler(nullptr, shellItemStream, IID_PPV_ARGS(&data));
        return FAILED(hr) ? hr : Initialize(data.Get(), mode);
    }
    STDMETHODIMP Initialize(LPCWSTR file, DWORD) override {
        if (!file) return E_POINTER;
        if (stream || path) return HRESULT_FROM_WIN32(ERROR_ALREADY_INITIALIZED);
        const size_t bytes = (wcslen(file) + 1) * sizeof(wchar_t);
        path.reset(static_cast<wchar_t*>(CoTaskMemAlloc(bytes)));
        if (!path) return E_OUTOFMEMORY;
        std::memcpy(path.get(), file, bytes);
        return S_OK;
    }
    STDMETHODIMP GetThumbnail(UINT edge, HBITMAP* bitmap, WTS_ALPHATYPE* alpha) override {
        if (!bitmap || !alpha) return E_POINTER;
        *bitmap = nullptr;
        *alpha = WTSAT_UNKNOWN;
        if ((!stream && !path) || !edge) return E_INVALIDARG;
        try {
            const auto result = getThumbnail(stream.Get(), path.get(), edge, bitmap);
            if (SUCCEEDED(result)) *alpha = WTSAT_ARGB;
            return result;
        } catch (const std::bad_alloc&) {
            return E_OUTOFMEMORY;
        } catch (...) {
            return E_FAIL;
        }
    }
private:
    std::atomic<ULONG> refs{1};
    bool pathBased;
    ComPtr<IStream> stream;
    std::unique_ptr<wchar_t, TaskAllocator> path;
};

class Factory final : public IClassFactory {
public:
    explicit Factory(bool pathBased) : pathBased(pathBased) { ++objects; }
    ~Factory() { --objects; }

    STDMETHODIMP QueryInterface(REFIID id, void** object) override {
        if (!object) return E_POINTER;
        *object = nullptr;
        if (id != IID_IUnknown && id != IID_IClassFactory) return E_NOINTERFACE;
        *object = static_cast<IClassFactory*>(this);
        AddRef();
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return ++refs; }
    STDMETHODIMP_(ULONG) Release() override {
        const auto left = --refs;
        if (!left) delete this;
        return left;
    }
    STDMETHODIMP CreateInstance(IUnknown* outer, REFIID id, void** result) override {
        if (!result) return E_POINTER;
        *result = nullptr;
        if (outer) return CLASS_E_NOAGGREGATION;
        auto* provider = new (std::nothrow) Provider(pathBased);
        if (!provider) return E_OUTOFMEMORY;
        const auto hr = provider->QueryInterface(id, result);
        provider->Release();
        return hr;
    }
    STDMETHODIMP LockServer(BOOL lock) override {
        if (lock) ++objects;
        else --objects;
        return S_OK;
    }
private:
    std::atomic<ULONG> refs{1};
    bool pathBased;
};
}

BOOL WINAPI DllMain(HINSTANCE dll, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) instance = dll;
    return TRUE;
}

extern "C" __declspec(dllexport) HRESULT WINAPI DllGetClassObject(REFCLSID id, REFIID iid, void** object) {
    if (!object) return E_POINTER;
    *object = nullptr;
    if (id != providerId && id != pathProviderId) return CLASS_E_CLASSNOTAVAILABLE;
    auto* factory = new (std::nothrow) Factory(id == pathProviderId);
    if (!factory) return E_OUTOFMEMORY;
    const auto hr = factory->QueryInterface(iid, object);
    factory->Release();
    return hr;
}

extern "C" __declspec(dllexport) HRESULT WINAPI DllCanUnloadNow() {
    return objects == 0 ? S_OK : S_FALSE;
}
