#include "Common.hpp"
#include "Memory.hpp"
#include "Numa.hpp"
#include "PositionHash.hpp"
#include "Endgame.hpp"
#include "SearchUtils.hpp"
#include "ThreatInputs.hpp"

#include <cstdarg>
#include <cstdio>
#include <mutex>
#include <stdio.h>
#include <string>

#ifdef USE_SSE
    #include <immintrin.h>
#endif

#if defined(PLATFORM_WINDOWS)
    #define WIN32_LEAN_AND_MEAN
    #ifndef NOMINMAX
    #define NOMINMAX
    #endif // NOMINMAX
    #include <Windows.h>
#endif

#ifndef CONFIGURATION_FINAL
NO_INLINE bool AssertionFailed(const char* expression, const char* file, int line)
{
    fprintf(stderr, "Assertion failed: %s (%s:%d)\n", expression, file, line);
#if defined(PLATFORM_WINDOWS)
    return IsDebuggerPresent() != FALSE;
#else
    return true;
#endif // PLATFORM_WINDOWS
}
#endif // CONFIGURATION_FINAL

void InitEngine()
{
    // force rounding denormals to zero
#ifdef USE_SSE
    _MM_SET_DENORMALS_ZERO_MODE(_MM_DENORMALS_ZERO_ON);
    _MM_SET_FLUSH_ZERO_MODE(_MM_FLUSH_ZERO_ON);
#endif // USE_SSE

    numa::Init();
    EnableLargePagesSupport();
    Square::Init();
    InitBitboards();
    InitThreatInputs();
    InitZobristHash();
    InitEndgame();
    SearchUtils::Init();
}

namespace {
std::mutex g_caissaOutMutex;
CaissaOutputCallback g_caissaOutCb = nullptr;
void* g_caissaOutUserData = nullptr;
std::string g_caissaLineBuf;
}

void CaissaSetOutputCallback(CaissaOutputCallback cb, void* userData)
{
    std::lock_guard<std::mutex> lock(g_caissaOutMutex);
    g_caissaOutCb = cb;
    g_caissaOutUserData = userData;
    if (!cb)
        g_caissaLineBuf.clear();
}

int CaissaPrintf(const char* fmt, ...)
{
    va_list args;
    va_start(args, fmt);

    std::lock_guard<std::mutex> lock(g_caissaOutMutex);
    if (!g_caissaOutCb)
    {
        const int r = vprintf(fmt, args);
        va_end(args);
        return r;
    }

    char stackBuf[4096];
    va_list argsCopy;
    va_copy(argsCopy, args);
    const int needed = vsnprintf(stackBuf, sizeof(stackBuf), fmt, args);
    va_end(args);

    if (needed >= 0)
    {
        if (static_cast<size_t>(needed) < sizeof(stackBuf))
        {
            g_caissaLineBuf.append(stackBuf, static_cast<size_t>(needed));
        }
        else
        {
            std::string bigBuf(static_cast<size_t>(needed) + 1, '\0');
            vsnprintf(bigBuf.data(), bigBuf.size(), fmt, argsCopy);
            g_caissaLineBuf.append(bigBuf.data(), static_cast<size_t>(needed));
        }
    }
    va_end(argsCopy);

    size_t pos;
    while ((pos = g_caissaLineBuf.find('\n')) != std::string::npos)
    {
        std::string line = g_caissaLineBuf.substr(0, pos);
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        g_caissaLineBuf.erase(0, pos + 1);
        g_caissaOutCb(line.c_str(), g_caissaOutUserData);
    }

    return needed;
}

void CaissaFlushStdout()
{
    std::lock_guard<std::mutex> lock(g_caissaOutMutex);
    if (!g_caissaOutCb)
    {
        fflush(stdout);
        return;
    }

    if (!g_caissaLineBuf.empty())
    {
        std::string line = std::move(g_caissaLineBuf);
        g_caissaLineBuf.clear();
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        g_caissaOutCb(line.c_str(), g_caissaOutUserData);
    }
}

FILE* CaissaFopen(const char* path, const char* mode)
{
#if defined(PLATFORM_WINDOWS)
    if (!path || !mode) return nullptr;
    int pathLen = MultiByteToWideChar(CP_UTF8, 0, path, -1, nullptr, 0);
    int modeLen = MultiByteToWideChar(CP_UTF8, 0, mode, -1, nullptr, 0);
    if (pathLen <= 0 || modeLen <= 0) return nullptr;
    std::wstring wpath(static_cast<size_t>(pathLen), L'\0');
    std::wstring wmode(static_cast<size_t>(modeLen), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, path, -1, wpath.data(), pathLen);
    MultiByteToWideChar(CP_UTF8, 0, mode, -1, wmode.data(), modeLen);
    return _wfopen(wpath.c_str(), wmode.c_str());
#else
    return fopen(path, mode);
#endif
}
