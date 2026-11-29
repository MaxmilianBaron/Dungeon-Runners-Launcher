#include "launcher.h"

#include <cwctype>
#include <optional>

namespace dr {
namespace {

constexpr wchar_t layers[] = L"Software\\Microsoft\\Windows NT\\CurrentVersion\\AppCompatFlags\\Layers";
constexpr wchar_t safe_profile[] = L"ARM64SAFEEMULATION";
constexpr std::size_t maximum_layer = 4096;

class RegistryKey {
public:
    RegistryKey(HKEY hive, REGSAM access, bool create = false) {
        const auto status = create
            ? RegCreateKeyExW(hive, layers, 0, nullptr, 0, access, nullptr, &key_, nullptr)
            : RegOpenKeyExW(hive, layers, 0, access, &key_);
        require(status == ERROR_SUCCESS || (!create && status == ERROR_FILE_NOT_FOUND),
            "Cannot open Windows compatibility settings.");
    }
    RegistryKey(const RegistryKey&) = delete;
    RegistryKey& operator=(const RegistryKey&) = delete;
    ~RegistryKey() { if (key_) RegCloseKey(key_); }
    HKEY get() const noexcept { return key_; }

private:
    HKEY key_ = nullptr;
};

bool arm_windows() {
    const auto kernel = GetModuleHandleW(L"kernel32.dll");
    using Detect = BOOL (WINAPI*)(HANDLE, USHORT*, USHORT*);
    const auto detect = reinterpret_cast<Detect>(GetProcAddress(kernel, "IsWow64Process2"));
    if (!detect) return false;
    USHORT process = 0, machine = 0;
    require(detect(GetCurrentProcess(), &process, &machine) != 0, "Windows could not identify the processor architecture.");
    if (machine != 0xaa64) return false;
    OSVERSIONINFOW version{};
    version.dwOSVersionInfoSize = sizeof version;
    return GetVersionExW(&version) && version.dwMajorVersion >= 10 && version.dwBuildNumber >= 22000;
}

std::optional<Path> read_layer(HKEY key, const Path& path, bool strict) {
    if (!key) return {};
    wchar_t value[maximum_layer + 1]{};
    DWORD size = sizeof value, type = 0;
    const auto result = RegQueryValueExW(key, path.c_str(), nullptr, &type, reinterpret_cast<BYTE*>(value), &size);
    if (result == ERROR_FILE_NOT_FOUND) return {};
    const auto valid = result == ERROR_SUCCESS && (type == REG_SZ || type == REG_EXPAND_SZ) &&
        size >= sizeof(wchar_t) && size % sizeof(wchar_t) == 0 && value[size / sizeof(wchar_t) - 1] == 0 &&
        std::wcslen(value) == size / sizeof(wchar_t) - 1;
    if (!valid) {
        require(!strict, "Invalid Windows game compatibility settings.");
        return {};
    }
    return Path(value);
}

std::set<Path> arm_flags(const Path& value) {
    std::set<Path> flags;
    std::wistringstream words(value);
    for (Path word; words >> word;) {
        for (auto& letter : word) letter = static_cast<wchar_t>(std::towupper(letter));
        if (word.compare(0, 5, L"ARM64") == 0) flags.insert(std::move(word));
    }
    return flags;
}

bool valid_flags(const std::set<Path>& flags) {
    static const std::set<Path> known = {safe_profile,L"ARM64STRICTEXECUTION",L"ARM64VERYSTRICTEXECUTION",
        L"ARM64JITCACHEDISABLED",L"ARM64CHPEDISABLED",L"ARM64INTERNALSELFMODRESTRICTED",
        L"ARM64FASTSELFMODDISABLED",L"ARM64ENABLESTRONGFLOAT",L"ARM64FORCEX86ONLY",
        L"ARM64MISCLIGHTWEIGHTFIXES",L"ARM64HIDEAVX",L"ARM64SHOWAVX",L"ARM64BARRIERSX87_SIMD_ATOMIC",
        L"ARM64BARRIERSSTRINGSTORES",L"ARM64SINGLECORESPECIFIC"};
    return !flags.empty() && std::includes(known.begin(), known.end(), flags.begin(), flags.end());
}

bool verified_client(const Path& name, const Json& profiles) {
    try {
        if (name.size() < 4 || _wcsicmp(name.c_str(), absolute(name).c_str()) != 0) return false;
        const auto path = under(game_root(directory(name)), "DungeonRunners.exe");
        if (_wcsicmp(path.c_str(), name.c_str()) != 0) return false;
        const auto image = read(path, 33554432);
        return compatible(image, profiles.at("installed")) || compatible(image, profiles.at("legacy"));
    } catch (const std::exception&) {
        return false;
    }
}

std::optional<Path> choose_profile(const Path& current, const Json& profiles) {
    struct ComparePath {
        bool operator()(const Path& left, const Path& right) const { return _wcsicmp(left.c_str(), right.c_str()) < 0; }
    };
    std::map<Path, std::set<Path>, ComparePath> candidates;
    for (auto hive : {HKEY_CURRENT_USER, HKEY_LOCAL_MACHINE}) {
        for (auto view : {KEY_WOW64_64KEY, KEY_WOW64_32KEY}) {
            RegistryKey key(hive, KEY_QUERY_VALUE | view);
            if (!key.get()) continue;
            for (DWORD index = 0;; ++index) {
                check_cancelled();
                wchar_t name[32768];
                DWORD length = static_cast<DWORD>(sizeof name / sizeof *name);
                const auto status = RegEnumValueW(key.get(), index, name, &length, nullptr, nullptr, nullptr, nullptr);
                if (status == ERROR_NO_MORE_ITEMS) break;
                require(status == ERROR_SUCCESS && index < 4096, "Cannot enumerate Windows compatibility settings.");
                const Path path(name, length);
                const auto separator = path.find_last_of(L"\\/");
                if (separator == Path::npos || _wcsicmp(path.c_str() + separator + 1, L"DungeonRunners.exe") != 0) continue;
                const auto value = read_layer(key.get(), path, false);
                if (!value) continue;
                const auto flags = arm_flags(*value);
                if (flags.empty()) continue;
                if (_wcsicmp(path.c_str(), current.c_str()) == 0) return {};
                auto& all = candidates[path];
                all.insert(flags.begin(), flags.end());
            }
        }
    }
    std::set<std::set<Path>> distinct;
    for (const auto& candidate : candidates) {
        if (valid_flags(candidate.second) && verified_client(candidate.first, profiles)) distinct.insert(candidate.second);
    }
    if (distinct.size() != 1) return Path(safe_profile);
    Path result;
    for (const auto& flag : *distinct.begin()) {
        if (!result.empty()) result += L' ';
        result += flag;
    }
    return result;
}

void write_layer(HKEY key, const Path& path, const std::optional<Path>& value) {
    const auto result = value ? RegSetValueExW(key, path.c_str(), 0, REG_SZ,
        reinterpret_cast<const BYTE*>(value->c_str()), static_cast<DWORD>((value->size() + 1) * sizeof(wchar_t)))
        : RegDeleteValueW(key, path.c_str());
    require(result == ERROR_SUCCESS || (!value && result == ERROR_FILE_NOT_FOUND),
        "Cannot write Windows compatibility settings.");
    require(RegFlushKey(key) == ERROR_SUCCESS, "Cannot save Windows compatibility settings.");
}

}

void ensure_arm_emulation(const Path& root, const Progress& progress) {
    if (!arm_windows()) return;
    installation_lock(root, [&] {
        check_cancelled();
        const auto path = under(root, "DungeonRunners.exe");
        const auto profiles = parse(resource(102));
        require(verified_client(path, profiles), "Windows ARM setup requires a supported Dungeon Runners executable.");
        RegistryKey reader(HKEY_CURRENT_USER, KEY_QUERY_VALUE | KEY_WOW64_64KEY);
        const auto previous = read_layer(reader.get(), path, true);
        if (previous && !arm_flags(*previous).empty()) return;
        const auto profile = choose_profile(path, profiles);
        if (!profile) return;
        Path prefix = previous.value_or(Path{});
        while (!prefix.empty() && std::iswspace(prefix.back())) prefix.pop_back();
        const Path applied = (prefix.empty() ? Path(L"~") : prefix) + L" " + *profile;
        require(applied.size() <= maximum_layer, "Windows game compatibility settings are too large.");
        game_closed();
        check_cancelled();
        RegistryKey writer(HKEY_CURRENT_USER, KEY_QUERY_VALUE | KEY_SET_VALUE | KEY_WOW64_64KEY, true);
        require(read_layer(writer.get(), path, true) == previous, "Compatibility settings changed. Retry the operation.");
        if (progress) progress("Preparing Windows ARM compatibility", 0, 0);
        GUID transaction{};
        require(SUCCEEDED(CoCreateGuid(&transaction)), "Cannot prepare a compatibility backup.");
        const auto backup = under(root, ".dr-client/backups/prism-" +
            hex(reinterpret_cast<const unsigned char*>(&transaction), sizeof transaction) + ".json");
        const Json info = {{"schema",1},{"executable",utf8(path)},{"previous",previous ? Json(utf8(*previous)) : Json(nullptr)},
            {"applied",utf8(applied)}};
        const auto data = bytes(info.dump());
        folders(directory(backup));
        atomic_write(backup, data);
        require(read(backup, data.size()) == data, "Compatibility backup verification failed.");
        check_cancelled();
        try {
            write_layer(writer.get(), path, applied);
            require(read_layer(writer.get(), path, true) == applied, "Windows did not retain the game compatibility settings.");
        } catch (const std::exception&) {
            try {
                if (read_layer(writer.get(), path, true) == applied) write_layer(writer.get(), path, previous);
            } catch (const std::exception&) {
                throw std::runtime_error("Windows ARM setup failed. Previous settings are backed up in the game folder.");
            }
            throw;
        }
    });
}

}
