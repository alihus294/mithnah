#include "shell/pin_check.h"

#include <QFutureInterface>
#include <QFutureWatcher>
#include <QRunnable>
#include <QThreadPool>

#include <utility>

namespace mithnah::shell {

namespace {

/// The worker's whole world: its own copy of the PIN, its own copy of the hash and the future it reports to. It holds no pointer to the
/// store, the dialog or the PinCheck, so nothing it does can touch an object that is gone.
class MatchTask : public QRunnable {
public:
    MatchTask(QString pin, security::PinHash hash, PinCheck::Matcher matcher, QFutureInterface<bool> result)
        : pin_(std::move(pin)), hash_(std::move(hash)), matcher_(std::move(matcher)), result_(std::move(result)) {
        setAutoDelete(true);
    }
    void run() override {
        const bool ok = matcher_(pin_, hash_);
        pin_.fill(QLatin1Char('0'));   // best effort: this buffer is ours alone (see PinCheck::start)
        pin_.clear();
        result_.reportResult(ok);
        result_.reportFinished();
    }

private:
    QString pin_;
    security::PinHash hash_;
    PinCheck::Matcher matcher_;
    QFutureInterface<bool> result_;
};

/// A private copy of the digits in a buffer nobody else shares.
QString privateCopy(const QString& s) { return QString(s.constData(), s.size()); }

}  // namespace

struct PinCheck::Run {
    quint64 id = 0;
    security::PinCheckJob job;
    Done done;
    QFutureWatcher<bool>* watcher = nullptr;
};

PinCheck::PinCheck(security::SecretsStore* store, QObject* parent)
    : QObject(parent), store_(store), matcher_([](const QString& pin, const security::PinHash& hash) { return security::pinMatches(pin, hash); }) {}

PinCheck::~PinCheck() { cancel(); }

void PinCheck::start(const QString& pin, Done done) {
    cancel();
    if (!store_) {
        security::PinResult r;
        r.outcome = security::PinOutcome::Unavailable;
        r.code = security::kErrUnavailable;
        if (done) done(r);
        return;
    }
    security::PinCheckStart s = store_->beginPinCheck();
    if (s.immediate) {
        if (done) done(*s.immediate);
        return;
    }
    if (!s.job) {   // the store promises exactly one of the two; fail closed if it ever did not
        security::PinResult r;
        r.outcome = security::PinOutcome::Unavailable;
        r.code = security::kErrUnavailable;
        if (done) done(r);
        return;
    }

    auto run = std::make_unique<Run>();
    run->id = ++nextId_;
    run->done = std::move(done);
    run->job = std::move(*s.job);

    QFutureInterface<bool> future;
    future.reportStarted();
    run->watcher = new QFutureWatcher<bool>(this);
    const quint64 id = run->id;
    connect(run->watcher, &QFutureWatcherBase::finished, this, [this, id] { onWorkerFinished(id); });
    run->watcher->setFuture(future.future());

    security::PinHash hash = run->job.hash;   // the worker's copy: its own buffers
    hash.salt = QByteArray(hash.salt.constData(), hash.salt.size());
    hash.hash = QByteArray(hash.hash.constData(), hash.hash.size());
    run_ = std::move(run);
    QThreadPool::globalInstance()->start(new MatchTask(privateCopy(pin), std::move(hash), matcher_, future));
}

void PinCheck::cancel() {
    if (!run_) return;
    std::unique_ptr<Run> run = std::move(run_);
    run->watcher->disconnect(this);
    run->watcher->deleteLater();   // a worker still running reports into a future nobody listens to any more
    // `run` goes out of scope here: its job (and so the store's place) is released, its done is never called
}

void PinCheck::onWorkerFinished(quint64 id) {
    if (!run_ || run_->id != id) return;   // a cancelled or replaced check
    std::unique_ptr<Run> run = std::move(run_);
    const bool matched = run->watcher->future().resultCount() > 0 && run->watcher->result();
    run->watcher->deleteLater();
    security::PinResult r;
    if (store_) {
        r = store_->finishPinCheck(run->job, matched);
    } else {
        r.outcome = security::PinOutcome::Unavailable;
        r.code = security::kErrUnavailable;
    }
    Done done = std::move(run->done);
    run.reset();   // the job goes before done runs: a done that starts the next check must not meet a place still held
    if (done) done(r);
}

}  // namespace mithnah::shell
