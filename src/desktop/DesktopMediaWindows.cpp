#include "DesktopMedia.h"
#include "windows/SystemMediaControls.h"
#include <QWindow>
#include <roapi.h>
#include <systemmediatransportcontrolsinterop.h>
#include <winstring.h>

namespace {
using namespace ABI::Windows::Media;
using Microsoft::WRL::ComPtr;
using SystemMedia::ButtonHandler;
using SystemMedia::PositionHandler;

// MinGW provides the WinRT ABI but not the C++/WinRT projection.
HRESULT activationFactory(const wchar_t *className, REFIID id, void **result) {
    HSTRING_HEADER header;
    HSTRING name;
    const HRESULT hr = WindowsCreateStringReference(className, UINT32(wcslen(className)), &header, &name);
    return FAILED(hr) ? hr : RoGetActivationFactory(name, id, result);
}

class WindowsMedia final : public DesktopMediaBackend {
    const HRESULT apartment = RoInitialize(RO_INIT_SINGLETHREADED);
    ComPtr<ISystemMediaTransportControls> controls;
    ComPtr<ISystemMediaTransportControls2> seekable;
    ComPtr<ISystemMediaTransportControlsTimelineProperties> timeline;
    ComPtr<ABI::Windows::Storage::Streams::IRandomAccessStreamReferenceStatics> streams;
    EventRegistrationToken buttons{}, seeks{};
    qint64 artworkKey = 0;
    QByteArray thumbnail;
    bool played = false;
    bool inhibited = false;

    HRESULT initialize(DesktopMedia &controller, QWindow &window) {
        if (FAILED(apartment) && apartment != RPC_E_CHANGED_MODE) return apartment;
        ComPtr<ISystemMediaTransportControlsInterop> factory;
        HRESULT hr = activationFactory(RuntimeClass_Windows_Media_SystemMediaTransportControls,
                                       IID_PPV_ARGS(factory.GetAddressOf()));
        if (FAILED(hr)) return hr;
        hr = factory->GetForWindow(reinterpret_cast<HWND>(window.winId()), IID_PPV_ARGS(controls.GetAddressOf()));
        if (FAILED(hr)) return hr;
        hr = controls->add_ButtonPressed(SystemMedia::handler<ButtonHandler>(controller).Get(), &buttons);
        if (FAILED(hr)) controls.Reset();
        return hr;
    }

    // The timeline is optional: without it the buttons and title keep working.
    HRESULT initializeTimeline(DesktopMedia &controller) {
        HRESULT hr = controls.As(&seekable);
        if (FAILED(hr)) return hr;
        ComPtr<IActivationFactory> factory;
        hr = activationFactory(RuntimeClass_Windows_Media_SystemMediaTransportControlsTimelineProperties,
                               IID_PPV_ARGS(factory.GetAddressOf()));
        ComPtr<IInspectable> instance;
        if (SUCCEEDED(hr)) hr = factory->ActivateInstance(instance.GetAddressOf());
        if (SUCCEEDED(hr)) hr = instance.As(&timeline);
        if (SUCCEEDED(hr))
            hr = seekable->add_PlaybackPositionChangeRequested(
                SystemMedia::handler<PositionHandler>(controller).Get(), &seeks);
        if (FAILED(hr)) {
            seekable.Reset();
            timeline.Reset();
        }
        return hr;
    }

    void publishThumbnail(ISystemMediaTransportControlsDisplayUpdater *updater, const DesktopMediaState &s) {
        if (artworkKey != s.artwork.cacheKey()) {
            artworkKey = s.artwork.cacheKey();
            thumbnail = SystemMedia::encodeThumbnail(s.artwork);
        }
        if (thumbnail.isEmpty()) return;
        if (!streams && FAILED(activationFactory(RuntimeClass_Windows_Storage_Streams_RandomAccessStreamReference,
                                                 IID_PPV_ARGS(streams.GetAddressOf()))))
            return;
        const auto stream = SystemMedia::thumbnailStream(thumbnail);
        ComPtr<ABI::Windows::Storage::Streams::IRandomAccessStreamReference> reference;
        if (stream && SUCCEEDED(streams->CreateFromStream(stream.Get(), reference.GetAddressOf())))
            updater->put_Thumbnail(reference.Get());
    }

    void publishTimeline(const DesktopMediaState &s) {
        if (!seekable) return;
        seekable->put_PlaybackRate(s.rate);
        const SystemMedia::Timeline values = SystemMedia::timeline(s);
        timeline->put_StartTime({0});
        timeline->put_MinSeekTime({0});
        timeline->put_EndTime({values.end});
        timeline->put_MaxSeekTime({values.maxSeek});
        timeline->put_Position({values.position});
        seekable->UpdateTimelineProperties(timeline.Get());
    }

public:
    WindowsMedia(DesktopMedia &controller, QWindow &window) {
        HRESULT result = initialize(controller, window);
        if (FAILED(result)) qWarning("System media controls unavailable (0x%lx)", result);
        else if (FAILED(result = initializeTimeline(controller)))
            qWarning("System media timeline unavailable (0x%lx)", result);
    }

    bool showsArtwork() const override { return true; }

    // Republished on changes and seeks; the system advances the position while playing.
    void publish(const DesktopMediaState &s, bool) override {
        if (inhibited != s.inhibitSleep()) {
            if (SetThreadExecutionState(ES_CONTINUOUS | (s.inhibitSleep() ? ES_DISPLAY_REQUIRED : 0)))
                inhibited = s.inhibitSleep();
        }
        if (!controls) return;
        // Windows could favor controls that were just enabled, and showing History isn't playing.
        played = played || s.loaded;
        const bool offered = played && s.playable();
        controls->put_IsEnabled(offered);
        controls->put_IsPlayEnabled(offered);
        controls->put_IsPauseEnabled(offered);
        controls->put_IsNextEnabled(s.accepts(MediaCommand::Next));
        controls->put_IsPreviousEnabled(s.accepts(MediaCommand::Previous));
        controls->put_PlaybackStatus(!offered ? MediaPlaybackStatus_Closed :
            s.paused ? MediaPlaybackStatus_Paused : MediaPlaybackStatus_Playing);
        publishTimeline(s);
        ComPtr<ISystemMediaTransportControlsDisplayUpdater> updater;
        if (FAILED(controls->get_DisplayUpdater(updater.GetAddressOf()))) return;
        updater->ClearAll();
        if (offered) {
            HSTRING title;
            const auto text = s.title.toStdWString();
            if (FAILED(WindowsCreateString(text.c_str(), UINT32(text.size()), &title))) return;
            updater->put_Type(s.video ? MediaPlaybackType_Video : MediaPlaybackType_Music);
            publishThumbnail(updater.Get(), s);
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
        if (seekable) seekable->remove_PlaybackPositionChangeRequested(seeks);
        if (controls) controls->remove_ButtonPressed(buttons);
        seekable.Reset();
        timeline.Reset();
        streams.Reset();
        controls.Reset();
        if (SUCCEEDED(apartment)) RoUninitialize();
    }
};
}

std::unique_ptr<DesktopMediaBackend> DesktopMediaBackend::create(DesktopMedia &controller, QWindow &window) {
    return std::make_unique<WindowsMedia>(controller, window);
}
