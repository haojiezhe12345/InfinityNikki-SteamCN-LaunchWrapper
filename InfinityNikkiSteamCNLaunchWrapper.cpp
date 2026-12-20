// InfinityNikkiSteamCNLaunchWrapper.cpp : Defines the entry point for the application.
//

/*
功能说明:

启动时在 当前工作目录 与 本程序所在目录 中查找 InfinityNikki.exe, 若均不存在则提示并退出。
存在时显示选择窗口:
```
选择想要在哪个服务器游玩:
- CN (官服,叠纸账号)   - CNS (Steam渠道服,Steam账号)

[ ] 以 Steam Deck 模式启动 (启用登录界面手柄支持)

[确定] [取消]
```

若选择 CN 服务器:
- 在 InfinityNikki.exe 中查找 UTF-16 编码的 `-CurrentPackageArea=CNS`, 将其替换为
  `-CurrentPackageArea=CN ` (把 S 替换为空格), 不修改原文件, 而是将结果写入同目录的
  `InfinityNikkiCN.exe`
- 然后拉起进程 `InfinityNikkiCN.exe <启动参数>`

若选择 CNS 服务器:
- 直接拉起进程 `InfinityNikki.exe <启动参数>`

启动参数默认为 `-SkipLauncherTokenCheck`;
若勾选了 Steam Deck 模式, 则改为 `-SkipLauncherTokenCheck_SD`。

拉起游戏进程时工作目录继承当前工作目录, 随后关闭选择窗口, 等待游戏进程退出后本程序再退出。

注意: 修改后的副本仍保留原文件的数字签名, 目前游戏不校验它, 暂不处理。
*/

#include "framework.h"
#include "InfinityNikkiSteamCNLaunchWrapper.h"

#include <algorithm>
#include <string>
#include <vector>

// 使用 Common Controls 6.0, 让按钮、单选框等控件使用现代视觉样式。
#pragma comment(linker, "\"/manifestdependency:type='win32' \
name='Microsoft.Windows.Common-Controls' version='6.0.0.0' \
processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

