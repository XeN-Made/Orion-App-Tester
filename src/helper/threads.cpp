// ORION App Tester - Threads and locks for helper programs.
// Copyright (C) 2026 BlackBearReloaded
// SPDX-License-Identifier: GPL-3.0-or-later
//
// On the console a pthread_t, a pthread_mutex_t and the others are one pointer each. A lock
// that was only set to its starting value holds none yet and gets one when first used.

#include "helper/world.hpp"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <map>
#include <memory>
#include <mutex>
#include <thread>

#ifdef _WIN32
#include <process.h>
#include <windows.h>
#else
#include <pthread.h>
#endif

namespace tester::helper
{
namespace
{

using namespace bsd;

using StartFunction = CONSOLE void *(*)(void *);
using OnceFunction = CONSOLE void (*)();
using EndFunction = CONSOLE void (*)(void *);

// Large enough for the PC's own functions, which need more than the console's.
constexpr std::size_t kLeastStack = 1 << 20;

struct Attributes
{
    std::size_t stack = 2 << 20;
    bool detached = false;
};

struct Thread
{
    StartFunction start = nullptr;
    void *argument = nullptr;
    void *result = nullptr;
    std::mutex mutex;
    std::condition_variable changed;
    bool ended = false;
    bool detached = false;
    std::map<std::uint32_t, void *> values; // of keys
    void *leave[5] = {};                    // where pthread_exit() goes back to
};

thread_local Thread *t_self = nullptr;

std::mutex g_keys_mutex;
std::map<std::uint32_t, EndFunction> g_keys;
std::uint32_t g_next_key = 1;

Thread *self()
{
    if (t_self == nullptr)
        t_self = new Thread; // the thread main() runs on
    return t_self;
}

void run(void *given)
{
    auto *thread = static_cast<Thread *>(given);
    t_self = thread;
    // pthread_exit() comes back here. The plain kind of jump: a helper's functions carry
    // nothing that would let the PC's own unwind them.
    if (__builtin_setjmp(thread->leave) == 0)
        thread->result = thread->start(thread->argument);
    for (auto &[key, value] : thread->values)
    {
        EndFunction end = nullptr;
        {
            const std::lock_guard lock(g_keys_mutex);
            const auto found = g_keys.find(key);
            end = found != g_keys.end() ? found->second : nullptr;
        }
        if (end != nullptr && value != nullptr)
            end(value);
    }
    bool detached = false;
    {
        const std::lock_guard lock(thread->mutex);
        thread->ended = true;
        detached = thread->detached;
        thread->changed.notify_all();
    }
    if (detached)
        delete thread;
}

struct Work
{
    void (*function)(void *);
    void *argument;
};

#ifdef _WIN32
unsigned __stdcall enter(void *given)
#else
void *enter(void *given)
#endif
{
    const std::unique_ptr<Work> work(static_cast<Work *>(given));
    watch_for_faults();
    work->function(work->argument);
    return 0;
}

CONSOLE int c_create(Thread **out, Attributes *const *attributes, StartFunction start,
                     void *argument)
{
    const Attributes wanted =
        attributes != nullptr && *attributes != nullptr ? **attributes : Attributes{};
    auto thread = std::make_unique<Thread>();
    thread->start = start;
    thread->argument = argument;
    thread->detached = wanted.detached;
    *out = thread.get();
    if (!run_on_thread(run, thread.get(), std::max(wanted.stack, kLeastStack)))
        return kEagain;
    static_cast<void>(thread.release()); // its own from here: it goes when joined, or by itself
    return 0;
}

CONSOLE int c_join(Thread *thread, void **result)
{
    if (thread == t_self)
        return kEdeadlk;
    {
        std::unique_lock lock(thread->mutex);
        thread->changed.wait(lock, [&] { return thread->ended; });
    }
    if (result != nullptr)
        *result = thread->result;
    delete thread;
    return 0;
}

CONSOLE int c_detach(Thread *thread)
{
    bool ended = false;
    {
        const std::lock_guard lock(thread->mutex);
        thread->detached = true;
        ended = thread->ended;
    }
    if (ended)
        delete thread;
    return 0;
}

[[noreturn]] CONSOLE void c_exit(void *result)
{
    Thread *thread = self();
    thread->result = result;
    if (thread->start == nullptr)
        while (true) // the main thread: the others go on
            sleep_for(INT64_MAX);
    __builtin_longjmp(thread->leave, 1);
}

CONSOLE Thread *c_self()
{
    return self();
}

CONSOLE int c_equal(const Thread *a, const Thread *b)
{
    return a == b ? 1 : 0;
}

CONSOLE int c_yield()
{
    std::this_thread::yield();
    return 0;
}

CONSOLE int c_attr_init(Attributes **attributes)
{
    *attributes = new Attributes;
    return 0;
}

CONSOLE int c_attr_destroy(Attributes **attributes)
{
    delete *attributes;
    *attributes = nullptr;
    return 0;
}

CONSOLE int c_attr_setstacksize(Attributes **attributes, std::uint64_t size)
{
    (*attributes)->stack = size;
    return 0;
}

CONSOLE int c_attr_setdetachstate(Attributes **attributes, int state)
{
    (*attributes)->detached = state == 1;
    return 0;
}

CONSOLE int accepted(void *, std::int64_t)
{
    return 0;
}

// ---- Mutexes ----

constexpr int kErrorCheck = 1, kRecursive = 2, kNormal = 3;

struct Mutex
{
    std::mutex mutex;
    std::condition_variable freed;
    const void *owner = nullptr;
    int depth = 0;
    int type = kErrorCheck; // FreeBSD's usual one

