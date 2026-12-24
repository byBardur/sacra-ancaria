#include "diag/card_lost.h"
#include "ddrawrhi/context.h"
#include "game/language.h"
#include "instance.h"
#include "log.h"
#include "rhi/pipeline_cache.h"
#include "settings/config.h"
#include "settings/config/ddraw.h"
#include "settings/config/debug.h"

#include <windows.h>
#include <psapi.h>

#include <algorithm>
#include <iterator>
#include <string>
#include <string_view>
#include <thread>

namespace
{
    // In the order of Language::ofFive. What happened; the first time what the game does about it, after that what the player can do.
    constexpr const wchar_t* kStopped[] = {
        L"The graphics card stopped responding and the picture froze. The game has to close: next time you continue from your "
        L"last save.",
        L"La scheda video ha smesso di rispondere e l'immagine si \u00E8 fermata. Il gioco deve chiudersi: la prossima volta si "
        L"riparte dall'ultimo salvataggio.",
        L"Die Grafikkarte antwortet nicht mehr, und das Bild ist stehen geblieben. Das Spiel muss beendet werden; beim "
        L"n\u00E4chsten Mal geht es beim letzten Speicherstand weiter.",
        L"La carte graphique ne r\u00E9pond plus et l'image s'est fig\u00E9e. Le jeu doit se fermer\u00A0; la prochaine fois, "
        L"vous reprendrez \u00E0 votre derni\u00E8re sauvegarde.",
        L"La tarjeta gr\u00E1fica ha dejado de responder y la imagen se ha quedado parada. El juego tiene que cerrarse; la "
        L"pr\u00F3xima vez se contin\u00FAa desde la \u00FAltima partida guardada.",
    };
    constexpr const wchar_t* kCareful[] = {
        L"From the next start on the game uses the card more carefully. If it happens again, this message will offer you "
        L"another way out.",
        L"Dal prossimo avvio il gioco user\u00E0 la scheda con pi\u00F9 prudenza. Se dovesse succedere ancora, questo messaggio "
        L"ti proporr\u00E0 un'altra soluzione.",
        L"Ab dem n\u00E4chsten Start geht das Spiel vorsichtiger mit der Karte um. Falls es noch einmal passiert, bietet diese "
        L"Meldung einen anderen Ausweg an.",
        L"D\u00E8s le prochain d\u00E9marrage, le jeu utilisera la carte avec plus de prudence. Si cela se reproduit, ce "
        L"message vous proposera une autre solution.",
        L"A partir del pr\u00F3ximo inicio el juego usar\u00E1 la tarjeta con m\u00E1s cuidado. Si vuelve a ocurrir, este "
        L"mensaje te ofrecer\u00E1 otra soluci\u00F3n.",
    };
    constexpr const wchar_t* kAgain[] = {
        L"If this keeps happening, the game can use Direct3D 9 from the next start on. It then looks like the original, without "
        L"the new light and the new pictures; \u201CRepair\u201D in the launcher brings them back.\n\nUse Direct3D 9 from the "
        L"next start on?",
        L"Se continua a succedere, dal prossimo avvio il gioco pu\u00F2 usare Direct3D 9. Ha allora l'aspetto dell'originale, "
        L"senza la luce e le immagini nuove; per riaverle basta \u00ABRipara\u00BB nel launcher.\n\nUsare Direct3D 9 dal "
        L"prossimo avvio?",
        L"Passiert das immer wieder, kann das Spiel ab dem n\u00E4chsten Start Direct3D 9 verwenden. Es sieht dann aus wie das "
        L"Original, ohne das neue Licht und die neuen Bilder; \u201EReparieren\u201C im Launcher bringt sie zur\u00FCck.\n\nAb "
        L"dem n\u00E4chsten Start Direct3D 9 verwenden?",
        L"Si cela se reproduit, le jeu peut utiliser Direct3D 9 d\u00E8s le prochain d\u00E9marrage. Il a alors l'aspect de "
        L"l'original, sans la nouvelle lumi\u00E8re ni les nouvelles images\u00A0; \u00AB\u00A0R\u00E9parer\u00A0\u00BB dans le "
        L"launcher les r\u00E9tablit.\n\nUtiliser Direct3D 9 d\u00E8s le prochain d\u00E9marrage\u00A0?",
        L"Si sigue ocurriendo, el juego puede usar Direct3D 9 a partir del pr\u00F3ximo inicio. Se ve entonces como el "
        L"original, sin la luz ni las im\u00E1genes nuevas; \u00ABReparar\u00BB en el launcher las devuelve.\n\n\u00BFUsar "
        L"Direct3D 9 a partir del pr\u00F3ximo inicio?",
    };

    // What other programs put into this one (overlays, recorders): the names alone, their folders can carry the player's.
    std::string guests()
    {
        HMODULE modules[1024] = {};
        DWORD bytes = 0;
        K32EnumProcessModules(GetCurrentProcess(), modules, sizeof(modules), &bytes);
        const auto folder = [](std::wstring path, bool file) {
            path = file ? path.substr(0, path.find_last_of(L'\\') + 1) : path + L"\\";
            CharLowerBuffW(path.data(), static_cast<DWORD>(path.size()));
            return path;
        };
        wchar_t path[MAX_PATH] = {};
        GetWindowsDirectoryW(path, MAX_PATH);
        const std::wstring windows = folder(path, false);
        GetModuleFileNameW(nullptr, path, MAX_PATH);
        const std::wstring game = folder(path, true);
        std::string names;
        for (size_t i = 0; i < std::min<size_t>(bytes / sizeof(HMODULE), std::size(modules)); ++i)
        {
            const std::wstring_view file(path, GetModuleFileNameW(modules[i], path, MAX_PATH));
            const std::wstring at = folder(std::wstring(file), true);
            if (!file.empty() && !at.starts_with(windows) && !at.starts_with(game))
            {
                names += names.empty() ? "" : ", ";
                for (const wchar_t c : file.substr(file.find_last_of(L'\\') + 1))
                {
                    names += c < 0x80 ? static_cast<char>(c) : '?';
                }
            }
        }
        return names.empty() ? "none" : names;
    }

