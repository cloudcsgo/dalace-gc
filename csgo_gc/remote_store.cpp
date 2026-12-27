#include "stdafx.h"
#include "remote_store.h"

#include <chrono>
#include <condition_variable>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <string>
#include <vector>
#include <mutex>
#include <thread>
#include <unordered_map>

#ifndef GC_REMOTE_URL
#define GC_REMOTE_URL ""
#endif

#ifndef GC_REMOTE_KEY
#define GC_REMOTE_KEY ""
#endif

namespace
{
constexpr std::string_view PathPrefix = "csgo/gc/";
constexpr std::string_view FileExtension = ".vt";
constexpr int RequestTimeoutMs = 8000;
constexpr auto RetryBackoff = std::chrono::seconds(10);
constexpr size_t MaxLogMessages = 100;

using Clock = std::chrono::steady_clock;
using Transport = RemoteStore::Transport;

struct Entry
{
    std::string content;
    bool exists = false;     // файл есть (получен с сайта или записан нами)
    bool missing = false;    // сайт ответил 404, повторно не спрашиваем
    bool loadFailed = false; // загрузить не удалось, фоновый поток будет повторять
    bool dirty = false;      // есть запись, ещё не отправленная на сайт
    int64_t rev = 0;         // последняя известная версия на сайте
    uint64_t gen = 0;        // меняется при каждом изменении содержимого
    int failures = 0;
    Clock::time_point lastFail{};
    Clock::time_point nextAttempt{};
};

struct State
{
    std::mutex mutex;
    std::condition_variable wake; // будит фоновый поток
    std::condition_variable idle; // будит тех, кто ждёт отправки
    std::unordered_map<std::string, Entry> entries;
    std::vector<std::string> log;

    std::thread worker;
    bool workerStarted = false;
    bool stop = false;

    Transport transport;
    std::string url;
    std::string key;
    bool configured = false;
    bool disabled = false;
    uint64_t steamId = 0;