namespace
{

constexpr wchar_t kAppTitle[] = L"无限暖暖 Steam 国服启动器";
constexpr wchar_t kGameExeName[] = L"InfinityNikki.exe";
constexpr wchar_t kPatchedExeName[] = L"InfinityNikkiCN.exe";
constexpr wchar_t kPackageAreaPattern[] = L"-CurrentPackageArea=CNS";
constexpr wchar_t kPackageAreaReplacement[] = L"-CurrentPackageArea=CN ";
constexpr wchar_t kArgSkipLauncherCheck[] = L"-SkipLauncherTokenCheck";
constexpr wchar_t kArgSkipLauncherCheckSteamDeck[] = L"-SkipLauncherTokenCheck_SD";
constexpr wchar_t kMissingGameMessage[] = L"找不到 InfinityNikki.exe, 请将本程序放在 InfinityNikki 目录下运行";

static_assert(sizeof(kPackageAreaPattern) == sizeof(kPackageAreaReplacement),
              L"替换前后字符串长度必须一致, 才能原地替换");

struct LaunchOptions
{
    bool useCN = false;        // true: 官服 (CN); false: Steam 渠道服 (CNS)
    bool steamDeckMode = false; // 是否以 Steam Deck 模式启动
    bool confirmed = false;     // 用户是否点击了"确定"
};

// 获取当前工作目录 (带末尾路径分隔符)。失败时返回空字符串。
std::wstring GetCurrentDirectoryPath()
{
    const DWORD required = GetCurrentDirectoryW(0, nullptr);
    if (required == 0)
    {
        return std::wstring();
    }

    std::wstring buffer(required, L'\0');
    const DWORD length = GetCurrentDirectoryW(required, &buffer[0]);
    if (length == 0 || length >= required)
    {
        return std::wstring();
    }
    buffer.resize(length);
    if (!buffer.empty() && buffer.back() != L'\\' && buffer.back() != L'/')
    {
        buffer.push_back(L'\\');
    }
    return buffer;
}

// 获取本程序所在目录 (带末尾路径分隔符)。失败时返回空字符串。
std::wstring GetModuleDirectory()
{
    std::wstring buffer(MAX_PATH, L'\0');
    for (;;)
    {
        const DWORD length = GetModuleFileNameW(nullptr, &buffer[0], static_cast<DWORD>(buffer.size()));
        if (length == 0)
        {
            return std::wstring();
        }
        if (length < buffer.size())
        {
            buffer.resize(length);
            break;
        }
        buffer.resize(buffer.size() * 2);
    }

    const size_t separator = buffer.find_last_of(L"\\/");
    if (separator == std::wstring::npos)
    {
        return std::wstring();
    }
    buffer.resize(separator + 1);
    return buffer;
}

bool FileExists(const std::wstring& path)
{
    const DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

std::wstring FormatWin32Error(DWORD errorCode)
{
    wchar_t* messageBuffer = nullptr;
    const DWORD flags = FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS;
    const DWORD length = FormatMessageW(flags, nullptr, errorCode, 0,
                                        reinterpret_cast<LPWSTR>(&messageBuffer), 0, nullptr);

    std::wstring message;
    if (length != 0 && messageBuffer != nullptr)
    {
        message.assign(messageBuffer, length);
        while (!message.empty() &&
               (message.back() == L'\r' || message.back() == L'\n' || message.back() == L' '))
        {
            message.pop_back();
        }
    }
    if (messageBuffer != nullptr)
    {
        LocalFree(messageBuffer);
    }

    const std::wstring codeText = L"错误码 " + std::to_wstring(errorCode);
    if (message.empty())
    {
        return codeText;
    }
    return message + L" (" + codeText + L")";
}

bool ReadWholeFile(const std::wstring& path, std::vector<unsigned char>& data, DWORD& errorCode)
{
    data.clear();

    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
    {
        errorCode = GetLastError();
        return false;
    }

    LARGE_INTEGER fileSize = {};
    if (!GetFileSizeEx(file, &fileSize))
    {
        errorCode = GetLastError();
        CloseHandle(file);
        return false;
    }
    if (fileSize.QuadPart < 0 ||
        static_cast<unsigned long long>(fileSize.QuadPart) > static_cast<unsigned long long>(SIZE_MAX))
    {
        errorCode = ERROR_FILE_TOO_LARGE;
        CloseHandle(file);
        return false;
    }
    data.resize(static_cast<size_t>(fileSize.QuadPart));

    bool succeeded = true;
    size_t totalRead = 0;
    const size_t kChunkSize = 1024 * 1024;
    while (totalRead < data.size())
    {
        const DWORD chunk = static_cast<DWORD>(std::min<size_t>(data.size() - totalRead, kChunkSize));
        DWORD bytesRead = 0;
        if (!ReadFile(file, &data[totalRead], chunk, &bytesRead, nullptr))
        {
            errorCode = GetLastError();
            succeeded = false;
            break;
        }
        if (bytesRead == 0)
        {
            errorCode = ERROR_HANDLE_EOF;
            succeeded = false;
            break;
        }
        totalRead += bytesRead;
    }

    CloseHandle(file);
    return succeeded;
}

bool WriteWholeFile(const std::wstring& path, const std::vector<unsigned char>& data, DWORD& errorCode)
{
    HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr,
                              CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE)
    {
        errorCode = GetLastError();
        return false;
    }

    bool succeeded = true;
    size_t totalWritten = 0;
    const size_t kChunkSize = 1024 * 1024;
    while (totalWritten < data.size())
    {
        const DWORD chunk = static_cast<DWORD>(std::min<size_t>(data.size() - totalWritten, kChunkSize));
        DWORD bytesWritten = 0;
        if (!WriteFile(file, &data[totalWritten], chunk, &bytesWritten, nullptr))
        {
            errorCode = GetLastError();
            succeeded = false;
            break;
        }
        if (bytesWritten == 0)
        {
            errorCode = ERROR_WRITE_FAULT;
            succeeded = false;
            break;
        }
        totalWritten += bytesWritten;
    }

    if (succeeded && !FlushFileBuffers(file))
    {
        errorCode = GetLastError();
        succeeded = false;
    }
    if (!CloseHandle(file) && succeeded)
    {
        errorCode = GetLastError();
        succeeded = false;
    }

    if (!succeeded)
    {
        // 避免留下写入到一半的损坏文件。
        DeleteFileW(path.c_str());
    }
    return succeeded;
}

// 在 data 中原地查找所有 kPackageAreaPattern 的 UTF-16LE 字节序列并替换为 kPackageAreaReplacement。
// 返回替换次数。
size_t PatchPackageArea(std::vector<unsigned char>& data)
{
    const size_t patternBytes =
        (sizeof(kPackageAreaPattern) / sizeof(kPackageAreaPattern[0]) - 1) * sizeof(wchar_t);
    const size_t replacementBytes =
        (sizeof(kPackageAreaReplacement) / sizeof(kPackageAreaReplacement[0]) - 1) * sizeof(wchar_t);
    static_assert(sizeof(kPackageAreaPattern) == sizeof(kPackageAreaReplacement),
                  L"替换前后字符串长度必须一致");

    const unsigned char* const patternBegin = reinterpret_cast<const unsigned char*>(kPackageAreaPattern);
    const unsigned char* const replacementBegin = reinterpret_cast<const unsigned char*>(kPackageAreaReplacement);

    size_t replacementCount = 0;
    std::vector<unsigned char>::iterator it = data.begin();
    while (it != data.end())
    {
        it = std::search(it, data.end(), patternBegin, patternBegin + patternBytes);
        if (it == data.end())
        {
            break;
        }
        std::copy(replacementBegin, replacementBegin + replacementBytes, it);
        ++replacementCount;
        it += patternBytes;
    }
    return replacementCount;
}

// 读取官服/渠道服通用的 InfinityNikki.exe, 生成官服模式的 InfinityNikkiCN.exe。
bool EnsurePatchedExecutable(const std::wstring& sourcePath, const std::wstring& targetPath, std::wstring& errorMessage)
{
    std::vector<unsigned char> data;
    DWORD errorCode = 0;
    if (!ReadWholeFile(sourcePath, data, errorCode))
    {
        errorMessage = L"无法读取 " + sourcePath + L":\n" + FormatWin32Error(errorCode);
        return false;
    }

    PatchPackageArea(data);

    // 如果目标文件已经是最新内容就不必重写, 这样即使 InfinityNikkiCN.exe 正在运行也能再次启动。
    std::vector<unsigned char> existingData;
    if (ReadWholeFile(targetPath, existingData, errorCode) && existingData == data)
    {
        return true;
    }

    if (!WriteWholeFile(targetPath, data, errorCode))
    {
        errorMessage = L"无法写入 " + targetPath + L":\n" + FormatWin32Error(errorCode) +
                       L"\n请确认游戏未在运行, 并检查文件权限与磁盘空间。";
        return false;
    }
    return true;
}

bool StartGameProcess(const std::wstring& exePath, const std::wstring& arguments,
                      PROCESS_INFORMATION& processInfo, std::wstring& errorMessage)
{
    std::wstring commandLine = L"\"" + exePath + L"\"";
    if (!arguments.empty())
    {
        commandLine += L' ';
        commandLine += arguments;
    }

    // CreateProcessW 可能修改命令行缓冲区, 因此传入可写的字符数组。
    std::vector<wchar_t> commandLineBuffer(commandLine.begin(), commandLine.end());
    commandLineBuffer.push_back(L'\0');

    STARTUPINFOW startupInfo = {};
    startupInfo.cb = sizeof(startupInfo);

    // lpCurrentDirectory 传 nullptr, 让游戏进程继承本程序当前的工作目录。
    if (!CreateProcessW(exePath.c_str(), &commandLineBuffer[0], nullptr, nullptr, FALSE, 0,
                        nullptr, nullptr, &startupInfo, &processInfo))
    {
        const DWORD errorCode = GetLastError();
        errorMessage = L"无法启动 " + exePath + L":\n" + FormatWin32Error(errorCode);
        return false;
    }
    return true;
}

INT_PTR CALLBACK LaunchDialogProc(HWND hDlg, UINT message, WPARAM wParam, LPARAM lParam)
{
    switch (message)
    {
    case WM_INITDIALOG:
        SetWindowLongPtrW(hDlg, DWLP_USER, lParam);
        CheckRadioButton(hDlg, IDC_RADIO_CN, IDC_RADIO_CNS, IDC_RADIO_CN);
        CheckDlgButton(hDlg, IDC_CHECK_STEAMDECK, BST_UNCHECKED);
        return TRUE;

    case WM_COMMAND:
        switch (LOWORD(wParam))
        {
        case IDOK:
        {
            LaunchOptions* const options =
                reinterpret_cast<LaunchOptions*>(GetWindowLongPtrW(hDlg, DWLP_USER));
            if (options != nullptr)
            {
                options->useCN = IsDlgButtonChecked(hDlg, IDC_RADIO_CN) == BST_CHECKED;
                options->steamDeckMode = IsDlgButtonChecked(hDlg, IDC_CHECK_STEAMDECK) == BST_CHECKED;
                options->confirmed = true;
            }
            EndDialog(hDlg, IDOK);
            return TRUE;
        }
        case IDCANCEL:
            EndDialog(hDlg, IDCANCEL);
            return TRUE;
        default:
            break;
        }
        break;

    case WM_CLOSE:
        EndDialog(hDlg, IDCANCEL);
        return TRUE;

    default:
        break;
    }
    return FALSE;
}

} // namespace