    int lock(bool wait)
    {
        std::unique_lock hold(mutex);
        const void *me = self();
        if (owner == me)
        {
            if (type != kRecursive)
                return wait ? kEdeadlk : kEbusy;
            ++depth;
            return 0;
        }
        if (owner != nullptr && !wait)
            return kEbusy;
        freed.wait(hold, [&] { return owner == nullptr; });
        owner = me;
        depth = 1;
        return 0;
    }

    int unlock()
    {
        {
            const std::lock_guard hold(mutex);
            if (owner != self())
                return kEperm;
            if (--depth != 0)
                return 0;
            owner = nullptr;
        }
        freed.notify_one();
        return 0;
    }
};

std::mutex g_making;

// 0, and 1 for the "adaptive" kind, are what a lock holds before its first use.
template <typename Kind> Kind *made(Kind **place)
{
    const std::lock_guard lock(g_making);
    if (reinterpret_cast<std::uintptr_t>(*place) < 16)
        *place = new Kind;
    return *place;
}

template <typename Kind> CONSOLE int destroy(Kind **place)
{
    const std::lock_guard lock(g_making);
    if (reinterpret_cast<std::uintptr_t>(*place) >= 16)
        delete *place;
    *place = nullptr;
    return 0;
}

CONSOLE int c_mutex_init(Mutex **mutex, int *const *attributes)
{
    *mutex = new Mutex;
    if (attributes != nullptr && *attributes != nullptr)
        (*mutex)->type = **attributes;
    return 0;
}

CONSOLE int c_mutex_lock(Mutex **mutex)
{
    return made(mutex)->lock(true);
}

CONSOLE int c_mutex_trylock(Mutex **mutex)
{
    return made(mutex)->lock(false);
}

CONSOLE int c_mutex_unlock(Mutex **mutex)
{
    return made(mutex)->unlock();
}

CONSOLE int c_mutexattr_init(int **attributes)
{
    *attributes = new int{kErrorCheck};
    return 0;
}

CONSOLE int c_mutexattr_destroy(int **attributes)
{
    delete *attributes;
    *attributes = nullptr;
    return 0;
}

CONSOLE int c_mutexattr_settype(int **attributes, int type)
{
    if (type < kErrorCheck || type > kNormal + 1)
        return kEinval;
    **attributes = type;
    return 0;
}

// ---- Conditions ----

struct Condition
{
    std::mutex mutex;
    std::condition_variable changed;
    std::uint64_t waiting = 0; // how many wait now
    std::uint64_t woken = 0;   // wake-ups not yet taken
};

int wait_on(Condition *condition, Mutex *mutex,
            std::int64_t until) // on the wall clock; INT64_MAX: for ever
{
    std::unique_lock hold(condition->mutex);
    ++condition->waiting;
    mutex->unlock();
    bool woken = true;
    const auto called = [&] { return condition->woken != 0; };
    if (until == INT64_MAX)
        condition->changed.wait(hold, called);
    else
        woken = condition->changed.wait_for(
            hold, std::chrono::nanoseconds(std::max<std::int64_t>(until - wall_clock(), 0)),
            called);
    if (woken)
        --condition->woken;
    --condition->waiting;
    hold.unlock();
    mutex->lock(true);
    return woken ? 0 : kEtimedout;
}

CONSOLE int c_cond_init(Condition **condition, const void *)
{
    *condition = new Condition;
    return 0;
}

CONSOLE int c_cond_wait(Condition **condition, Mutex **mutex)
{
    return wait_on(made(condition), made(mutex), INT64_MAX);
}

CONSOLE int c_cond_timedwait(Condition **condition, Mutex **mutex, const Timespec *until)
{
    return wait_on(made(condition), made(mutex), until->seconds * 1000000000 + until->nanoseconds);
}

int wake(Condition *condition, bool all)
{
    {
        const std::lock_guard hold(condition->mutex);
        if (all)
            condition->woken = condition->waiting;
        else if (condition->woken < condition->waiting)
            ++condition->woken;
    }
    condition->changed.notify_all();
    return 0;
}

CONSOLE int c_cond_signal(Condition **condition)
{
    return wake(made(condition), false);
}

CONSOLE int c_cond_broadcast(Condition **condition)
{
    return wake(made(condition), true);
}

// ---- Once, and values of a thread's own ----

struct Once // pthread_once_t: a state, then a pointer
{
    std::int32_t state;
    void *mutex;
};

CONSOLE int c_once(Once *once, OnceFunction function)
{
    static std::recursive_mutex mutex;
    const std::lock_guard lock(mutex);
    if (once->state == 0)
    {
        once->state = 1;
        function();
    }
    return 0;
}

CONSOLE int c_key_create(std::uint32_t *key, EndFunction end)
{
    const std::lock_guard lock(g_keys_mutex);
    *key = g_next_key++;
    g_keys[*key] = end;
    return 0;
}

CONSOLE int c_key_delete(std::uint32_t key)
{
    const std::lock_guard lock(g_keys_mutex);
    return g_keys.erase(key) != 0 ? 0 : kEinval;
}

CONSOLE int c_setspecific(std::uint32_t key, void *value)
{
    self()->values[key] = value;
    return 0;
}

CONSOLE void *c_getspecific(std::uint32_t key)
{
    const auto found = self()->values.find(key);
    return found != self()->values.end() ? found->second : nullptr;
}

} // namespace

bool run_on_thread(void (*function)(void *), void *argument, std::size_t stack)
{
    auto work = std::make_unique<Work>(Work{function, argument});
#ifdef _WIN32
    // The size alone, without the flag for "reserve only", gets the whole stack at once.
    const auto handle =
        _beginthreadex(nullptr, static_cast<unsigned>(stack), enter, work.get(), 0, nullptr);
    if (handle == 0)
        return false;
    CloseHandle(reinterpret_cast<HANDLE>(handle));
#else
    pthread_attr_t attributes;
    pthread_attr_init(&attributes);
    pthread_attr_setstacksize(&attributes, stack);
    pthread_attr_setdetachstate(&attributes, PTHREAD_CREATE_DETACHED);
    pthread_t made;
    const bool ok = pthread_create(&made, &attributes, enter, work.get()) == 0;
    pthread_attr_destroy(&attributes);
    if (!ok)
        return false;
#endif
    static_cast<void>(work.release()); // the new thread's from here
    return true;
}

void add_threads(Table *table)
{
    table->add("pthread_create", c_create);
    table->add("pthread_join", c_join);
    table->add("pthread_detach", c_detach);
    table->add("pthread_exit", c_exit);
    table->add("pthread_self", c_self);
    table->add("pthread_equal", c_equal);
    table->add("pthread_yield", c_yield);
    table->add("sched_yield", c_yield);
    table->add("pthread_attr_init", c_attr_init);
    table->add("pthread_attr_destroy", c_attr_destroy);
    table->add("pthread_attr_setstacksize", c_attr_setstacksize);
    table->add("pthread_attr_setdetachstate", c_attr_setdetachstate);
    table->add("pthread_set_name_np", accepted);
    table->add("pthread_setname_np", accepted);

    table->add("pthread_mutex_init", c_mutex_init);
    table->add("pthread_mutex_destroy", destroy<Mutex>);
    table->add("pthread_mutex_lock", c_mutex_lock);
    table->add("pthread_mutex_trylock", c_mutex_trylock);
    table->add("pthread_mutex_unlock", c_mutex_unlock);
    table->add("pthread_mutexattr_init", c_mutexattr_init);
    table->add("pthread_mutexattr_destroy", c_mutexattr_destroy);
    table->add("pthread_mutexattr_settype", c_mutexattr_settype);

    table->add("pthread_cond_init", c_cond_init);
    table->add("pthread_cond_destroy", destroy<Condition>);
    table->add("pthread_cond_wait", c_cond_wait);
    table->add("pthread_cond_timedwait", c_cond_timedwait);
    table->add("pthread_cond_signal", c_cond_signal);
    table->add("pthread_cond_broadcast", c_cond_broadcast);

    table->add("pthread_once", c_once);
    table->add("pthread_key_create", c_key_create);
    table->add("pthread_key_delete", c_key_delete);
    table->add("pthread_setspecific", c_setspecific);
    table->add("pthread_getspecific", c_getspecific);
}

} // namespace tester::helper
