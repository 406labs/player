#pragma once

#include "../DesktopMedia.h"
#include <QBuffer>
#include <QCoreApplication>
#include <QPointer>
#include <qt_windows.h>
#include <shcore.h>
#include <shlwapi.h>
#include <windows.media.h>
#include <windows.storage.streams.h>
#include <wrl/client.h>
#include <algorithm>
#include <atomic>
#include <cmath>

namespace SystemMedia {
using namespace ABI::Windows::Media;
using ButtonHandler = ABI::Windows::Foundation::ITypedEventHandler<SystemMediaTransportControls *,
    SystemMediaTransportControlsButtonPressedEventArgs *>;
using PositionHandler = ABI::Windows::Foundation::ITypedEventHandler<SystemMediaTransportControls *,
    PlaybackPositionChangeRequestedEventArgs *>;

// TimeSpan counts 100 ns ticks.
constexpr double ticksPerSecond = 1e7;

// The timeline starts at zero; an empty timeline hides the scrubber and refuses seeks.
struct Timeline { INT64 end = 0, position = 0, maxSeek = 0; };

inline Timeline timeline(const DesktopMediaState &state) {
    if (!state.loaded || !std::isfinite(state.duration) || state.duration <= 0) return {};
    const INT64 end = std::llround(state.duration * ticksPerSecond);
    const INT64 position = std::isfinite(state.position)
        ? std::clamp<INT64>(std::llround(state.position * ticksPerSecond), 0, end) : 0;
    return {end, position, state.accepts(MediaCommand::Seek) ? end : 0};
}

// Encoded once per still; the system gets a fresh stream over these bytes on each update.
inline QByteArray encodeThumbnail(const QImage &image) {
    QByteArray bytes;
    QBuffer buffer(&bytes);
    if (image.isNull() || !buffer.open(QIODevice::WriteOnly) || !image.save(&buffer, "PNG")) return {};
    return bytes;
}

inline Microsoft::WRL::ComPtr<ABI::Windows::Storage::Streams::IRandomAccessStream> thumbnailStream(const QByteArray &bytes) {
    Microsoft::WRL::ComPtr<ABI::Windows::Storage::Streams::IRandomAccessStream> result;
    if (bytes.isEmpty()) return result;
    Microsoft::WRL::ComPtr<IStream> memory;
    memory.Attach(SHCreateMemStream(reinterpret_cast<const BYTE *>(bytes.constData()), UINT(bytes.size())));
    if (!memory || FAILED(CreateRandomAccessStreamOverStream(memory.Get(), BSOS_DEFAULT, IID_PPV_ARGS(result.GetAddressOf()))))
        result.Reset();
    return result;
}

// S_FALSE means the event carries nothing Player handles.
inline HRESULT request(ISystemMediaTransportControlsButtonPressedEventArgs *event, MediaCommand &action, double &) {
    SystemMediaTransportControlsButton button;
    const HRESULT hr = event->get_Button(&button);
    if (FAILED(hr)) return hr;
    switch (button) {
    case SystemMediaTransportControlsButton_Play: action = MediaCommand::Play; return S_OK;
    case SystemMediaTransportControlsButton_Pause:
    case SystemMediaTransportControlsButton_Stop: action = MediaCommand::Pause; return S_OK;
    case SystemMediaTransportControlsButton_Next: action = MediaCommand::Next; return S_OK;
    case SystemMediaTransportControlsButton_Previous: action = MediaCommand::Previous; return S_OK;
    default: return S_FALSE;
    }
}

inline HRESULT request(IPlaybackPositionChangeRequestedEventArgs *event, MediaCommand &action, double &value) {
    ABI::Windows::Foundation::TimeSpan position;
    const HRESULT hr = event->get_RequestedPlaybackPosition(&position);
    if (FAILED(hr)) return hr;
    action = MediaCommand::Seek;
    value = position.Duration / ticksPerSecond;
    return S_OK;
}

template <class> struct EventArgs;
template <> struct EventArgs<ButtonHandler> { using type = ISystemMediaTransportControlsButtonPressedEventArgs; };
template <> struct EventArgs<PositionHandler> { using type = IPlaybackPositionChangeRequestedEventArgs; };

// The system keeps a handler after registration returns and invokes it on its own threads,
// including after the receiver is gone. The handler owns its guard and hands every command
// to the main thread, which checks the guard before touching the receiver.
template <class Receiver, class Interface>
class Handler final : public Interface {
    using Args = typename EventArgs<Interface>::type;
    std::atomic<ULONG> references{1};
    const QPointer<Receiver> receiver;

public:
    explicit Handler(Receiver &target) : receiver(&target) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void **result) override {
        if (!result) return E_POINTER;
        *result = nullptr;
        if (id != __uuidof(IUnknown) && id != __uuidof(Interface) && id != __uuidof(IAgileObject))
            return E_NOINTERFACE;
        *result = static_cast<Interface *>(this);
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++references; }
    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG remaining = --references;
        if (!remaining) delete this;
        return remaining;
    }
    HRESULT STDMETHODCALLTYPE Invoke(ISystemMediaTransportControls *, Args *event) override {
        if (!event) return E_POINTER;
        MediaCommand action;
        double value = 0;
        const HRESULT hr = request(event, action, value);
        if (hr != S_OK) return FAILED(hr) ? hr : S_OK;
        QCoreApplication *app = QCoreApplication::instance();
        if (!app) return S_OK;
        QMetaObject::invokeMethod(app, [target = receiver, action, value] {
            if (target) target->command(action, value);
        }, Qt::QueuedConnection);
        return S_OK;
    }
};

template <class Interface, class Receiver>
Microsoft::WRL::ComPtr<Interface> handler(Receiver &receiver) {
    Microsoft::WRL::ComPtr<Interface> result;
    result.Attach(new Handler<Receiver, Interface>(receiver));
    return result;
}
}