    Clock::time_point lastPoll{};
    std::chrono::milliseconds pollInterval{ 10000 };
};

// специально не удаляется: при выгрузке библиотеки вместе с процессом деструктор живого потока уронил бы игру
State &S()
{
    static State *state = new State;
    return *state;
}

void Logf(State &s, const char *format, ...)
{
    char buffer[512];
    va_list args;
    va_start(args, format);
    vsnprintf(buffer, sizeof(buffer), format, args);
    va_end(args);

    if (s.log.size() < MaxLogMessages)
    {
        s.log.emplace_back(buffer);
    }
}

void ConfigureLocked(State &s)
{
    if (s.configured)
    {
        return;
    }
    s.configured = true;

    s.url = GC_REMOTE_URL;
    s.key = GC_REMOTE_KEY;

    // для отладки адрес и ключ можно переопределить переменными окружения
    if (const char *url = getenv("CSGO_GC_REMOTE_URL"); url && *url)
    {
        s.url = url;
    }
    if (const char *key = getenv("CSGO_GC_REMOTE_KEY"); key && *key)
    {
        s.key = key;
    }

    while (!s.url.empty() && s.url.back() == '/')
    {
        s.url.pop_back();
    }

    if (!s.transport)
    {
        s.transport = RemoteStore::HttpRequest;
    }
}

bool NameFromPath(const char *path, std::string &name)
{
    std::string_view p{ path };
    if (!p.starts_with(PathPrefix))
    {
        return false;
    }
    p.remove_prefix(PathPrefix.size());

    if (p.size() <= FileExtension.size() || !p.ends_with(FileExtension))
    {
        return false;
    }

    for (char c : p)
    {
        const bool allowed = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '.';
        if (!allowed)
        {
            return false;
        }
    }

    // ровно одна точка: перед расширением
    if (p.find('.') != p.size() - FileExtension.size())
    {
        return false;
    }

    name = p;
    return true;
}

std::string FileUrl(const State &s, uint64_t steamId, const std::string &name, int64_t haveRev = -1)
{
    std::string url = s.url + "/api/gc-file?steamid=" + std::to_string(steamId) + "&name=" + name;
    if (haveRev >= 0)
    {
        url += "&have_rev=" + std::to_string(haveRev);
    }
    return url;
}

void WorkerMain();

void StartWorkerLocked(State &s)
{
    if (s.workerStarted)
    {
        return;
    }
    s.workerStarted = true;
    s.stop = false;
    s.worker = std::thread{ WorkerMain };
}

bool AnyDirtyLocked(const State &s)
{
    for (const auto &[name, entry] : s.entries)
    {
        if (entry.dirty)
        {
            return true;
        }
    }
    return false;
}

Clock::duration Backoff(int failures)
{
    // 2, 4, 8, ... секунд, но не больше минуты
    const int seconds = std::min(60, 1 << std::min(failures, 6));
    return std::chrono::seconds(seconds);
}

void UploadLocked(State &s, std::unique_lock<std::mutex> &lock)
{
    std::vector<std::string> due;
    const Clock::time_point now = Clock::now();
    for (const auto &[name, entry] : s.entries)
    {
        if (entry.dirty && entry.nextAttempt <= now)
        {
            due.push_back(name);
        }
    }

    for (const std::string &name : due)
    {
        Entry &e = s.entries[name];
        if (!e.dirty || s.steamId == 0)
        {
            continue;
        }

        const std::string content = e.content;
        const uint64_t gen = e.gen;
        const uint64_t steamId = s.steamId;
        const std::string url = FileUrl(s, steamId, name);
        const std::string key = s.key;
        const Transport transport = s.transport;

        lock.unlock();
        const RemoteStore::HttpResponse r = transport("PUT", url, key, &content, RequestTimeoutMs);
        lock.lock();

        if (s.steamId != steamId)
        {
            continue; // пока отправляли, сменился игрок
        }

        if (r.status == 200 || r.status == 201)
        {
            if (r.rev >= 0)
            {
                e.rev = r.rev;
            }
            if (e.gen == gen)
            {
                e.dirty = false;
            }
            e.failures = 0;
        }
        else if (r.status == 409)
        {
            // админ заблокировал файл на сайте: версия сайта главнее, подхватываем её
            e.content = r.body;
            e.rev = r.rev >= 0 ? r.rev : e.rev;
            e.dirty = false;
            e.gen++;
            e.failures = 0;
            Logf(s, "remote: %s is locked by the administrator, using the website version\n", name.c_str());
        }
        else if (r.status >= 400 && r.status < 500)
        {
            // ключ не подошёл, файл слишком большой и т. п.: повторять бессмысленно
            e.dirty = false;
            Logf(s, "remote: upload of %s was rejected (HTTP %d), check GC_REMOTE_KEY on the website\n", name.c_str(), r.status);
        }
        else
        {
            e.failures++;
            e.nextAttempt = Clock::now() + Backoff(e.failures);
            if (e.failures == 1)
            {
                Logf(s, "remote: couldn't upload %s (%s), will retry\n", name.c_str(),
                    r.status ? ("HTTP " + std::to_string(r.status)).c_str() : r.error.c_str());
            }
        }
    }
}

void PollLocked(State &s, std::unique_lock<std::mutex> &lock)
{
    if (s.steamId == 0)
    {
        return;
    }

    struct Target
    {
        std::string name;
        bool retryLoad;
        int64_t rev;
        uint64_t gen;
    };

    std::vector<Target> targets;
    for (const auto &[name, entry] : s.entries)
    {
        if (entry.exists && !entry.dirty)
        {
            targets.push_back({ name, false, entry.rev, entry.gen });
        }
        else if (entry.loadFailed && !entry.exists)
        {
            targets.push_back({ name, true, -1, entry.gen });
        }
    }

    for (const Target &t : targets)
    {
        const uint64_t steamId = s.steamId;
        const std::string url = FileUrl(s, steamId, t.name, t.retryLoad ? -1 : t.rev);
        const std::string key = s.key;
        const Transport transport = s.transport;

        lock.unlock();
        RemoteStore::HttpResponse r = transport("GET", url, key, nullptr, RequestTimeoutMs);
        lock.lock();

        Entry &e = s.entries[t.name];
        if (s.steamId != steamId || e.dirty || e.gen != t.gen)
        {
            continue; // за это время файл поменялся у нас
        }

        if (r.status == 200)
        {
            if (!e.exists || e.content != r.body)
            {
                e.content = std::move(r.body);
                e.gen++;
                Logf(s, "remote: %s was updated from the website\n", t.name.c_str());
            }
            e.exists = true;
            e.missing = false;
            e.loadFailed = false;
            e.rev = r.rev >= 0 ? r.rev : e.rev;
        }
        // 304 — не менялся, 404 — оставляем у себя то, что есть, остальное — попробуем в следующий раз
    }
}

void WorkerMain()
{
    State &s = S();
    std::unique_lock<std::mutex> lock{ s.mutex };

    while (!s.stop)
    {
        UploadLocked(s, lock);
        if (s.stop)
        {
            break;
        }

        Clock::time_point now = Clock::now();
        if (now - s.lastPoll >= s.pollInterval)
        {
            s.lastPoll = now;
            PollLocked(s, lock);
        }

        if (!AnyDirtyLocked(s))
        {
            s.idle.notify_all();
        }

        // следующее пробуждение: ближайшая повторная отправка или проверка правок на сайте
        Clock::time_point next = s.lastPoll + s.pollInterval;
        for (const auto &[name, entry] : s.entries)
        {
            if (entry.dirty && entry.nextAttempt < next)
            {
                next = entry.nextAttempt;
            }
        }
        s.wake.wait_until(lock, next);
    }

    s.idle.notify_all();
}
} // namespace

