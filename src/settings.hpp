#pragma once
#include <shlobj.h>
#include <cstdio>
#include <winrt/Windows.Data.Json.h>
#include "session.hpp"

struct Settings : Preferences
{
    std::wstring path;
    RECT bounds{};
    bool compact = true;
    int legacyBest = 0;

    // Read legacy preferences once without modifying the original file.
    void importConfig(std::string_view data)
    {
        using winrt::Windows::Data::Json::JsonObject;
        JsonObject json{nullptr};
        if (!JsonObject::TryParse(winrt::to_hstring(data), json)) return;
        auto time = json.GetNamedNumber(L"Time", 30);
        auto text = json.GetNamedString(L"Mode", L"Simple");
        auto sound = json.GetNamedString(L"Sound", L"Default");
        duration = time == 15 ? 0 : time == 60 ? 2 : 1;
        mode = text == L"Punctuation" ? 1 : text == L"Numbers" ? 2 : 0;
        pack = sound == L"None" ? 0 : sound == L"Retro" ? 2 : sound == L"Fun" ? 3 : 1;
        volume = int(std::clamp(json.GetNamedNumber(L"Volume", .6), 0., 1.) * 100 + .5);
        legacyBest = int(std::clamp(json.GetNamedNumber(L"Best", 0), 0., 99999.));
        auto x = LONG(std::clamp(json.GetNamedNumber(L"Left", -1), -100000., 100000.));
        auto y = LONG(std::clamp(json.GetNamedNumber(L"Top", -1), -100000., 100000.));
        auto width = LONG(std::clamp(json.GetNamedNumber(L"Width", 700), 600., 12000.));
        auto height = LONG(std::clamp(json.GetNamedNumber(L"Height", 450), 360., 12000.));
        if (x != -1 || y != -1) bounds = {x, y, x + width, y + height};
    }

    void load()
    {
        wchar_t dir[MAX_PATH];
        if (FAILED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, dir))) return;
        std::wstring root = std::wstring(dir) + L"\\Tempo";
        CreateDirectoryW(root.c_str(), nullptr);
        path = root + L"\\native.ini";
        auto old = std::wstring(dir) + L"\\ArcType";
        importSettings(old + L"\\native.ini");
        readFile(old);
    }

    // Copy the old section once, including records for inactive test modes.
    void importSettings(const std::wstring& old) const
    {
        if (GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES) return;
        wchar_t values[4096]{};
        auto count = GetPrivateProfileSectionW(L"ArcType", values, std::size(values), old.c_str());
        if (count && count < std::size(values) - 2)
            WritePrivateProfileSectionW(L"Tempo", values, path.c_str());
    }

    void readFile(const std::wstring& root)
    {
        auto read = [&](const wchar_t* key, int fallback = 0) {
            return int(GetPrivateProfileIntW(L"Tempo", key, fallback, path.c_str()));
        };
        bool firstRun = GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES;
        RECT saved{read(L"Left"), read(L"Top"), read(L"Right"), read(L"Bottom")};
        // Migrate the old native toolbar's default size once. Keep manual resizes.
        bool oldDefault = read(L"LayoutVersion") == 0 && int64_t(saved.right) - saved.left == 720 &&
                          int64_t(saved.bottom) - saved.top == 440;
        bounds = saved;
        // Only replace the previous default and its 125% minimum-height variant.
        compact = read(L"LayoutVersion") < 2 && int64_t(saved.right) - saved.left == 700 &&
                  (int64_t(saved.bottom) - saved.top == 450 || int64_t(saved.bottom) - saved.top == 500);
        if (firstRun || oldDefault)
        {
            if (auto file = _wfopen((root + L"\\settings.json").c_str(), L"rb"))
            {
                char data[4096];
                auto length = fread(data, 1, sizeof(data), file);
                fclose(file);
                try
                {
                    importConfig({data, length});
                }
                catch (winrt::hresult_error const&)
                {
                    // Ignore malformed legacy settings.
                }
            }
            if (firstRun) return;
        }
        duration = std::clamp(read(L"Duration", 1), 0, 6);
        mode = std::clamp(read(L"Mode"), 0, 2);
        pack = std::clamp(read(L"Pack", 1), 0, 3);
        volume = std::clamp(read(L"Volume", 60), 0, 100);
        legacyBest = std::max(legacyBest, std::clamp(read(L"Best"), 0, 99999));
        smooth = read(L"Smooth", 1) != 0;
        glideMs = std::clamp(read(L"GlideMs", defaultGlide), 50, 300);
        theme = std::clamp(read(L"Theme"), 0, 2);
        for (int m = 0; m < 3; ++m)
            for (int d = 0; d < 7; ++d)
                records[m][d] = std::clamp(read(key(m, d).c_str()), 0, 99999);
    }

    static std::wstring key(int mode, int duration)
    {
        return L"Best." + std::to_wstring(mode) + L"." + std::to_wstring(duration);
    }

    void save() const
    {
        if (path.empty()) return;
        auto put = [&](const wchar_t* key, int v) {
            WritePrivateProfileStringW(L"Tempo", key, std::to_wstring(v).c_str(), path.c_str());
        };
        put(L"Theme", theme);
        put(L"Smooth", smooth);
        put(L"GlideMs", glideMs);
        if (legacyBest) put(L"Best", legacyBest);
        if (records[mode][duration]) put(key(mode, duration).c_str(), records[mode][duration]);
        put(L"Duration", duration);
        put(L"Mode", mode);
        put(L"Pack", pack);
        put(L"Volume", volume);
        put(L"Left", bounds.left);
        put(L"Top", bounds.top);
        put(L"Right", bounds.right);
        put(L"Bottom", bounds.bottom);
        put(L"LayoutVersion", 2);
    }
};
