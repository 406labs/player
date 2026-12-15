#include "SystemMediaControls.h"
#include <QDebug>
#include <QImage>
#include <QThread>
#include <roapi.h>
#include <winstring.h>
#include <cstring>
#include <memory>
#include <thread>
#include <vector>
#define CHECK(test) do { if (!(test)) { qCritical() << __LINE__ << #test; return 1; } } while (false)

namespace {
using namespace SystemMedia;
using Microsoft::WRL::ComPtr;

// Stands in for DesktopMedia without a Playback or a window registered with the system.
struct Receiver : QObject {
    struct Command { MediaCommand action; double value; bool mainThread; };
    std::vector<Command> received;
    void command(MediaCommand action, double value) {
        received.push_back({action, value, QThread::currentThread() == QCoreApplication::instance()->thread()});
    }
};

int liveReceivers = 0;
struct CountedReceiver : Receiver {
    CountedReceiver() { ++liveReceivers; }
    ~CountedReceiver() override { --liveReceivers; }
};

// Event arguments as the system passes them; handlers must not keep them.
template <class Interface>
struct Event : Interface {
    HRESULT result = S_OK;
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void **out) override {
        *out = id == __uuidof(IUnknown) || id == __uuidof(IInspectable) || id == __uuidof(Interface) ? this : nullptr;
        return *out ? S_OK : E_NOINTERFACE;
    }
    ULONG STDMETHODCALLTYPE AddRef() override { return 1; }
    ULONG STDMETHODCALLTYPE Release() override { return 1; }
    HRESULT STDMETHODCALLTYPE GetIids(ULONG *, IID **) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetRuntimeClassName(HSTRING *) override { return E_NOTIMPL; }
    HRESULT STDMETHODCALLTYPE GetTrustLevel(TrustLevel *level) override { *level = BaseTrust; return S_OK; }
};

struct Button final : Event<ISystemMediaTransportControlsButtonPressedEventArgs> {
    SystemMediaTransportControlsButton button;
    explicit Button(SystemMediaTransportControlsButton pressed) : button(pressed) {}
    HRESULT STDMETHODCALLTYPE get_Button(SystemMediaTransportControlsButton *value) override {
        *value = button;
        return result;
    }
};

struct Position final : Event<IPlaybackPositionChangeRequestedEventArgs> {
    INT64 ticks;
    explicit Position(INT64 requested) : ticks(requested) {}
    HRESULT STDMETHODCALLTYPE get_RequestedPlaybackPosition(ABI::Windows::Foundation::TimeSpan *value) override {
        value->Duration = ticks;
        return result;
    }
};

struct Handlers { ComPtr<ButtonHandler> buttons; ComPtr<PositionHandler> seeks; };

// Registers handlers the way WindowsMedia does; the system keeps them after this frame returns.
__attribute__((noinline)) Handlers bind(Receiver &receiver) {
    return {handler<ButtonHandler>(receiver), handler<PositionHandler>(receiver)};
}

// Reuses the stack that held the binding frame, as later work on the main thread would.
__attribute__((noinline)) void clobberStack() {
    volatile unsigned char bytes[16384];
    memset(const_cast<unsigned char *>(bytes), 0xaa, sizeof bytes);
}

// The system raises these events on its own threads.
template <class Deliver>
void onThreads(int threads, Deliver deliver) {
    std::vector<std::thread> workers;
    for (int i = 0; i < threads; ++i) workers.emplace_back(deliver, i);
    for (auto &worker : workers) worker.join();
}

void drainMainThread() { QCoreApplication::sendPostedEvents(); }