namespace RemoteStore
{
bool Enabled()
{
    State &s = S();
    std::lock_guard<std::mutex> lock{ s.mutex };
    ConfigureLocked(s);
    return !s.disabled && !s.url.empty();
}

void Disable()
{
    State &s = S();
    std::lock_guard<std::mutex> lock{ s.mutex };
    s.disabled = true;
}

bool IsRemotePath(const char *path)
{
    std::string name;
    return NameFromPath(path, name) && Enabled();
}

void SetSteamId(uint64_t steamId)
{
    State &s = S();
    std::lock_guard<std::mutex> lock{ s.mutex };
    if (s.steamId == steamId)
    {
        return;
    }

    const bool hadPlayer = s.steamId != 0;
    s.steamId = steamId;

    // файлы прежнего игрока нам не подходят: сбрасываем и просим фоновый поток загрузить заново
    for (auto &[name, entry] : s.entries)
    {
        const bool wasLoaded = entry.exists;
        entry.exists = false;
        entry.missing = false;
        entry.dirty = false;
        entry.content.clear();
        entry.rev = 0;
        entry.gen++;
        entry.loadFailed = hadPlayer ? wasLoaded : true;
    }

    if (steamId != 0)
    {
        Logf(s, "remote: files for Steam ID %llu are stored on the website\n", static_cast<unsigned long long>(steamId));
        s.lastPoll = {};
        StartWorkerLocked(s);
        s.wake.notify_all();
    }
}

uint64_t GetSteamId()
{
    State &s = S();
    std::lock_guard<std::mutex> lock{ s.mutex };
    return s.steamId;
}

KeyValueFileResult Read(const char *path, std::string &content)
{
    std::string name;
    if (!NameFromPath(path, name))
    {
        return KeyValueFileResult::ReadError;
    }

    State &s = S();
    std::unique_lock<std::mutex> lock{ s.mutex };
    ConfigureLocked(s);

    if (s.steamId == 0)
    {
        // Steam ID ещё неизвестен: когда он появится, фоновый поток подтянет файл сам
        Entry &pending = s.entries[name];
        if (!pending.exists)
        {
            pending.loadFailed = true;
            pending.lastFail = Clock::now();
        }
        Logf(s, "remote: can't read %s yet, the Steam ID is unknown\n", name.c_str());
        return KeyValueFileResult::ReadError;
    }

    Entry &e = s.entries[name];
    if (e.exists)
    {
        content = e.content;
        return content.empty() ? KeyValueFileResult::Empty : KeyValueFileResult::Success;
    }
    if (e.missing)
    {
        return KeyValueFileResult::NotFound;
    }
    if (e.loadFailed && Clock::now() - e.lastFail < RetryBackoff)
    {
        return KeyValueFileResult::ReadError;
    }

    const uint64_t steamId = s.steamId;
    const std::string url = FileUrl(s, steamId, name);
    const std::string key = s.key;
    const Transport transport = s.transport;
    const uint64_t genBefore = e.gen;

    lock.unlock();
    RemoteStore::HttpResponse r = transport("GET", url, key, nullptr, RequestTimeoutMs);
    lock.lock();

    StartWorkerLocked(s);

    if (s.steamId != steamId)
    {
        return KeyValueFileResult::ReadError;
    }

    if (e.exists || e.gen != genBefore)
    {
        // пока мы ждали ответ, файл уже записали или обновили
        if (e.exists)
        {
            content = e.content;
            return content.empty() ? KeyValueFileResult::Empty : KeyValueFileResult::Success;
        }
    }

    if (r.status == 200)
    {
        e.content = std::move(r.body);
        e.exists = true;
        e.missing = false;
        e.loadFailed = false;
        e.rev = r.rev >= 0 ? r.rev : 0;
        e.gen++;
        content = e.content;
        return content.empty() ? KeyValueFileResult::Empty : KeyValueFileResult::Success;
    }

    if (r.status == 404)
    {
        e.missing = true;
        e.loadFailed = false;
        return KeyValueFileResult::NotFound;
    }

    e.loadFailed = true;
    e.lastFail = Clock::now();
    Logf(s, "remote: couldn't load %s (%s)\n", name.c_str(),
        r.status ? ("HTTP " + std::to_string(r.status)).c_str() : r.error.c_str());
    return KeyValueFileResult::ReadError;
}

bool Write(const char *path, std::string content)
{
    std::string name;
    if (!NameFromPath(path, name))
    {
        return false;
    }

    State &s = S();
    std::lock_guard<std::mutex> lock{ s.mutex };
    ConfigureLocked(s);

    if (s.steamId == 0)
    {
        Logf(s, "remote: can't save %s, the Steam ID is unknown\n", name.c_str());
        return false;
    }

    Entry &e = s.entries[name];
    if (e.exists && !e.dirty && e.content == content)
    {
        return true; // ничего не изменилось
    }

    e.content = std::move(content);
    e.exists = true;
    e.missing = false;
    e.loadFailed = false;
    e.dirty = true;
    e.failures = 0;
    e.nextAttempt = Clock::now();
    e.gen++;

    StartWorkerLocked(s);
    s.wake.notify_all();
    return true;
}

bool Stamp(const char *path, uint64_t &stamp)
{
    std::string name;
    if (!NameFromPath(path, name))
    {
        return false;
    }

    State &s = S();
    std::lock_guard<std::mutex> lock{ s.mutex };
    auto it = s.entries.find(name);
    if (it == s.entries.end() || !it->second.exists)
    {
        return false;
    }

    stamp = it->second.gen;
    return true;
}

void Flush(int timeoutMs)
{
    State &s = S();
    std::unique_lock<std::mutex> lock{ s.mutex };
    if (!s.workerStarted)
    {
        return;
    }

    const Clock::time_point now = Clock::now();
    for (auto &[name, entry] : s.entries)
    {
        if (entry.dirty)
        {
            entry.nextAttempt = now;
        }
    }
    s.wake.notify_all();
    s.idle.wait_for(lock, std::chrono::milliseconds(timeoutMs), [&s] { return !AnyDirtyLocked(s); });
}

void Shutdown()
{
    Flush(3000);

    State &s = S();
    std::thread worker;
    {
        std::lock_guard<std::mutex> lock{ s.mutex };
        s.stop = true;
        s.wake.notify_all();
        worker = std::move(s.worker);
        s.workerStarted = false;
    }

    if (worker.joinable())
    {
        worker.join();
    }
}

void DrainLog(std::vector<std::string> &messages)
{
    State &s = S();
    std::lock_guard<std::mutex> lock{ s.mutex };
    for (std::string &message : s.log)
    {
        messages.push_back(std::move(message));
    }
    s.log.clear();
}

void SetTransportForTests(Transport transport)
{
    State &s = S();
    std::lock_guard<std::mutex> lock{ s.mutex };
    s.transport = std::move(transport);
}

void ResetForTests(const char *url, const char *key)
{
    Shutdown();

    State &s = S();
    std::lock_guard<std::mutex> lock{ s.mutex };
    s.entries.clear();
    s.log.clear();
    s.steamId = 0;
    s.disabled = false;
    s.stop = false;
    s.lastPoll = {};
    s.url = url ? url : "";
    s.key = key ? key : "";
    s.configured = true; // не читать адрес из сборки и окружения
    if (!s.transport)
    {
        s.transport = RemoteStore::HttpRequest;
    }
    s.pollInterval = std::chrono::milliseconds(10000);
}

void SetPollIntervalForTests(int milliseconds)
{
    State &s = S();
    std::lock_guard<std::mutex> lock{ s.mutex };
    s.pollInterval = std::chrono::milliseconds(milliseconds);
    s.wake.notify_all();
}
} // namespace RemoteStore
