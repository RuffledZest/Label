#include "crash/CrashNote.h"

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <dbghelp.h>
 #include <csignal>
 #include <cstdarg>
 #include <cstdio>
 #include <cstdlib>
 #pragma comment (lib, "dbghelp.lib")
#endif

#include <atomic>

namespace label::crashnote
{

juce::File folder (const juce::String& appFolder)
{
    if (const auto own = juce::SystemStats::getEnvironmentVariable ("LABEL_CRASH_FOLDER", {}); juce::File::isAbsolutePath (own))
        return juce::File (own);

   #if JUCE_WINDOWS
    auto base = juce::File::getSpecialLocation (juce::File::windowsLocalAppData);
   #else
    auto base = juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory);
    #if JUCE_MAC
     base = base.getChildFile ("Application Support"); // ~/Library on macOS (AppFolders.h)
    #endif
   #endif
    return base.getChildFile (appFolder).getChildFile ("Crashes");
}

#if JUCE_WINDOWS && (defined (_M_X64) || defined (_M_ARM64))

namespace
{
    // All fixed at install(): a crash allocates nothing until the first version of the note is safe.
    wchar_t dataPath[1024], crashesPath[1024], filePrefix[64];
    char programName[128];
    std::atomic<DWORD> writer { 0 };            // the thread writing a note

    constexpr int maxFrames = 48;
    void* frames[maxFrames];
    int numFrames = 0;
    char text[32768];
    int length = 0;

    void add (const char* format, ...)
    {
        va_list args;
        va_start (args, format);
        const auto n = std::vsnprintf (text + length, sizeof (text) - (size_t) length, format, args);
        va_end (args);

        if (n > 0)
            length = juce::jmin (length + n, (int) sizeof (text) - 1);
    }

    /** The steps from `context` outwards, read from the programs' own unwind tables. */
    void walk (CONTEXT context)
    {
        numFrames = 0;

        while (numFrames < maxFrames)
        {
           #if defined (_M_X64)
            auto& at = context.Rip;
            auto& stack = context.Rsp;
           #else
            auto& at = context.Pc;
            auto& stack = context.Sp;
           #endif

            // A call to nowhere (an empty function pointer) has no tables: the caller is on the stack.
            const auto inCode = [] (DWORD64 address)
            {
                HMODULE module = nullptr;
                return GetModuleHandleExW (GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                           (LPCWSTR) address, &module) != 0;
            };

            if (at == 0 && numFrames > 0)
                break;

            frames[numFrames++] = (void*) at;

            DWORD64 base = 0;
            const auto before = stack;

            if (auto* function = RtlLookupFunctionEntry (at, &base, nullptr))
            {
                void* handlerData = nullptr;
                DWORD64 frame = 0;
                RtlVirtualUnwind (UNW_FLAG_NHANDLER, base, at, function, &context, &handlerData, &frame, nullptr);
            }
            else
            {
               #if defined (_M_X64)
                // A function that calls nothing, or a call to nowhere: its caller is on top of the stack.
                if (IsBadReadPtr ((const void*) stack, sizeof (DWORD64)))
                    break;

                at = *(const DWORD64*) stack;
                stack += sizeof (DWORD64);
               #else
                if (at == context.Lr)
                    break;

                at = context.Lr;
               #endif

                if (! inCode (at))
                    break;
            }

            if (stack < before)
                break;
        }
    }

    /** Its file name and how far into it: what crash-lookup.mjs needs. */
    void addPlace (void* address)
    {
        HMODULE module = nullptr;
        wchar_t path[1024];

        if (GetModuleHandleExW (GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                (LPCWSTR) address, &module)
            && GetModuleFileNameW (module, path, 1024) > 0)
        {
            const auto* slash = std::wcsrchr (path, L'\\');
            char name[260] = {};
            WideCharToMultiByte (CP_UTF8, 0, slash != nullptr ? slash + 1 : path, -1, name, sizeof (name) - 1, nullptr, nullptr);
            add ("%s + 0x%llx", name, (unsigned long long) ((const char*) address - (const char*) module));
        }
        else
        {
            add ("no program at 0x%llx", (unsigned long long) address);
        }
    }

    const char* nameOf (DWORD code)
    {
        switch (code)
        {
            case EXCEPTION_ACCESS_VIOLATION:        return "access violation";
            case EXCEPTION_STACK_OVERFLOW:          return "stack overflow";
            case EXCEPTION_ILLEGAL_INSTRUCTION:     return "illegal instruction";
            case EXCEPTION_INT_DIVIDE_BY_ZERO:      return "divided by zero";
            case EXCEPTION_IN_PAGE_ERROR:           return "couldn't read a page from disk";
            case EXCEPTION_BREAKPOINT:              return "breakpoint";
            case 0xC0000374:                        return "heap corruption";
            case 0xE06D7363:                        return "an unhandled C++ exception";
            default:                                return "exception";
        }
    }

    /** When this program was linked: which build's .map file belongs to the note. */
    unsigned long buildStamp()
    {
        const auto* base = (const char*) GetModuleHandleW (nullptr);
        const auto* header = (const IMAGE_NT_HEADERS*) (base + ((const IMAGE_DOS_HEADER*) base)->e_lfanew);
        return header->FileHeader.TimeDateStamp;
    }

