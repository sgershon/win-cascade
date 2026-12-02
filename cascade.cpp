#include <windows.h>
#include <shellscalingapi.h>
#include <vector>
#include <iostream>
#include <fstream>
#include <string>
#include <unordered_set>
#include <chrono>
#include <ctime>
#include <sstream>
#include <utility>

#pragma comment(lib, "Shcore.lib")
#pragma comment(lib, "advapi32.lib")

// Set when run with the "debug" argument
bool g_debug = false;

// Windows left out during enumeration (hidden, owned, empty title, or in the skip list)
int g_skippedCount = 0;

// Print debug messages to the console only when debug is enabled
void DebugLog(const std::string& message) {
    if (g_debug) {
        std::cout << "[debug] " << message << std::endl;
    }
}

// Format a RECT as left,top,right,bottom
std::string RectText(const RECT& r) {
    return std::to_string(r.left) + "," + std::to_string(r.top) + "," + std::to_string(r.right) + "," + std::to_string(r.bottom);
}

// Get path to cascade.ini next to the executable
std::string GetConfigPath() {
    char exePath[MAX_PATH];
    GetModuleFileName(NULL, exePath, MAX_PATH);
    std::string path(exePath);
    size_t lastSlash = path.find_last_of("\\/");
    if (lastSlash != std::string::npos) {
        path = path.substr(0, lastSlash + 1);
    }
    return path + "cascade.ini";
}