int APIENTRY wWinMain(_In_ HINSTANCE hInstance,
                     _In_opt_ HINSTANCE hPrevInstance,
                     _In_ LPWSTR    lpCmdLine,
                     _In_ int       nCmdShow)
{
    UNREFERENCED_PARAMETER(hPrevInstance);
    UNREFERENCED_PARAMETER(lpCmdLine);
    UNREFERENCED_PARAMETER(nCmdShow);

    // 优先在当前工作目录查找 InfinityNikki.exe, 找不到再到本程序所在目录查找。
    const std::wstring currentDirectory = GetCurrentDirectoryPath();
    const std::wstring moduleDirectory = GetModuleDirectory();

    std::wstring gameDirectory;
    if (!currentDirectory.empty() && FileExists(currentDirectory + kGameExeName))
    {
        gameDirectory = currentDirectory;
    }
    else if (!moduleDirectory.empty() && FileExists(moduleDirectory + kGameExeName))
    {
        gameDirectory = moduleDirectory;
    }
    if (gameDirectory.empty())
    {
        MessageBoxW(nullptr, kMissingGameMessage, kAppTitle, MB_OK | MB_ICONERROR);
        return 1;
    }
    const std::wstring gamePath = gameDirectory + kGameExeName;

    LaunchOptions options;
    const INT_PTR dialogResult = DialogBoxParamW(
        hInstance, MAKEINTRESOURCEW(IDD_LAUNCH_DIALOG), nullptr, LaunchDialogProc,
        reinterpret_cast<LPARAM>(&options));
    if (dialogResult == -1)
    {
        MessageBoxW(nullptr, L"无法创建启动选项窗口。", kAppTitle, MB_OK | MB_ICONERROR);
        return 1;
    }
    if (dialogResult != IDOK || !options.confirmed)
    {
        return 0;
    }

    std::wstring executablePath = gamePath;
    if (options.useCN)
    {
        const std::wstring patchedPath = gameDirectory + kPatchedExeName;
        std::wstring errorMessage;
        if (!EnsurePatchedExecutable(gamePath, patchedPath, errorMessage))
        {
            MessageBoxW(nullptr, errorMessage.c_str(), kAppTitle, MB_OK | MB_ICONERROR);
            return 1;
        }
        executablePath = patchedPath;
    }

    const wchar_t* const launchArguments =
        options.steamDeckMode ? kArgSkipLauncherCheckSteamDeck : kArgSkipLauncherCheck;

    PROCESS_INFORMATION processInfo = {};
    std::wstring errorMessage;
    if (!StartGameProcess(executablePath, launchArguments, processInfo, errorMessage))
    {
        MessageBoxW(nullptr, errorMessage.c_str(), kAppTitle, MB_OK | MB_ICONERROR);
        return 1;
    }
    CloseHandle(processInfo.hThread);

    // 等待游戏进程退出, 期间本程序保持运行 (Steam 也会认为游戏仍在运行)。
    WaitForSingleObject(processInfo.hProcess, INFINITE);
    DWORD exitCode = 0;
    GetExitCodeProcess(processInfo.hProcess, &exitCode);
    CloseHandle(processInfo.hProcess);

    return static_cast<int>(exitCode);
}