    void compose (const char* reason, const EXCEPTION_RECORD* record, bool withNames)
    {
        length = 0;
        add ("%s %s (build %08lx) crashed.\r\n\r\nReason: ", programName, LABEL_CRASH_VERSION, buildStamp());

        if (record != nullptr)
        {
            add ("%s (0x%08lx)", nameOf (record->ExceptionCode), record->ExceptionCode);

            if (record->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && record->NumberParameters >= 2)
                add (", %s 0x%llx", record->ExceptionInformation[0] == 0 ? "reading" : record->ExceptionInformation[0] == 1 ? "writing" : "running",
                     (unsigned long long) record->ExceptionInformation[1]);
        }
        else
        {
            add ("%s", reason);
        }

        add ("\r\n");

        alignas (SYMBOL_INFO) char space[sizeof (SYMBOL_INFO) + 256];

        for (int i = 0; i < numFrames; ++i)
        {
            add ("%d: ", i);
            addPlace (frames[i]);

            if (withNames)
            {
                auto& symbol = *(SYMBOL_INFO*) space;
                std::memset (space, 0, sizeof (space));
                symbol.SizeOfStruct = sizeof (SYMBOL_INFO);
                symbol.MaxNameLen = 255;
                DWORD64 past = 0;

                // Without its symbols a program knows only what it exports: a name megabytes
                // away from the place would mislead.
                if (SymFromAddr (GetCurrentProcess(), (DWORD64) frames[i], &past, &symbol) && past < 0x4000)
                    add (" (%s)", symbol.Name);
            }

            add ("\r\n");
        }
    }

    void save (const wchar_t* path)
    {
        const auto file = CreateFileW (path, GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);

        if (file == INVALID_HANDLE_VALUE)
            return;

        DWORD written = 0;
        WriteFile (file, text, (DWORD) length, &written, nullptr);
        CloseHandle (file);
    }

    void note (const char* reason, const EXCEPTION_RECORD* record, const CONTEXT& context)
    {
        DWORD nobody = 0;

        if (! writer.compare_exchange_strong (nobody, GetCurrentThreadId()))
        {
            // Another thread crashed first: let its note finish (the program ends when we return).
            // This one again: writing the note itself crashed; what is on disk stays.
            if (nobody != GetCurrentThreadId())
                Sleep (5000);

            return;
        }

        SYSTEMTIME now;
        GetLocalTime (&now);
        wchar_t path[1200];
        swprintf_s (path, L"%s\\%s%04d-%02d-%02d %02d-%02d-%02d.txt", crashesPath, filePrefix,
                    now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond);
        CreateDirectoryW (dataPath, nullptr);
        CreateDirectoryW (crashesPath, nullptr);

        walk (context);
        compose (reason, record, false);
        save (path);

        SymSetOptions (SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS | SYMOPT_FAIL_CRITICAL_ERRORS);

        if (SymInitialize (GetCurrentProcess(), nullptr, TRUE))
        {
            compose (reason, record, true);
            save (path);
        }

        writer = 0;
    }

    void noteHere (const char* reason)
    {
        CONTEXT context;
        RtlCaptureContext (&context);
        note (reason, nullptr, context);
    }
}

void install (const juce::File& f, const juce::String& program, const juce::String& prefix)
{
    f.getParentDirectory().getFullPathName().copyToUTF16 ((juce::CharPointer_UTF16::CharType*) dataPath, sizeof (dataPath));
    f.getFullPathName().copyToUTF16 ((juce::CharPointer_UTF16::CharType*) crashesPath, sizeof (crashesPath));
    prefix.copyToUTF16 ((juce::CharPointer_UTF16::CharType*) filePrefix, sizeof (filePrefix));
    program.copyToUTF8 (programName, sizeof (programName));

    juce::SystemStats::setApplicationCrashHandler ([] (void* info)
    {
        if (const auto* e = (const EXCEPTION_POINTERS*) info; e != nullptr && e->ExceptionRecord != nullptr && e->ContextRecord != nullptr)
            note ({}, e->ExceptionRecord, *e->ContextRecord);
    });

    // The C++ runtime ends the program itself for these, without the handler above.
    std::signal (SIGABRT, [] (int) { noteHere ("the program stopped itself (abort)"); });
    _set_purecall_handler ([] { noteHere ("a call to a function that isn't there"); TerminateProcess (GetCurrentProcess(), 3); });
    _set_invalid_parameter_handler ([] (const wchar_t*, const wchar_t*, const wchar_t*, unsigned int, uintptr_t)
    {
        noteHere ("a runtime function was given something impossible");
        TerminateProcess (GetCurrentProcess(), 3);
    });
}

void write (const char* reason)
{
    noteHere (reason);
}

#else

namespace
{
    juce::File crashes;
    juce::String programName, filePrefix;
}

void install (const juce::File& f, const juce::String& program, const juce::String& prefix)
{
    crashes = f;
    programName = program;
    filePrefix = prefix;
    juce::SystemStats::setApplicationCrashHandler ([] (void*) { write ("crash"); });
}

void write (const char* reason)
{
    crashes.createDirectory();
    crashes.getChildFile (filePrefix + juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H-%M-%S") + ".txt")
           .replaceWithText (programName + " " LABEL_CRASH_VERSION " crashed.\n\nReason: " + reason + "\n" + juce::SystemStats::getStackBacktrace());
}

#endif

} // namespace label::crashnote
