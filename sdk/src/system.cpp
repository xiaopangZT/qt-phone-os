#include "phone/system.h"

#include <QTimer>

#ifdef PHONE_SDK_HAVE_IPC
#include "rep_phonesystem_replica.h"

#include <QRemoteObjectNode>
#include <QRemoteObjectPendingCallWatcher>
#endif

namespace Phone {

void Reply::finish(const QString &error)
{
    if (m_finished)
        return;
    m_finished = true;
    m_error = error;
    emit finished(m_error.isEmpty(), m_error);
    deleteLater();
}

struct System::Private
{
    QString callerId;
    int timeoutMs = DefaultTimeoutMs;
#ifdef PHONE_SDK_HAVE_IPC
    QRemoteObjectNode node;
    std::unique_ptr<PhoneSystemReplica> replica;
#endif
};

System::System(QObject *parent)
    : System(QUrl(QString::fromLatin1(DefaultUrl)), qEnvironmentVariable("PHONE_APP_ID"), parent)
{
}

System::System(const QUrl &url, const QString &callerId, QObject *parent)
    : QObject(parent)
    , d(new Private)
{
    d->callerId = callerId;
#ifdef PHONE_SDK_HAVE_IPC
    d->node.connectToNode(url);
    d->replica.reset(d->node.acquire<PhoneSystemReplica>());
    connect(d->replica.get(), &QRemoteObjectReplica::stateChanged, this, &System::availableChanged);
    connect(d->replica.get(), &PhoneSystemReplica::systemVersionChanged, this, &System::infoChanged);
    connect(d->replica.get(), &PhoneSystemReplica::serverUrlChanged, this, &System::infoChanged);
#else
    Q_UNUSED(url)
#endif
}

System::~System() = default;

void System::setTimeout(int ms)
{
    d->timeoutMs = ms;
}

bool System::isAvailable() const
{
#ifdef PHONE_SDK_HAVE_IPC
    return d->replica->state() == QRemoteObjectReplica::Valid;
#else
    return false;
#endif
}

int System::systemVersion() const
{
#ifdef PHONE_SDK_HAVE_IPC
    return d->replica->systemVersion();
#else
    return 0;
#endif
}

QString System::serverUrl() const
{
#ifdef PHONE_SDK_HAVE_IPC
    return d->replica->serverUrl();
#else
    return QString();
#endif
}

Reply *System::call(const std::function<void(Reply *)> &send)
{
    auto *reply = new Reply(this);
    QTimer::singleShot(d->timeoutMs, reply, [reply] {
        reply->finish(QStringLiteral("system service did not respond"));
    });
#ifdef PHONE_SDK_HAVE_IPC
    if (isAvailable()) {
        send(reply);
    } else {
        // 还没连上（刚启动或服务不在）：连上后再发，超时前一直没连上就以失败结束
        auto conn = std::make_shared<QMetaObject::Connection>();
        // 用 stateChanged 而不是 initialized：后者只在第一次初始化时发出，断线重连后不会再来
        *conn = connect(d->replica.get(), &QRemoteObjectReplica::stateChanged, reply, [this, reply, send, conn] {
            if (!isAvailable())
                return;
            QObject::disconnect(*conn);
            send(reply);
        });
    }
#else
    Q_UNUSED(send)
    // 没有 IPC 支持的构建（宿主机）：异步失败，让调用方先连上 finished
    QTimer::singleShot(0, reply, [reply] { reply->finish(QStringLiteral("system service not supported in this build")); });
#endif
    return reply;
}

#ifdef PHONE_SDK_HAVE_IPC
namespace {

void watch(Reply *reply, QRemoteObjectPendingReply<QString> pending, const std::function<void(const QString &)> &finish)
{
    auto *watcher = new QRemoteObjectPendingCallWatcher(pending, reply);
    QObject::connect(watcher, &QRemoteObjectPendingCallWatcher::finished, reply, [watcher, finish] {
        if (watcher->error() != QRemoteObjectPendingCall::NoError)
            finish(QStringLiteral("system service call failed"));
        else
            finish(watcher->returnValue().toString());
    });
}

} // namespace
#endif

// 对生成的 replica 方法做统一包装：发调用、等结果。
#ifdef PHONE_SDK_HAVE_IPC
#define PHONE_SYSTEM_CALL(expr) \
    call([=](Reply *reply) { watch(reply, d->replica->expr, [reply](const QString &e) { reply->finish(e); }); })
#else
#define PHONE_SYSTEM_CALL(expr) call(nullptr)
#endif

Reply *System::requestHome()
{
    return PHONE_SYSTEM_CALL(requestHome(d->callerId));
}

Reply *System::launchApp(const QString &appId)
{
    return PHONE_SYSTEM_CALL(launchApp(d->callerId, appId));
}

Reply *System::showToast(const QString &text)
{
    return PHONE_SYSTEM_CALL(showToast(d->callerId, text));
}

} // namespace Phone