DesktopMediaState loaded(double position, double duration) {
    DesktopMediaState state;
    state.loaded = true;
    state.position = position;
    state.duration = duration;
    return state;
}
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    const HRESULT apartment = RoInitialize(RO_INIT_MULTITHREADED);

    // Buttons and position requests reach the receiver on the main thread with their values.
    {
        Receiver receiver;
        Handlers handlers = bind(receiver);
        clobberStack();
        const std::vector<std::pair<SystemMediaTransportControlsButton, MediaCommand>> buttons = {
            {SystemMediaTransportControlsButton_Play, MediaCommand::Play},
            {SystemMediaTransportControlsButton_Pause, MediaCommand::Pause},
            {SystemMediaTransportControlsButton_Stop, MediaCommand::Pause},
            {SystemMediaTransportControlsButton_Next, MediaCommand::Next},
            {SystemMediaTransportControlsButton_Previous, MediaCommand::Previous}};
        for (const auto &[button, action] : buttons) {
            std::thread([&, button = button] {
                Button event(button);
                handlers.buttons->Invoke(nullptr, &event);
            }).join();
        }
        std::thread([&] {
            Button ignored(SystemMediaTransportControlsButton_FastForward);
            handlers.buttons->Invoke(nullptr, &ignored);
            Position seek(125000000);
            handlers.seeks->Invoke(nullptr, &seek);
        }).join();
        CHECK(receiver.received.empty());
        drainMainThread();
        CHECK(receiver.received.size() == buttons.size() + 1);
        for (size_t i = 0; i < buttons.size(); ++i) {
            const auto &command = receiver.received[i];
            CHECK(command.action == buttons[i].second && command.value == 0 && command.mainThread);
        }
        const auto &seek = receiver.received.back();
        CHECK(seek.action == MediaCommand::Seek && seek.value == 12.5 && seek.mainThread);
    }

    // Malformed or failing events are reported and post nothing.
    {
        Receiver receiver;
        Handlers handlers = bind(receiver);
        CHECK(handlers.buttons->Invoke(nullptr, nullptr) == E_POINTER);
        CHECK(handlers.seeks->Invoke(nullptr, nullptr) == E_POINTER);
        Button broken(SystemMediaTransportControlsButton_Play);
        broken.result = E_FAIL;
        Position unreadable(10);
        unreadable.result = E_FAIL;
        CHECK(handlers.buttons->Invoke(nullptr, &broken) == E_FAIL);
        CHECK(handlers.seeks->Invoke(nullptr, &unreadable) == E_FAIL);
        drainMainThread();
        CHECK(receiver.received.empty());
    }

    // Repeated Play/Pause from several threads all arrive once each.
    {
        Receiver receiver;
        Handlers handlers = bind(receiver);
        clobberStack();
        for (int round = 0; round < 20; ++round) {
            onThreads(10, [&](int i) {
                Button event(i % 2 ? SystemMediaTransportControlsButton_Pause : SystemMediaTransportControlsButton_Play);
                handlers.buttons->Invoke(nullptr, &event);
            });
            clobberStack();
            drainMainThread();
        }
        CHECK(receiver.received.size() == 200);
        for (const auto &command : receiver.received)
            CHECK((command.action == MediaCommand::Play || command.action == MediaCommand::Pause) && command.mainThread);
    }

    // Commands queued before and raised after the receiver is destroyed are dropped.
    {
        auto receiver = std::make_unique<CountedReceiver>();
        Handlers handlers = bind(*receiver);
        clobberStack();
        auto deliver = [&](int i) {
            Button button(SystemMediaTransportControlsButton_Play);
            handlers.buttons->Invoke(nullptr, &button);
            Position seek(INT64(i) * 10000000);
            handlers.seeks->Invoke(nullptr, &seek);
        };
        onThreads(5, deliver);
        receiver.reset();
        CHECK(liveReceivers == 0);
        drainMainThread();
        onThreads(5, deliver);
        drainMainThread();
    }

    // Handlers are agile COM objects that the system may hold and release.
    {
        Receiver receiver;
        ComPtr<PositionHandler> seeks = handler<PositionHandler>(receiver);
        ComPtr<IAgileObject> agile;
        CHECK(SUCCEEDED(seeks.As(&agile)));
        ComPtr<ButtonHandler> wrong;
        CHECK(seeks.As(&wrong) == E_NOINTERFACE);
        agile.Reset();
        CHECK(seeks.Get()->AddRef() == 2 && seeks.Get()->Release() == 1);
    }

    // Artwork reaches the system as a WinRT stream over the encoded still.
    {
        CHECK(encodeThumbnail({}).isEmpty() && !thumbnailStream({}));
        QImage still(64, 36, QImage::Format_RGB32);
        still.fill(QColor(200, 40, 20));
        const QByteArray bytes = encodeThumbnail(still);
        CHECK(!bytes.isEmpty());
        for (int round = 0; round < 2; ++round) {
            const auto stream = thumbnailStream(bytes);
            UINT64 size = 0;
            CHECK(stream && SUCCEEDED(stream->get_Size(&size)) && size == UINT64(bytes.size()));
            ComPtr<IStream> reader;
            CHECK(SUCCEEDED(CreateStreamOverRandomAccessStream(stream.Get(), IID_PPV_ARGS(reader.GetAddressOf()))));
            QByteArray copy(bytes.size(), Qt::Uninitialized);
            ULONG read = 0;
            CHECK(SUCCEEDED(reader->Read(copy.data(), ULONG(copy.size()), &read)) && read == ULONG(bytes.size()));
            const QImage decoded = QImage::fromData(copy, "PNG");
            CHECK(decoded.size() == still.size() && decoded.pixel(10, 10) == still.pixel(10, 10));
        }
        CHECK(SUCCEEDED(apartment) || apartment == RPC_E_CHANGED_MODE);
        HSTRING_HEADER header;
        HSTRING name;
        const auto className = RuntimeClass_Windows_Storage_Streams_RandomAccessStreamReference;
        CHECK(SUCCEEDED(WindowsCreateStringReference(className, UINT32(wcslen(className)), &header, &name)));
        ComPtr<ABI::Windows::Storage::Streams::IRandomAccessStreamReferenceStatics> streams;
        CHECK(SUCCEEDED(RoGetActivationFactory(name, IID_PPV_ARGS(streams.GetAddressOf()))));
        ComPtr<ABI::Windows::Storage::Streams::IRandomAccessStreamReference> reference;
        CHECK(SUCCEEDED(streams->CreateFromStream(thumbnailStream(bytes).Get(), reference.GetAddressOf())) && reference);
    }

    // The timeline mirrors the published state in 100 ns ticks.
    {
        const Timeline none = timeline({});
        CHECK(none.end == 0 && none.position == 0 && none.maxSeek == 0);
        const Timeline playing = timeline(loaded(8.25, 30));
        CHECK(playing.end == 300000000 && playing.position == 82500000 && playing.maxSeek == 300000000);
        const Timeline unknown = timeline(loaded(4, 0));
        CHECK(unknown.end == 0 && unknown.position == 0 && unknown.maxSeek == 0);
        CHECK(timeline(loaded(31, 30)).position == 300000000);
        CHECK(timeline(loaded(-1, 30)).position == 0);
        CHECK(timeline(loaded(qQNaN(), 30)).position == 0);
        CHECK(timeline(loaded(1, qInf())).end == 0);
        DesktopMediaState unloaded = loaded(8, 30);
        unloaded.loaded = false;
        CHECK(timeline(unloaded).end == 0);
    }
}
