#pragma once

#include "keyvalue.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

// Файлы csgo/gc/*.vt (config.vt, inventory.vt, ban.vt, ...) хранятся не на диске, а на сайте.
// Сайт отдаёт и принимает их по steam64 игрока (см. functions/api/gc-file.js на стороне сайта).
//
// Сборка с адресом сайта и ключом:
//   cmake ... -DGC_REMOTE_URL=https://ваш-сайт -DGC_REMOTE_KEY=ключ
// (тот же ключ задаётся на сайте в переменной GC_API_KEY). Если адрес не задан, всё работает как раньше, с локальными файлами.
//
// Чтение синхронное (с кэшем в памяти), запись и проверка правок админа идут в фоновом потоке,
// поэтому игра не подвисает на сети.
namespace RemoteStore
{
struct HttpResponse
{
    int status = 0; // 0 — до сервера достучаться не удалось
    std::string body;
    int64_t rev = -1; // заголовок X-Rev
    std::string error;
};

using Transport = std::function<HttpResponse(const char *method, const std::string &url,
    const std::string &key, const std::string *body, int timeoutMs)>;

// настоящий HTTP-клиент (WinHTTP), см. http_client.cpp
HttpResponse HttpRequest(const char *method, const std::string &url, const std::string &key,
    const std::string *body, int timeoutMs);

// steam64 аккаунта, под которым сейчас запущен Steam (0, если узнать не удалось)
uint64_t ActiveSteamId();

// включено ли хранение на сайте (задан адрес сайта)
bool Enabled();

// выключить (выделенный сервер: у него нет игрока и файлы остаются локальными)
void Disable();

// относится ли путь к файлу, который живёт на сайте (csgo/gc/<имя>.vt)
bool IsRemotePath(const char *path);

void SetSteamId(uint64_t steamId);
uint64_t GetSteamId();

KeyValueFileResult Read(const char *path, std::string &content);
bool Write(const char *path, std::string content);

// число, которое меняется при любом изменении файла (нашей записью или правкой на сайте)
bool Stamp(const char *path, uint64_t &stamp);

// дождаться отправки всех несохранённых записей
void Flush(int timeoutMs);

// отправить записи и остановить фоновый поток
void Shutdown();

// сообщения для консоли игры (из фонового потока печатать нельзя)
void DrainLog(std::vector<std::string> &messages);

// для тестов
void SetTransportForTests(Transport transport);
void ResetForTests(const char *url, const char *key);
void SetPollIntervalForTests(int milliseconds);
} // namespace RemoteStore
