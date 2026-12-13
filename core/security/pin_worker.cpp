#include "security/pin_worker.h"

#include <QFutureInterface>
#include <QFutureWatcher>
#include <QRunnable>
#include <QThreadPool>

#include <optional>
#include <string>
#include <utility>

namespace mithnah::security {

namespace {

enum class Kind { Check, Change, Remove };

/// What the worker found.
struct Out {
    bool matched = false;
    std::optional<PinHash> hash;
    std::string hashError;
};

/// A private copy in a buffer nobody else shares.
QString privateCopy(const QString& s) { return QString(s.constData(), s.size()); }
QByteArray privateCopy(const QByteArray& b) { return QByteArray(b.constData(), b.size()); }
PinHash privateCopy(const PinHash& h) {
    PinHash c;
    c.iterations = h.iterations;
    c.salt = privateCopy(h.salt);
    c.hash = privateCopy(h.hash);
    return c;
}

void wipe(QString& s) {
    s.fill(QLatin1Char('0'));  // best effort: this buffer is ours alone
    s.clear();
}

PinResult unavailableResult() {
    PinResult r;
    r.outcome = PinOutcome::Unavailable;
    r.code = kErrUnavailable;
    return r;
}

}  // namespace

/// The worker's whole world: copies only.
struct PinWorker::Work {
    Kind kind = Kind::Check;
    QString pin;     ///< checkPin: the PIN; changePin/removePin: the current PIN
    QString newPin;  ///< changePin
    std::optional<PinHash> against;
    QByteArray salt;
    int iterations = 0;
};

namespace {

class Task : public QRunnable {
public:
    Task(Kind kind, QString pin, QString newPin, std::optional<PinHash> against, QByteArray salt, int iterations,
         std::function<void()> hook, QFutureInterface<Out> result)
        : kind_(kind), pin_(std::move(pin)), newPin_(std::move(newPin)), against_(std::move(against)), salt_(std::move(salt)),
          iterations_(iterations), hook_(std::move(hook)), result_(std::move(result)) {
        setAutoDelete(true);
    }
    void run() override {
        if (hook_) hook_();
        Out out;
        out.matched = against_ && pinMatches(pin_, *against_);
        if (kind_ == Kind::Change) {
            common::Result<PinHash> h = makePinHash(newPin_, salt_, iterations_);
            if (h.ok()) out.hash = std::move(h).value();
            else out.hashError = h.error().code;
        }
        wipe(pin_);
        wipe(newPin_);
        result_.reportResult(out);
        result_.reportFinished();
    }

private:
    Kind kind_;
    QString pin_;
    QString newPin_;
    std::optional<PinHash> against_;
    QByteArray salt_;
    int iterations_;
    std::function<void()> hook_;
    QFutureInterface<Out> result_;
};

}  // namespace

struct PinWorker::Run {
    quint64 id = 0;
    Kind kind = Kind::Check;
    std::optional<PinCheckJob> check;
    std::optional<PinChangeJob> change;
    Done done;
    QFutureWatcher<Out>* watcher = nullptr;
};

PinWorker::PinWorker(SecretsStore* store, QObject* parent) : QObject(parent), store_(store) {}

PinWorker::~PinWorker() { cancel(); }

void PinWorker::answer(const Done& done, const PinResult& r) {
    if (done) done(r);
}

void PinWorker::checkPin(const QString& pin, Done done) {
    cancel();
    if (!store_) return answer(done, unavailableResult());
    PinCheckStart s = store_->beginPinCheck();
    if (s.immediate) return answer(done, *s.immediate);
    if (!s.job) return answer(done, unavailableResult());  // the store promises one of the two; fail closed if it ever did not
    auto run = std::make_unique<Run>();
    run->kind = Kind::Check;
    run->done = std::move(done);
    Work w;
    w.kind = Kind::Check;
    w.pin = pin;
    w.against = s.job->hash;
    run->check = std::move(*s.job);
    startWork(std::move(run), w);
}

void PinWorker::changePin(const QString& newPin, const QString& currentPin, Done done) {
    cancel();
    if (!store_) return answer(done, unavailableResult());
    PinChangeStart s = store_->beginSetPin(newPin);
    if (s.immediate) return answer(done, *s.immediate);
    if (!s.job) return answer(done, unavailableResult());
    auto run = std::make_unique<Run>();
    run->kind = Kind::Change;
    run->done = std::move(done);
    Work w;
    w.kind = Kind::Change;
    w.pin = currentPin;
    w.newPin = newPin;
    w.against = s.job->current;
    w.salt = s.job->salt;
    w.iterations = s.job->iterations;
    run->change = std::move(*s.job);
    startWork(std::move(run), w);
}

void PinWorker::removePin(const QString& currentPin, Done done) {
    cancel();
    if (!store_) return answer(done, unavailableResult());
    PinChangeStart s = store_->beginClearPin();
    if (s.immediate) return answer(done, *s.immediate);
    if (!s.job) return answer(done, unavailableResult());
    auto run = std::make_unique<Run>();
    run->kind = Kind::Remove;
    run->done = std::move(done);
    Work w;
    w.kind = Kind::Remove;
    w.pin = currentPin;
    w.against = s.job->current;
    run->change = std::move(*s.job);
    startWork(std::move(run), w);
}

void PinWorker::startWork(std::unique_ptr<Run> run, const Work& work) {
    run->id = ++nextId_;
    QFutureInterface<Out> future;
    future.reportStarted();
    run->watcher = new QFutureWatcher<Out>(this);
    const quint64 id = run->id;
    connect(run->watcher, &QFutureWatcherBase::finished, this, [this, id] { onWorkerFinished(id); });
    run->watcher->setFuture(future.future());
    std::optional<PinHash> against;
    if (work.against) against = privateCopy(*work.against);
    run_ = std::move(run);
    QThreadPool::globalInstance()->start(new Task(work.kind, privateCopy(work.pin), privateCopy(work.newPin), std::move(against),
                                                  privateCopy(work.salt), work.iterations, hook_, future));
}

void PinWorker::cancel() {
    if (!run_) return;
    std::unique_ptr<Run> run = std::move(run_);
    run->watcher->disconnect(this);
    run->watcher->deleteLater();  // a worker still running reports into a future nobody listens to any more
    // `run` goes out of scope here: its job (and so the store's place) is released, its done is never called
}

void PinWorker::onWorkerFinished(quint64 id) {
    if (!run_ || run_->id != id) return;  // a cancelled or replaced call
    std::unique_ptr<Run> run = std::move(run_);
    Out out;
    if (run->watcher->future().resultCount() > 0) out = run->watcher->result();
    run->watcher->deleteLater();
    PinResult r = unavailableResult();
    if (store_) {
        switch (run->kind) {
        case Kind::Check:
            r = store_->finishPinCheck(*run->check, out.matched);
            break;
        case Kind::Change: {
            const common::Result<PinHash> h = out.hash ? common::Result<PinHash>(*out.hash)
                                                       : common::Result<PinHash>(common::Error{out.hashError.empty() ? kErrInternal : out.hashError, "PIN hash not made"});
            r = store_->commitPin(*run->change, out.matched, h);
            break;
        }
        case Kind::Remove:
            r = store_->commitClearPin(*run->change, out.matched);
            break;
        }
    }
    Done done = std::move(run->done);
    run.reset();  // the job goes before done runs: a done that starts the next call must not meet a place still held
    answer(done, r);
}

}  // namespace mithnah::security
