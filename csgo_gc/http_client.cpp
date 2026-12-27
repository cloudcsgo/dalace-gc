#include "stdafx.h"
#include "remote_store.h"

#if defined(_WIN32)

#include <windows.h>
#include <winhttp.h>

#if defined(_MSC_VER)
#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "advapi32.lib")
#endif

#ifndef WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2
#define WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2 0x00000800
#endif

namespace
{
std::wstring Widen(const std::string &text)
{
    if (text.empty())
    {
        return {};
    }

    int size = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring wide(static_cast<size_t>(size), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide.data(), size);
    return wide;
}

class WinHttpHandle
{
public:
    WinHttpHandle() = default;
    explicit WinHttpHandle(HINTERNET handle) : m_handle{ handle } {}
    WinHttpHandle(const WinHttpHandle &) = delete;
    WinHttpHandle &operator=(const WinHttpHandle &) = delete;
    ~WinHttpHandle()
    {
        if (m_handle)
        {
            WinHttpCloseHandle(m_handle);
        }
    }

    explicit operator bool() const { return m_handle != nullptr; }
    HINTERNET get() const { return m_handle; }

private:
    HINTERNET m_handle{};
};
} // namespace

namespace RemoteStore
{
HttpResponse HttpRequest(const char *method, const std::string &url, const std::string &key,
    const std::string *body, int timeoutMs)
{
    HttpResponse response;

    const std::wstring wideUrl = Widen(url);

    wchar_t host[256]{};
    wchar_t path[2048]{};
    wchar_t extra[2048]{};
    URL_COMPONENTS components{};
    components.dwStructSize = sizeof(components);
    components.lpszHostName = host;
    components.dwHostNameLength = static_cast<DWORD>(std::size(host));
    components.lpszUrlPath = path;
    components.dwUrlPathLength = static_cast<DWORD>(std::size(path));
    components.lpszExtraInfo = extra;
    components.dwExtraInfoLength = static_cast<DWORD>(std::size(extra));

    if (!WinHttpCrackUrl(wideUrl.c_str(), static_cast<DWORD>(wideUrl.size()), 0, &components))
    {
        response.error = "bad URL";
        return response;
    }

    WinHttpHandle session{ WinHttpOpen(L"csgo_gc", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
        WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0) };
    if (!session)
    {
        response.error = "WinHttpOpen failed";
        return response;
    }

    // Cloudflare требует TLS 1.2; на старых Windows он по умолчанию выключен
    DWORD protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
    WinHttpSetOption(session.get(), WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof(protocols));
    WinHttpSetTimeouts(session.get(), timeoutMs, timeoutMs, timeoutMs, timeoutMs);

    WinHttpHandle connection{ WinHttpConnect(session.get(), host, components.nPort, 0) };
    if (!connection)
    {
        response.error = "WinHttpConnect failed";
        return response;
    }

    const std::wstring objectName = std::wstring{ path } + extra;
    const DWORD flags = components.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0;
    WinHttpHandle request{ WinHttpOpenRequest(connection.get(), Widen(method).c_str(), objectName.c_str(),
        nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags) };
    if (!request)
    {
        response.error = "WinHttpOpenRequest failed";
        return response;
    }

    const std::wstring headers = L"X-GC-Key: " + Widen(key) + L"\r\nContent-Type: text/plain; charset=utf-8\r\n";
    const DWORD bodySize = body ? static_cast<DWORD>(body->size()) : 0;

    if (!WinHttpSendRequest(request.get(), headers.c_str(), static_cast<DWORD>(headers.size()),
            body ? const_cast<char *>(body->data()) : WINHTTP_NO_REQUEST_DATA, bodySize, bodySize, 0)
        || !WinHttpReceiveResponse(request.get(), nullptr))
    {
        response.error = "request failed (error " + std::to_string(GetLastError()) + ")";
        return response;
    }

    DWORD status = 0;
    DWORD statusSize = sizeof(status);
    WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
        WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize, WINHTTP_NO_HEADER_INDEX);
    response.status = static_cast<int>(status);

    wchar_t rev[32]{};
    DWORD revSize = sizeof(rev) - sizeof(wchar_t);
    if (WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_CUSTOM, L"X-Rev", rev, &revSize, WINHTTP_NO_HEADER_INDEX))
    {
        response.rev = _wtoi64(rev);
    }

    for (;;)
    {
        DWORD available = 0;
        if (!WinHttpQueryDataAvailable(request.get(), &available) || available == 0)
        {
            break;
        }

        const size_t offset = response.body.size();
        response.body.resize(offset + available);
        DWORD read = 0;
        if (!WinHttpReadData(request.get(), response.body.data() + offset, available, &read))
        {
            response.body.resize(offset);
            response.status = 0;
            response.error = "read failed";
            break;
        }
        response.body.resize(offset + read);
    }

    return response;
}

uint64_t ActiveSteamId()
{
    // Steam записывает сюда номер аккаунта (32 бита) того, кто сейчас вошёл
    DWORD accountId = 0;
    DWORD size = sizeof(accountId);
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Valve\\Steam\\ActiveProcess", L"ActiveUser",
            RRF_RT_REG_DWORD, nullptr, &accountId, &size) != ERROR_SUCCESS
        || accountId == 0)
    {
        return 0;
    }

    return 76561197960265728ull + accountId;
}
} // namespace RemoteStore

#else

namespace RemoteStore
{
// Хранение файлов на сайте сейчас поддерживается только на Windows (WinHTTP).
// На других системах сборка работает с локальными файлами, адрес сайта не задаётся.
HttpResponse HttpRequest(const char *, const std::string &, const std::string &, const std::string *, int)
{
    HttpResponse response;
    response.error = "HTTP client is not implemented on this platform";
    return response;
}

uint64_t ActiveSteamId()
{
    return 0;
}
} // namespace RemoteStore

#endif
