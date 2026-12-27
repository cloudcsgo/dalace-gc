#include "stdafx.h"
#include "platform.h"
#include "remote_store.h"
#include "steam_hook.h"

#if defined(_MSC_VER)
#define DLL_EXPORT extern "C" __declspec(dllexport)
#elif defined(__GNUC__)
#define DLL_EXPORT extern "C" __attribute__((visibility("default")))
#else
#error
#endif

DLL_EXPORT void InstallGC(bool dedicated)
{
    // файлы csgo/gc/*.vt хранятся на сайте (см. remote_store.h), поэтому настраиваем это раньше всего остального
    if (dedicated)
    {
        // у выделенного сервера нет игрока: его файлы остаются локальными
        RemoteStore::Disable();
    }
    else if (RemoteStore::Enabled())
    {
        // Steam уже запущен: аккаунт узнаём заранее, чтобы config.vt успел прийти до первого обращения к настройкам
        RemoteStore::SetSteamId(RemoteStore::ActiveSteamId());
    }

    Platform::Initialize();
    SteamHookInstall(dedicated);
}
