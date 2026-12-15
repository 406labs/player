#include "SingleInstance.h"
#include <QCryptographicHash>
#include <QDebug>
#include <QDeadlineTimer>
#include <QDir>
#include <QFileInfo>
#include <QLocalServer>
#include <QLocalSocket>
#include <QThread>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#else
#include <QFile>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

SingleInstance::SingleInstance(QString name) : name(std::move(name)) {}

SingleInstance::~SingleInstance() {
    delete server;
#ifdef Q_OS_WIN
    if (mutex) CloseHandle(mutex);
#else
    if (lockFile >= 0) close(lockFile);
#endif
}

QString SingleInstance::userName() {
    const auto user = QCryptographicHash::hash(QDir::homePath().toUtf8(), QCryptographicHash::Sha256).toHex().left(16);
    return QStringLiteral("406labs-player-") + QString::fromLatin1(user);
}

// The operating system releases the lock when the process exits, so a crash never leaves it held.
bool SingleInstance::claim() {
#ifdef Q_OS_WIN
    const auto object = (QStringLiteral("Local\\") + name).toStdWString();
    mutex = CreateMutexW(nullptr, FALSE, object.c_str());
    if (!mutex) return false;
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        CloseHandle(mutex);
        mutex = nullptr;
        return false;
    }
    return true;
#else
    const auto path = QFile::encodeName(QDir::temp().filePath(name + ".lock"));
    lockFile = open(path.constData(), O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (lockFile < 0) return false;
    if (flock(lockFile, LOCK_EX | LOCK_NB) == 0) return true;
    close(lockFile);
    lockFile = -1;
    return false;
#endif
}

bool SingleInstance::forward(const QString &media, const QString &activation, int waitMs) {
    primary = claim();
    if (primary) return false;
    // One line per launch: the absolute path, then a NUL and the activation token if there is one.
    // Paths never contain NUL.
    auto message = (media.isEmpty() ? QString() : QFileInfo(media).absoluteFilePath()).toUtf8();
    if (!activation.isEmpty()) message.append('\0').append(activation.toUtf8());
    message += '\n';
#ifdef Q_OS_WIN
    // Windows only lets a background process take focus when the foreground one allows it.
    // The shell starts this launch in the foreground, so pass that on to the running Player.
    AllowSetForegroundWindow(ASFW_ANY);
#endif
    // The running Player may still be starting. Its window shows once it reads the message.
    const QDeadlineTimer deadline(waitMs);
    do {
        QLocalSocket socket;
        socket.connectToServer(name);
        if (socket.waitForConnected(250)) {
            socket.write(message);
            // Once written, the message stays readable after this process exits.
            // Never retry a written message: the running Player could open it twice.
            const bool sent = socket.waitForBytesWritten(2000);
            socket.disconnectFromServer();
            if (sent) return true;
        }
        QThread::msleep(50);
    } while (!deadline.hasExpired());
    qWarning("Another Player window did not respond. Opening a new one.");
    return false;
}

bool SingleInstance::listen(std::function<void(const QString &, const QString &)> open) {
    if (!primary) return false;
    server = new QLocalServer;
    server->setSocketOptions(QLocalServer::UserAccessOption);
    // Only the lock owner gets here, so any existing endpoint is left over from a crash.
    QLocalServer::removeServer(name);
    if (!server->listen(name)) {
        qWarning().noquote() << "Player cannot accept files from other launches:" << server->errorString();
        return false;
    }
    QObject::connect(server, &QLocalServer::newConnection, this, [this, open] {
        while (auto *socket = server->nextPendingConnection()) {
            auto buffer = std::make_shared<QByteArray>();
            auto deliver = [socket, buffer, open] {
                if (socket->isReadable()) *buffer += socket->readAll();
                for (qsizetype end; (end = buffer->indexOf('\n')) >= 0; buffer->remove(0, end + 1)) {
                    const auto line = buffer->left(end);
                    const auto split = line.indexOf('\0');
                    open(QString::fromUtf8(line.left(split < 0 ? end : split)),
                         split < 0 ? QString() : QString::fromUtf8(line.mid(split + 1)));
                }
            };
            QObject::connect(socket, &QLocalSocket::readyRead, socket, deliver);
            QObject::connect(socket, &QLocalSocket::disconnected, socket, [socket, deliver] {
                deliver();
                socket->deleteLater();
            });
            // Data can arrive before these connections exist.
            deliver();
        }
    });
    return true;
}