    // The box opens in the middle of the monitor the game is on.
    HMONITOR g_monitor = nullptr;

    LRESULT CALLBACK placeBox(int code, WPARAM window, LPARAM lParam)
    {
        const LRESULT result = CallNextHookEx(nullptr, code, window, lParam);
        RECT box = {};
        MONITORINFO on = {sizeof(on)};
        if (code == HCBT_ACTIVATE && GetWindowRect(reinterpret_cast<HWND>(window), &box) && GetMonitorInfoW(g_monitor, &on))
        {
            g_monitor = nullptr;    // once: then it is where the player pulls it
            SetWindowPos(reinterpret_cast<HWND>(window), nullptr, (on.rcWork.left + on.rcWork.right - (box.right - box.left)) / 2,
                (on.rcWork.top + on.rcWork.bottom - (box.bottom - box.top)) / 2, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        }
        return result;
    }

    // On the game's thread, which stands still meanwhile: nobody hurts a hero whose player sees nothing.
    void end(HWND game)
    {
        LOG("Graphics card lost: the game ends. Other programs' modules in it: {}", guests());
        const bool again = Config::ddraw.careful;
        bool direct3d9 = false;
        if (!Instance::automation())
        {
            g_monitor = MonitorFromWindow(game, MONITOR_DEFAULTTOPRIMARY);
            ClipCursor(nullptr);
            const int language = Language::ofFive(Language::code());
            std::thread box([&direct3d9, again, text = std::wstring(kStopped[language]) + L"\n\n" + (again ? kAgain : kCareful)[language]] {
                const HHOOK hook = SetWindowsHookExW(WH_CBT, &placeBox, nullptr, GetCurrentThreadId());
                direct3d9 = MessageBoxW(nullptr, text.c_str(), L"Sacra Ancaria",
                    (again ? MB_YESNO | MB_DEFBUTTON2 : MB_OK) | MB_ICONWARNING | MB_TOPMOST | MB_SETFOREGROUND) == IDYES;
                UnhookWindowsHookEx(hook);
            });
            HANDLE answered = box.native_handle();
            // What Windows tells the game's window directly still gets through, and its keyboard hook doesn't hold up everybody's keys.
            while (MsgWaitForMultipleObjects(1, &answered, FALSE, INFINITE, QS_SENDMESSAGE) == WAIT_OBJECT_0 + 1)
            {
                MSG message;
                PeekMessageW(&message, nullptr, 0, 0, PM_NOREMOVE | PM_QS_SENDMESSAGE);
            }
            box.join();
        }
        if (direct3d9)
        {
            const bool written = WritePrivateProfileStringW(L"DDraw", L"Backend", L"d3d9", ConfigFile::path().c_str()) != 0;
            LOG("Graphics card lost: Direct3D 9 from the next start on{}", written ? "" : ", but SacredBild.ini could not be written");
        }
        // Not ExitProcess: the driver's own end can wait for the card that is gone.
        TerminateProcess(GetCurrentProcess(), 0);
    }

    // The beginning and the end of a log.
    std::string read(const std::wstring& path)
    {
        const HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (file == INVALID_HANDLE_VALUE)
        {
            return {};
        }
        constexpr DWORD kStart = 64 * 1024, kEnd = 1024 * 1024;
        std::string text(kStart + kEnd, '\0');
        DWORD start = 0, end = 0;
        LARGE_INTEGER size = {}, at = {};
        ReadFile(file, text.data(), kStart, &start, nullptr);
        if (GetFileSizeEx(file, &size) && size.QuadPart > start)
        {
            at.QuadPart = std::max<LONGLONG>(size.QuadPart - kEnd, start);
            if (SetFilePointerEx(file, at, nullptr, FILE_BEGIN))
            {
                ReadFile(file, text.data() + start, kEnd, &end, nullptr);
            }
        }
        CloseHandle(file);
        text.resize(start + end);
        return text;
    }
}

void CardLost::startAfter(const std::wstring& gameDir)
{
    if (!Config::ddraw.nvrhi)
    {
        return;
    }
    DDrawRhi::Context::whenLost(&end);
    // A run that never got to drawing says nothing: Steam starts the exe twice, and the settings window can be closed.
    for (const wchar_t* name : {L"SacredBild.prev.log", L"SacredBild.prev2.log"})
    {
        const std::string log = read(Instance::logPath(gameDir, name));
        if (log.find("Direct3D 12: removed reason") != std::string::npos)
        {
            LOG("The run before lost the graphics card: from now on it is used carefully; what it does is noted this time (as with [Debug] RhiDred), and its pipelines are made anew");
            Config::debug.rhiDred = true;
            if (!Config::ddraw.careful)
            {
                Config::ddraw.careful = true;
                WritePrivateProfileStringW(L"DDraw", L"Careful", L"1", ConfigFile::path().c_str());
            }
            Rhi::PipelineCache::forget();
            return;
        }
        if (log.find("RHI: Direct3D 12 on ") != std::string::npos)
        {
            return;
        }
    }
}