// Read a string value from the Windows version registry key, empty on failure
std::string GetRegistryString(const char* name) {
    char value[256] = {};
    DWORD size = sizeof(value);
    if (RegGetValueA(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", name, RRF_RT_REG_SZ, NULL, value, &size) != ERROR_SUCCESS) {
        return "";
    }
    return std::string(value);
}

// Get the executable path of the process that owns a window
std::string GetProcessPath(DWORD pid) {
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (process == NULL) {
        return "unknown";
    }
    char path[MAX_PATH];
    DWORD size = sizeof(path);
    std::string result = "unknown";
    if (QueryFullProcessImageNameA(process, 0, path, &size)) {
        result = path;
    }
    CloseHandle(process);
    return result;
}

// Log the Windows version, paths, and DPI awareness of this run
void LogSystemInfo() {
    DebugLog("Windows: " + GetRegistryString("ProductName") + " " + GetRegistryString("DisplayVersion") +
             " (build " + GetRegistryString("CurrentBuild") + ")");

    char exePath[MAX_PATH];
    GetModuleFileName(NULL, exePath, MAX_PATH);
    DebugLog("Executable: " + std::string(exePath));

    char workingDir[MAX_PATH];
    GetCurrentDirectoryA(MAX_PATH, workingDir);
    DebugLog("Working directory: " + std::string(workingDir));

    DebugLog(std::string("DPI aware: ") + (IsProcessDPIAware() ? "yes" : "no"));
}

// Load skip list from [skip] section of INI file
std::unordered_set<std::string> LoadSkipList(const std::string& configPath) {
    std::unordered_set<std::string> skipList;
    std::ifstream file(configPath);
    if (!file.is_open()) {
        DebugLog("Config file not found: " + configPath);
        return skipList;
    }

    bool inSkipSection = false;
    std::string line;
    while (std::getline(file, line)) {
        // Trim whitespace
        size_t start = line.find_first_not_of(" \t\r\n");
        if (start == std::string::npos) continue;
        line = line.substr(start);
        size_t end = line.find_last_not_of(" \t\r\n");
        if (end != std::string::npos) line = line.substr(0, end + 1);

        // Skip comments
        if (line.empty() || line[0] == ';') continue;

        // Check for section headers
        if (line[0] == '[') {
            inSkipSection = (line == "[skip]");
            continue;
        }

        // Add entries from skip section
        if (inSkipSection) {
            skipList.insert(line);
        }
    }
    DebugLog("Loaded " + std::to_string(skipList.size()) + " skip entries from " + configPath);
    for (const auto& entry : skipList) {
        DebugLog("  skip: \"" + entry + "\"");
    }
    return skipList;
}

// Load offset from [settings] section of INI file
int LoadOffset(const std::string& configPath, int defaultValue) {
    std::ifstream file(configPath);
    if (!file.is_open()) {
        DebugLog("No config file, using default offset " + std::to_string(defaultValue));
        return defaultValue;
    }

    bool inSettingsSection = false;
    std::string line;
    while (std::getline(file, line)) {
        // Trim whitespace
        size_t start = line.find_first_not_of(" \t\r\n");
        if (start == std::string::npos) continue;
        line = line.substr(start);
        size_t end = line.find_last_not_of(" \t\r\n");
        if (end != std::string::npos) line = line.substr(0, end + 1);

        // Skip comments
        if (line.empty() || line[0] == ';') continue;

        // Check for section headers
        if (line[0] == '[') {
            inSettingsSection = (line == "[settings]");
            continue;
        }

        // Parse offset setting
        if (inSettingsSection && line.substr(0, 7) == "offset=") {
            try {
                int offset = std::stoi(line.substr(7));
                DebugLog("Offset " + std::to_string(offset) + " from config");
                return offset;
            } catch (...) {
                std::cerr << "[error] invalid offset in config: \"" << line << "\", using default " << defaultValue << std::endl;
                return defaultValue;
            }
        }
    }
    DebugLog("No offset in config, using default " + std::to_string(defaultValue));
    return defaultValue;
}

// Function to check if a window should be skipped based on its title
bool ShouldSkipWindow(const std::string& windowTitle) {
    static std::unordered_set<std::string> skipList = LoadSkipList(GetConfigPath());
    return windowTitle.empty() || skipList.find(windowTitle) != skipList.end();
}

// Function to get current timestamp as a string
std::string GetTimestamp() {
    auto now = std::chrono::system_clock::now();
    std::time_t now_c = std::chrono::system_clock::to_time_t(now);
    char buf[100];
    std::strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S", std::localtime(&now_c));
    return std::string(buf);
}

// Function to log messages to console and file
void Log(const std::string& message, std::ofstream& logFile) {
    std::string timestampedMessage = GetTimestamp() + " - " + message;
    std::cout << timestampedMessage << std::endl;
    logFile << timestampedMessage << std::endl;
}

BOOL CALLBACK EnumWindowsProc(HWND hWnd, LPARAM lParam) {
    // Get window name
    char windowTitle[256];
    GetWindowText(hWnd, windowTitle, sizeof(windowTitle));

    // Convert to std::string for easier comparison
    std::string titleString(windowTitle);
    std::string handleString = std::to_string((uintptr_t)hWnd);

    // Class and owning process help tell apart windows with the same title
    char className[256];
    GetClassNameA(hWnd, className, sizeof(className));
    DWORD pid = 0;
    GetWindowThreadProcessId(hWnd, &pid);
    std::string details = " class=\"" + std::string(className) + "\" pid=" + std::to_string(pid) + " process=" + GetProcessPath(pid);

    if (!IsWindowVisible(hWnd) || GetWindow(hWnd, GW_OWNER) != NULL) {
        g_skippedCount++;
        DebugLog("Ignoring window " + handleString + " \"" + titleString + "\"" + details + ": not visible or owned");
        return TRUE;
    }

    // Skip windows with no title or in the skip list
    if (ShouldSkipWindow(titleString)) {
        g_skippedCount++;
        DebugLog("Skipping window " + handleString + " \"" + titleString + "\"" + details +
                 (titleString.empty() ? ": no title" : ": in skip list"));
        return TRUE; // Continue enumerating
    }

    DebugLog("Adding window " + handleString + " \"" + titleString + "\"" + details);

    // Add the window handle to the list
    std::vector<HWND>* pHWnds = reinterpret_cast<std::vector<HWND>*>(lParam);
    pHWnds->push_back(hWnd);
    return TRUE;
}

void RestoreWindow(HWND hWnd) {
    if (IsIconic(hWnd)) {
        ShowWindow(hWnd, SW_RESTORE);
    } else if (IsZoomed(hWnd)) {
        ShowWindow(hWnd, SW_RESTORE);
    }
}

struct MonitorInfo {
    HMONITOR hMonitor;
    RECT monitorRect;
    RECT workArea; // Monitor rectangle minus the taskbar and docked toolbars
    bool isPrimary;
    UINT dpi;
};

BOOL CALLBACK MonitorEnumProc(HMONITOR hMonitor, HDC hdcMonitor, LPRECT lprcMonitor, LPARAM dwData) {
    std::vector<MonitorInfo>* pMonitors = reinterpret_cast<std::vector<MonitorInfo>*>(dwData);

    MONITORINFO monitorInfo = {};
    monitorInfo.cbSize = sizeof(monitorInfo);
    if (!GetMonitorInfo(hMonitor, &monitorInfo)) {
        std::cerr << "[error] GetMonitorInfo failed, error " << GetLastError() << std::endl;
        monitorInfo.rcWork = *lprcMonitor;
    }

    UINT dpiX = 0;
    UINT dpiY = 0;
    if (FAILED(GetDpiForMonitor(hMonitor, MDT_EFFECTIVE_DPI, &dpiX, &dpiY))) {
        dpiX = 0;
    }

    MonitorInfo info = { hMonitor, *lprcMonitor, monitorInfo.rcWork, (monitorInfo.dwFlags & MONITORINFOF_PRIMARY) != 0, dpiX };
    pMonitors->push_back(info);
    return TRUE;
}

MonitorInfo GetMonitorInfoForWindow(HWND hWnd, const std::vector<MonitorInfo>& monitors) {
    RECT windowRect;
    GetWindowRect(hWnd, &windowRect);

    POINT centerPoint = {
        (windowRect.left + windowRect.right) / 2,
        (windowRect.top + windowRect.bottom) / 2
    };

    for (const auto& monitor : monitors) {
        if (PtInRect(&monitor.monitorRect, centerPoint)) {
            return monitor;
        }
    }

    // If no monitor is found (which should not happen), return the first monitor
    return monitors[0];
}

struct RunStats {
    int placed = 0;
    int failed = 0;
};

RunStats ResizeAndCascadeWindows(const std::vector<HWND>& hWnds, std::ofstream& logFile) {
    RunStats stats;

    std::vector<MonitorInfo> monitors;
    if (!EnumDisplayMonitors(NULL, NULL, MonitorEnumProc, reinterpret_cast<LPARAM>(&monitors))) {
        Log("ERROR: EnumDisplayMonitors failed, error " + std::to_string(GetLastError()), logFile);
        return stats;
    }

    Log("Number of windows found: " + std::to_string(hWnds.size()), logFile);

    if (monitors.empty()) {
        Log("ERROR: no monitors found, nothing to position", logFile);
        return stats;
    }

    for (size_t m = 0; m < monitors.size(); ++m) {
        const MonitorInfo& info = monitors[m];
        DebugLog("Monitor " + std::to_string(m) + (info.isPrimary ? " (primary)" : "") +
                 ": monitor " + RectText(info.monitorRect) + ", work area " + RectText(info.workArea) +
                 ", DPI " + std::to_string(info.dpi));
    }

    int offset = LoadOffset(GetConfigPath(), 30);

    // Next cascade position for each monitor, indexed like monitors
    std::vector<std::pair<int, int>> counters(monitors.size(), { 0, 0 });

    for (size_t i = 0; i < hWnds.size(); ++i) {
        HWND hWnd = hWnds[i];

        // Record the state before restoring, so a minimized or maximized window is easy to trace
        std::string state = IsIconic(hWnd) ? "minimized" : (IsZoomed(hWnd) ? "maximized" : "normal");
        DebugLog("Window " + std::to_string(i + 1) + " state before restore: " + state);

        // Restore window if minimized or maximized
        RestoreWindow(hWnd);

        // Get original size of the window
        RECT originalRect = {};
        if (!GetWindowRect(hWnd, &originalRect)) {
            Log("ERROR: GetWindowRect failed for window " + std::to_string(i + 1) + ", error " + std::to_string(GetLastError()), logFile);
        }

        int originalWidth = originalRect.right - originalRect.left;
        int originalHeight = originalRect.bottom - originalRect.top;

        // Get window name
        char windowTitle[256];
        GetWindowText(hWnd, windowTitle, sizeof(windowTitle));

        Log("Positioning window " + std::to_string(i + 1) + " with handle: " + std::to_string((uintptr_t)hWnd), logFile);
        Log("Window name: " + std::string(windowTitle), logFile);
        Log("Original size - Width: " + std::to_string(originalWidth) + ", Height: " + std::to_string(originalHeight), logFile);

        MonitorInfo monitor = GetMonitorInfoForWindow(hWnd, monitors);
        const RECT& area = monitor.workArea;
        int areaWidth = area.right - area.left;
        int areaHeight = area.bottom - area.top;

        // 2 thirds of the work area height and width
        int width = static_cast<int>(areaWidth * (2.0 / 3.0));
        int height = static_cast<int>(areaHeight * (2.0 / 3.0));

        // Each monitor keeps its own cascade position
        size_t monitorIndex = 0;
        for (size_t m = 0; m < monitors.size(); ++m) {
            if (monitors[m].hMonitor == monitor.hMonitor) {
                monitorIndex = m;
            }
        }
        int& xPos = counters[monitorIndex].first;
        int& yPos = counters[monitorIndex].second;

        DebugLog("Window " + std::to_string(i + 1) + " on monitor " + std::to_string(monitorIndex) + ", counter at x=" +
                 std::to_string(xPos) + " y=" + std::to_string(yPos));

        // Counter is relative to the work area, so compare it with the work area height
        if (yPos + height > areaHeight) {
            DebugLog("Counter would pass the bottom of the work area, wrapping to top-left");
            yPos = 0; // Reset to top
            xPos = 0; // Reset to left
        }

        int newX = area.left + xPos;
        int newY = area.top + yPos;
        bool moved = SetWindowPos(hWnd, NULL, newX, newY, width, height, SWP_NOZORDER);

        Log("New size - Width: " + std::to_string(width) + ", Height: " + std::to_string(height), logFile);
        Log("New position - X: " + std::to_string(newX) + ", Y: " + std::to_string(newY), logFile);

        if (moved) {
            stats.placed++;
        } else {
            stats.failed++;
            Log("ERROR: SetWindowPos failed for window " + std::to_string(i + 1) + ", error " + std::to_string(GetLastError()), logFile);
        }

        // Update position for the next window
        xPos += offset;
        yPos += offset;

        // Add an empty line between each iteration of the loop
        Log("", logFile);
    }

    return stats;
}

int main(int argc, char* argv[]) {
    for (int i = 1; i < argc; ++i) {
        if (std::string(argv[i]) == "debug") {
            g_debug = true;
        }
    }

    // Open log file in append mode
    std::ofstream logFile("cascade_log.txt", std::ios_base::app);
    if (!logFile.is_open()) {
        std::cerr << "[error] could not open cascade_log.txt, logging to console only" << std::endl;
    }

    // Print a horizontal line at the beginning of each run
    Log("----------", logFile);

    DebugLog("Debug mode on, config: " + GetConfigPath());
    LogSystemInfo();

    auto start = std::chrono::steady_clock::now();

    std::vector<HWND> hWnds;
    if (!EnumWindows(EnumWindowsProc, reinterpret_cast<LPARAM>(&hWnds))) {
        Log("ERROR: EnumWindows failed, error " + std::to_string(GetLastError()), logFile);
    }

    RunStats stats = ResizeAndCascadeWindows(hWnds, logFile);

    auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
    DebugLog("Summary: to position " + std::to_string(hWnds.size()) + ", placed " + std::to_string(stats.placed) +
             ", failed " + std::to_string(stats.failed) + ", skipped " + std::to_string(g_skippedCount) +
             ", took " + std::to_string(elapsed) + " ms");

    logFile.close();
    return 0;
}
