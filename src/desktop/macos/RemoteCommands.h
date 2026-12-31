#pragma once

#include "NowPlaying.h"
#include <QPointer>

#if !__has_feature(objc_arc)
#error "RemoteCommands.h returns blocks and needs -fobjc-arc"
#endif

// MediaPlayer keeps the handler after registration returns and may call it on any thread,
// including after the receiver is gone. The block owns its guard so it never reads the caller's frame.
template <class Receiver>
RemoteCommandHandler remoteCommandHandler(Receiver &receiver, MediaCommand action) {
    const QPointer<Receiver> guard(&receiver);
    return ^(double value) {
        dispatch_async(dispatch_get_main_queue(), ^{
            if (guard) guard->command(action, value);
        });
    };
}
