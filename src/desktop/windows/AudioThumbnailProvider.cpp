// Explorer supplies a read-only stream to a thumbnail provider in its isolated
// host. Never reopen a file by name or initialize a Qt application in the host.
#include "../AudioThumbnail.h"
#include <qt_windows.h>
#include <shobjidl.h>
#include <thumbcache.h>
#include <wrl/client.h>
#include <new>

namespace {
// {AB17FB1D-CD56-441A-8252-7A4735EF87D9}
constexpr CLSID providerId = {0xab17fb1d, 0xcd56, 0x441a, {0x82, 0x52, 0x7a, 0x47, 0x35, 0xef, 0x87, 0xd9}};
long objects = 0;

class Input final : public QIODevice {
    IStream *stream;
    qint64 length;
public:
    Input(IStream *s, qint64 bytes) : stream(s), length(bytes) { open(ReadOnly | Unbuffered); }
    qint64 size() const override { return length; }
    bool seek(qint64 offset) override {
        LARGE_INTEGER pos{};
        pos.QuadPart = offset;
        return offset >= 0 && SUCCEEDED(stream->Seek(pos, STREAM_SEEK_SET, nullptr)) && QIODevice::seek(offset);
    }
    qint64 readData(char *data, qint64 maxSize) override {
        ULONG count = 0;
        return SUCCEEDED(stream->Read(data, ULONG(maxSize), &count)) ? qint64(count) : -1;
    }
    qint64 writeData(const char *, qint64) override { return -1; }
};

class Provider final : public IThumbnailProvider, public IInitializeWithStream {
    long refs = 1;
    Microsoft::WRL::ComPtr<IStream> stream;
public:
    Provider() { InterlockedIncrement(&objects); }
    ~Provider() { InterlockedDecrement(&objects); }
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void **out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (id == IID_IUnknown || id == __uuidof(IThumbnailProvider)) *out = static_cast<IThumbnailProvider *>(this);
        else if (id == IID_IInitializeWithStream) *out = static_cast<IInitializeWithStream *>(this);
        else return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&refs); }
    ULONG STDMETHODCALLTYPE Release() override {
        auto n = InterlockedDecrement(&refs);
        if (!n) delete this;
        return n;
    }
    HRESULT STDMETHODCALLTYPE Initialize(IStream *input, DWORD) override {
        if (!input) return E_INVALIDARG;
        if (stream) return HRESULT_FROM_WIN32(ERROR_ALREADY_INITIALIZED);
        stream = input;
        return S_OK;
    }
    HRESULT STDMETHODCALLTYPE GetThumbnail(UINT side, HBITMAP *bitmap, WTS_ALPHATYPE *alpha) override {
        if (!bitmap || !alpha) return E_POINTER;
        *bitmap = nullptr;
        *alpha = WTSAT_UNKNOWN;
        if (!stream || !side) return E_INVALIDARG;
        STATSTG stat{};
        if (FAILED(stream->Stat(&stat, STATFLAG_NONAME))) return E_FAIL;
        try {
            Input file(stream.Get(), stat.cbSize.QuadPart);
            auto image = explorerThumbnail(file, qMin(side, 1024u));
            if (image.isNull()) return E_FAIL;
            *bitmap = image.convertToFormat(QImage::Format_ARGB32_Premultiplied).toHBITMAP();
            if (!*bitmap) return E_OUTOFMEMORY;
            *alpha = WTSAT_ARGB;
            return S_OK;
        } catch (...) {
            return E_FAIL;
        }
    }
};

class Factory final : public IClassFactory {
public:
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void **out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (id != IID_IUnknown && id != IID_IClassFactory) return E_NOINTERFACE;
        *out = static_cast<IClassFactory *>(this);
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return InterlockedIncrement(&objects); }
    ULONG STDMETHODCALLTYPE Release() override { return InterlockedDecrement(&objects); }
    HRESULT STDMETHODCALLTYPE CreateInstance(IUnknown *outer, REFIID id, void **out) override {
        if (outer) return CLASS_E_NOAGGREGATION;
        auto *provider = new (std::nothrow) Provider;
        if (!provider) return E_OUTOFMEMORY;
        HRESULT hr = provider->QueryInterface(id, out);
        provider->Release();
        return hr;
    }
    HRESULT STDMETHODCALLTYPE LockServer(BOOL lock) override {
        if (lock) AddRef(); else Release();
        return S_OK;
    }
};
}

STDAPI DllGetClassObject(REFCLSID cls, REFIID id, void **out) {
    static Factory factory;
    if (cls != providerId) return CLASS_E_CLASSNOTAVAILABLE;
    return factory.QueryInterface(id, out);
}

STDAPI DllCanUnloadNow() {
    return InterlockedCompareExchange(&objects, 0, 0) == 0 ? S_OK : S_FALSE;
}
