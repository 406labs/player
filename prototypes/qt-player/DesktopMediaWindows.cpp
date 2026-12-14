#include "DesktopMedia.h"
#include <QCoreApplication>
#include <QPointer>
#include <QWindow>
#include <qt_windows.h>
#include <roapi.h>
#include <systemmediatransportcontrolsinterop.h>
#include <windows.media.h>
#include <winstring.h>
#include <wrl/client.h>
#include <atomic>

namespace {
using namespace ABI::Windows::Media;
using Microsoft::WRL::ComPtr;
using ButtonHandler = ABI::Windows::Foundation::ITypedEventHandler<SystemMediaTransportControls *,
                                                                   SystemMediaTransportControlsButtonPressedEventArgs *>;

// MinGW provides the WinRT ABI but not the C++/WinRT projection.
class Buttons final : public ButtonHandler {
    std::atomic<ULONG> references{1};
    QPointer<DesktopMedia> receiver;
public:
    explicit Buttons(DesktopMedia &controller) : receiver(&controller) {}
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void **result) override {
        if (!result) return E_POINTER;
        *result = nullptr;
        if (id != __uuidof(IUnknown) && id != __uuidof(ButtonHandler) && id != __uuidof(IAgileObject))
            return E_NOINTERFACE;
        *result = static_cast<ButtonHandler *>(this);
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return ++references; }
    ULONG STDMETHODCALLTYPE Release() override {
        const ULONG remaining = --references;
        if (!remaining) delete this;
        return remaining;
    }
    HRESULT STDMETHODCALLTYPE Invoke(ISystemMediaTransportControls *,
                                     ISystemMediaTransportControlsButtonPressedEventArgs *event) override {
        SystemMediaTransportControlsButton button;
        if (FAILED(event->get_Button(&button))) return E_FAIL;
        MediaCommand action;
        switch (button) {
        case SystemMediaTransportControlsButton_Play: action = MediaCommand::Play; break;
        case SystemMediaTransportControlsButton_Pause:
        case SystemMediaTransportControlsButton_Stop: action = MediaCommand::Pause; break;
        case SystemMediaTransportControlsButton_Next: action = MediaCommand::Next; break;
        case SystemMediaTransportControlsButton_Previous: action = MediaCommand::Previous; break;
        default: return S_OK;
        }
        QMetaObject::invokeMethod(QCoreApplication::instance(), [target = receiver, action] {
            if (target) target->command(action);
        }, Qt::QueuedConnection);
        return S_OK;
    }
};

class WindowsMedia final : public DesktopMediaBackend {
    const HRESULT apartment = RoInitialize(RO_INIT_SINGLETHREADED);
    ComPtr<ISystemMediaTransportControls> controls;
    EventRegistrationToken token{};
    bool inhibited = false;
    HRESULT initialize(DesktopMedia &controller, QWindow &window) {
        if (FAILED(apartment) && apartment != RPC_E_CHANGED_MODE) return apartment;
        HSTRING_HEADER header;
        HSTRING name;
        const auto className = RuntimeClass_Windows_Media_SystemMediaTransportControls;
        HRESULT hr = WindowsCreateStringReference(className, UINT32(wcslen(className)), &header, &name);
        if (FAILED(hr)) return hr;
        ComPtr<ISystemMediaTransportControlsInterop> factory;
        hr = RoGetActivationFactory(name, IID_PPV_ARGS(factory.GetAddressOf()));
        if (FAILED(hr)) return hr;
        hr = factory->GetForWindow(reinterpret_cast<HWND>(window.winId()), IID_PPV_ARGS(controls.GetAddressOf()));
        if (FAILED(hr)) return hr;
        ComPtr<ButtonHandler> handler;
        handler.Attach(new Buttons(controller));
        hr = controls->add_ButtonPressed(handler.Get(), &token);
        if (FAILED(hr)) controls.Reset();
        return hr;
    }

public:
    WindowsMedia(DesktopMedia &controller, QWindow &window) {
        HRESULT result = initialize(controller, window);
        if (FAILED(result)) qWarning("System media controls unavailable (0x%lx)", result);
    }

    void publish(const DesktopMediaState &s, bool) override {
        if (inhibited != s.inhibitSleep()) {
            if (SetThreadExecutionState(ES_CONTINUOUS | (s.inhibitSleep() ? ES_DISPLAY_REQUIRED : 0)))
                inhibited = s.inhibitSleep();
        }
        if (!controls) return;
        controls->put_IsEnabled(s.loaded);
        controls->put_IsPlayEnabled(s.loaded);
        controls->put_IsPauseEnabled(s.loaded);
        controls->put_IsNextEnabled(s.accepts(MediaCommand::Next));
        controls->put_IsPreviousEnabled(s.accepts(MediaCommand::Previous));
        controls->put_PlaybackStatus(!s.loaded ? MediaPlaybackStatus_Closed :
            s.paused ? MediaPlaybackStatus_Paused : MediaPlaybackStatus_Playing);
        ComPtr<ISystemMediaTransportControlsDisplayUpdater> updater;
        if (FAILED(controls->get_DisplayUpdater(updater.GetAddressOf()))) return;
        updater->ClearAll();
        if (s.loaded) {
            HSTRING title;
            const auto text = s.title.toStdWString();
            if (FAILED(WindowsCreateString(text.c_str(), UINT32(text.size()), &title))) return;
            updater->put_Type(s.video ? MediaPlaybackType_Video : MediaPlaybackType_Music);
            if (s.video) {
                ComPtr<IVideoDisplayProperties> video;
                if (SUCCEEDED(updater->get_VideoProperties(video.GetAddressOf())) && video) video->put_Title(title);
            } else {
                ComPtr<IMusicDisplayProperties> music;
                if (SUCCEEDED(updater->get_MusicProperties(music.GetAddressOf())) && music) music->put_Title(title);
            }
            WindowsDeleteString(title);
        }
        updater->Update();
    }
    ~WindowsMedia() override {
        publish({}, false);
        if (controls) controls->remove_ButtonPressed(token);
        controls.Reset();
        if (SUCCEEDED(apartment)) RoUninitialize();
    }
};
}

std::unique_ptr<DesktopMediaBackend> DesktopMediaBackend::create(DesktopMedia &controller, QWindow &window) {
    return std::make_unique<WindowsMedia>(controller, window);
}
