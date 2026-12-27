#include "stdafx.h"
#include "keyvalue.h"
#include "remote_store.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <mutex>
#include <thread>

#define CHECK(condition)                                                           \
    do                                                                             \
    {                                                                              \
        if (!(condition))                                                          \
        {                                                                          \
            fprintf(stderr, "  check failed: %s (line %d)\n", #condition, __LINE__); \
            return false;                                                          \
        }                                                                          \
    } while (false)

namespace
{

constexpr uint64_t TestSteamId = 76561198000000001ull;

// подставной сайт: отвечает так же, как functions/api/gc-file.js
struct FakeSite
{
    struct File
    {
        std::string content;
        int64_t rev = 1;
        bool locked = false;
    };

    std::mutex mutex;
    std::map<std::string, File> files; // имя -> файл
    int gets = 0; // полные запросы файла (без have_rev)
    int puts = 0;
    bool down = false;

    static std::string Param(const std::string &url, const std::string &name)
    {
        const std::string key = name + "=";
        size_t begin = url.find(key);
        if (begin == std::string::npos)
        {
            return {};
        }
        begin += key.size();
        return url.substr(begin, url.find('&', begin) - begin);
    }

    RemoteStore::HttpResponse Handle(const std::string &method, const std::string &url, const std::string &key,
        const std::string *body)
    {
        std::lock_guard<std::mutex> lock{ mutex };
        RemoteStore::HttpResponse r;

        if (down)
        {
            r.error = "connection refused";
            return r;
        }
        if (key != "secret")
        {
            r.status = 403;
            return r;
        }

        const std::string name = Param(url, "name");
        auto it = files.find(name);

        if (method == "GET")
        {
            if (Param(url, "have_rev").empty())
            {
                gets++;
            }
            if (it == files.end())
            {
                r.status = 404;
                return r;
            }
            const std::string have = Param(url, "have_rev");
            r.rev = it->second.rev;
            if (!have.empty() && std::stoll(have) == it->second.rev)
            {
                r.status = 304;
                return r;
            }
            r.status = 200;
            r.body = it->second.content;
            return r;
        }

        puts++;
        if (it == files.end())
        {
            files[name] = File{ *body, 1, false };
            r.status = 201;
            r.rev = 1;
            return r;
        }
        if (it->second.locked)
        {
            r.status = 409;
            r.body = it->second.content;
            r.rev = it->second.rev;
            return r;
        }
        if (it->second.content != *body)
        {
            it->second.content = *body;
            it->second.rev++;
        }
        r.status = 200;
        r.rev = it->second.rev;
        return r;
    }

    // изменение «админом на сайте»
    void AdminEdit(const std::string &name, const std::string &content, bool lock)
    {
        std::lock_guard<std::mutex> guard{ mutex };
        File &f = files[name];
        f.content = content;
        f.rev++;
        f.locked = lock;
    }

    std::string Content(const std::string &name)
    {
        std::lock_guard<std::mutex> guard{ mutex };
        auto it = files.find(name);
        return it == files.end() ? std::string{} : it->second.content;
    }
};

FakeSite *s_site = nullptr;

// фоновый поток хранилища обращается к подставному сайту: перед его уничтожением поток надо остановить
struct Guard
{
    ~Guard()
    {
        RemoteStore::Shutdown();
        s_site = nullptr;
    }
};

void Begin(FakeSite &site, uint64_t steamId = TestSteamId, int pollMs = 10000)
{
    s_site = &site;
    RemoteStore::ResetForTests("https://example.invalid", "secret");
    RemoteStore::SetTransportForTests([](const char *method, const std::string &url, const std::string &key,
                                          const std::string *body, int) {
        return s_site->Handle(method, url, key, body);
    });
    RemoteStore::SetPollIntervalForTests(pollMs);
    RemoteStore::SetSteamId(steamId);
}

template <typename Predicate>
bool WaitFor(Predicate predicate, int timeoutMs = 3000)
{
    const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
    while (std::chrono::steady_clock::now() < end)
    {
        if (predicate())
        {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return predicate();
}

bool LocalFileExists(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (f)
    {
        fclose(f);
        return true;
    }
    return false;
}

bool OnlyGcVtPathsAreRemote()
{
    FakeSite site;
    Guard guard;
    Begin(site);
    return RemoteStore::IsRemotePath("csgo/gc/inventory.vt")
        && RemoteStore::IsRemotePath("csgo/gc/match_history.vt")
        && !RemoteStore::IsRemotePath("csgo/gc/inventory.txt")
        && !RemoteStore::IsRemotePath("csgo/gc/sub/inventory.vt")
        && !RemoteStore::IsRemotePath("csgo/gc/../x.vt")
        && !RemoteStore::IsRemotePath("csgo/other/inventory.vt")
        && !RemoteStore::IsRemotePath("keyvalue_test_output.txt");
}

bool DisabledWithoutUrlOrOnDedicatedServer()
{
    FakeSite site;
    Guard guard;
    RemoteStore::ResetForTests("", "");
    if (RemoteStore::Enabled() || RemoteStore::IsRemotePath("csgo/gc/inventory.vt"))
    {
        return false;
    }

    Begin(site);
    RemoteStore::Disable();
    return !RemoteStore::Enabled() && !RemoteStore::IsRemotePath("csgo/gc/inventory.vt");
}

bool ReadsFromSiteAndCaches()
{
    FakeSite site;
    Guard guard;
    site.files["config.vt"] = { "\"level\"\t\t\"7\"\n", 3, false };
    Begin(site);

    KeyValue config{ "config" };
    CHECK(config.ParseFromFileDetailed("csgo/gc/config.vt") == KeyValueFileResult::Success);
    CHECK(config.GetNumber<int>("level") == 7);

    KeyValue again{ "config" };
    again.ParseFromFile("csgo/gc/config.vt");

    uint64_t stamp = 0;
    CHECK(site.gets == 1); // второй раз взято из памяти
    CHECK(RemoteStore::Stamp("csgo/gc/config.vt", stamp));
    CHECK(!LocalFileExists("csgo/gc/config.vt"));
    return true;
}

bool MissingFileIsNotFoundAndNotAskedAgain()
{
    FakeSite site;
    Guard guard;
    Begin(site);

    KeyValue key{ "inventory" };
    const bool notFound = key.ParseFromFileDetailed("csgo/gc/inventory.vt") == KeyValueFileResult::NotFound
        && key.ParseFromFileDetailed("csgo/gc/inventory.vt") == KeyValueFileResult::NotFound;
    uint64_t stamp = 0;
    return notFound && site.gets == 1 && !RemoteStore::Stamp("csgo/gc/inventory.vt", stamp);
}

bool WritesGoToSiteNotToDisk()
{
    FakeSite site;
    Guard guard;
    Begin(site);

    KeyValue inventory{ "inventory" };
    inventory.AddNumber("version", 5);
    inventory.AddString("name", "test");
    CHECK(inventory.WriteToFile("csgo/gc/inventory.vt"));

    RemoteStore::Flush(3000);
    const std::string expected = "\"version\"\t\t\"5\"\n\"name\"\t\t\"test\"\n";
    if (site.Content("inventory.vt") != expected)
    {
        fprintf(stderr, "expected:\n%s\ngot:\n%s\n", expected.c_str(), site.Content("inventory.vt").c_str());
        return false;
    }

    // обратно через разбор: то, что записали, читается
    KeyValue back{ "inventory" };
    CHECK(back.ParseFromFile("csgo/gc/inventory.vt"));
    CHECK(back.GetNumber<int>("version") == 5);
    CHECK(!LocalFileExists("csgo/gc/inventory.vt"));
    return true;
}

bool SeveralWritesBecomeLatestContent()
{
    FakeSite site;
    Guard guard;
    Begin(site);

    for (int i = 1; i <= 20; i++)
    {
        SaveFile("csgo/gc/career.vt", "stat kills " + std::to_string(i) + "\n");
    }
    RemoteStore::Flush(3000);

    return site.Content("career.vt") == "stat kills 20\n"
        && LoadFile("csgo/gc/career.vt") == "stat kills 20\n";
}

bool AdminEditsReachTheGameAndOwnWritesDoNot()
{
    FakeSite site;
    Guard guard;
    site.files["config.vt"] = { "\"a\" \"1\"\n", 1, false };
    Begin(site, TestSteamId, 40);

    std::string content;
    if (RemoteStore::Read("csgo/gc/config.vt", content) != KeyValueFileResult::Success)
    {
        return false;
    }
    uint64_t before = 0;
    RemoteStore::Stamp("csgo/gc/config.vt", before);

    // наша запись не должна выглядеть как правка админа: после неё штамп запоминается, и дальше он не меняется
    SaveFile("csgo/gc/config.vt", "\"a\" \"2\"\n");
    RemoteStore::Flush(3000);
    uint64_t afterOwnWrite = 0;
    RemoteStore::Stamp("csgo/gc/config.vt", afterOwnWrite);
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    uint64_t stillSame = 0;
    RemoteStore::Stamp("csgo/gc/config.vt", stillSame);
    if (afterOwnWrite == before || stillSame != afterOwnWrite)
    {
        return false;
    }

    // а вот правка админа на сайте подхватывается без перезапуска игры
    site.AdminEdit("config.vt", "\"a\" \"admin\"\n", false);
    const bool applied = WaitFor([&] {
        uint64_t stamp = 0;
        return RemoteStore::Stamp("csgo/gc/config.vt", stamp) && stamp != afterOwnWrite;
    });

    std::string now;
    return applied
        && RemoteStore::Read("csgo/gc/config.vt", now) == KeyValueFileResult::Success
        && now == "\"a\" \"admin\"\n";
}

bool LockedFileKeepsTheWebsiteVersion()
{
    FakeSite site;
    Guard guard;
    site.files["inventory.vt"] = { "\"items\" \"admin\"\n", 4, true };
    Begin(site);

    std::string content;
    RemoteStore::Read("csgo/gc/inventory.vt", content);
    uint64_t before = 0;
    RemoteStore::Stamp("csgo/gc/inventory.vt", before);

    SaveFile("csgo/gc/inventory.vt", "\"items\" \"game\"\n");
    RemoteStore::Flush(3000);

    uint64_t after = 0;
    std::string now;
    const bool replaced = WaitFor([&] {
        return RemoteStore::Stamp("csgo/gc/inventory.vt", after) && after != before;
    });
    return replaced
        && RemoteStore::Read("csgo/gc/inventory.vt", now) == KeyValueFileResult::Success
        && now == "\"items\" \"admin\"\n"
        && site.Content("inventory.vt") == "\"items\" \"admin\"\n";
}

bool OfflineStartLoadsLaterAndNeverOverwritesWithDefaults()
{
    FakeSite site;
    Guard guard;
    site.files["inventory.vt"] = { "\"items\" \"real\"\n", 9, false };
    site.down = true;
    Begin(site, TestSteamId, 40);

    KeyValue inventory{ "inventory" };
    // нет сети: это ошибка чтения (не «файла нет»), поэтому код инвентаря не станет затирать файл
    if (inventory.ParseFromFileDetailed("csgo/gc/inventory.vt") != KeyValueFileResult::ReadError)
    {
        return false;
    }
    uint64_t stamp = 0;
    if (RemoteStore::Stamp("csgo/gc/inventory.vt", stamp))
    {
        return false;
    }

    site.down = false;
    return WaitFor([&] { return RemoteStore::Stamp("csgo/gc/inventory.vt", stamp); })
        && LoadFile("csgo/gc/inventory.vt") == "\"items\" \"real\"\n"
        && site.puts == 0;
}

bool UploadIsRetriedWhenSiteIsDown()
{
    FakeSite site;
    Guard guard;
    Begin(site);
    site.down = true;

    SaveFile("csgo/gc/match_history.vt", "\"history\"\n{\n}\n");
    std::this_thread::sleep_for(std::chrono::milliseconds(150));
    if (!site.Content("match_history.vt").empty())
    {
        return false;
    }

    site.down = false;
    RemoteStore::Flush(6000); // повтор идёт с задержкой, Flush торопит его
    return WaitFor([&] { return site.Content("match_history.vt") == "\"history\"\n{\n}\n"; }, 6000);
}

bool WithoutSteamIdNothingIsReadOrWritten()
{
    FakeSite site;
    Guard guard;
    Begin(site, 0);

    std::string content;
    return RemoteStore::Read("csgo/gc/config.vt", content) == KeyValueFileResult::ReadError
        && !SaveFile("csgo/gc/config.vt", "x")
        && site.gets == 0 && site.puts == 0;
}

bool WrongKeyIsReportedAndDoesNotLoop()
{
    FakeSite site;
    Guard guard;
    Begin(site);
    RemoteStore::ResetForTests("https://example.invalid", "wrong");
    RemoteStore::SetTransportForTests([](const char *method, const std::string &url, const std::string &key,
                                          const std::string *body, int) {
        return s_site->Handle(method, url, key, body);
    });
    RemoteStore::SetSteamId(TestSteamId);

    SaveFile("csgo/gc/config.vt", "x");
    RemoteStore::Flush(2000);

    std::vector<std::string> messages;
    const bool logged = WaitFor([&] {
        RemoteStore::DrainLog(messages);
        for (const std::string &message : messages)
        {
            if (message.find("rejected") != std::string::npos)
            {
                return true;
            }
        }
        return false;
    });
    return logged && site.puts == 0;
}

bool LocalFilesStillWorkForOtherPaths()
{
    FakeSite site;
    Guard guard;
    Begin(site);

    constexpr const char *path = "remote_store_test_local.txt";
    KeyValue out{ "x" };
    out.AddNumber("n", 3);
    if (!out.WriteToFile(path))
    {
        return false;
    }

    KeyValue in{ "x" };
    uint64_t stamp = 0;
    const bool ok = in.ParseFromFile(path) && in.GetNumber<int>("n") == 3 && FileStamp(path, stamp)
        && site.puts == 0 && site.gets == 0;
    remove(path);
    return ok;
}

} // namespace

#define RUN(test)                                                  \
    if (!test())                                                   \
    {                                                              \
        fprintf(stderr, "remote_store_tests: %s failed\n", #test); \
        success = false;                                           \
    }

int main()
{
    bool success = true;

    RUN(OnlyGcVtPathsAreRemote);
    RUN(DisabledWithoutUrlOrOnDedicatedServer);
    RUN(ReadsFromSiteAndCaches);
    RUN(MissingFileIsNotFoundAndNotAskedAgain);
    RUN(WritesGoToSiteNotToDisk);
    RUN(SeveralWritesBecomeLatestContent);
    RUN(AdminEditsReachTheGameAndOwnWritesDoNot);
    RUN(LockedFileKeepsTheWebsiteVersion);
    RUN(OfflineStartLoadsLaterAndNeverOverwritesWithDefaults);
    RUN(UploadIsRetriedWhenSiteIsDown);
    RUN(WithoutSteamIdNothingIsReadOrWritten);
    RUN(WrongKeyIsReportedAndDoesNotLoop);
    RUN(LocalFilesStillWorkForOtherPaths);

    RemoteStore::Shutdown();
    return success ? 0 : 1;
}
