#include "WatchSettings.h"
#include "SettingsStore.h"
#include "Display.h"
#include "Input.h"
#include "Navigation.h"
#include "screens.h"
#include "watch_ui.h"
#include "SD.h"
#include "PowerService.h"
#include "MeshCorePower.h"
#include "USBStorageService.h"
#include "esp_log.h"
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <type_traits>
#include <limits>
#include <sys/stat.h>
#include <unistd.h>

namespace watch_ui {
namespace {
    namespace sd = hardware::sd;
    namespace power = services::power_service;
    namespace usb = services::usb_storage_service;
    constexpr char tag[] = "WatchSettings";
    constexpr char consumer[] = "watch-settings";
    constexpr char directory[] = "/sdcard/application";
    constexpr char primary[] = "/sdcard/application/settings.ini";
    constexpr char backup[] = "/sdcard/application/settings.bak";
    constexpr char temporary[] = "/sdcard/application/settings.tmp";
    constexpr size_t max_file_bytes = 8192, max_line_bytes = 192;
    constexpr TimerId release_timer = 1;
    constexpr uint32_t release_retry_ms = 1000;

    Settings live{}, persisted{};
    bool primary_confirmed = false, request_held = false;

    struct Field {
        const char *section, *key;
        uint32_t minimum, maximum;
        bool boolean;
        uint32_t (*read)(const Settings &);
        void (*write)(Settings &, uint32_t);
    };
    template<typename T, uint64_t Initial, uint64_t Min, uint64_t Max>
    constexpr bool schema_valid = (std::is_same_v<T, bool> || (std::is_integral_v<T> && std::is_unsigned_v<T>)) &&
        sizeof(T) <= sizeof(uint32_t) && Min <= Initial && Initial <= Max &&
        Max <= uint64_t(std::numeric_limits<T>::max());
#define WATCH_SETTING(type, member, section, key, initial, minimum, maximum) \
    static_assert(schema_valid<type, initial, minimum, maximum>, "Invalid settings schema: " #member);
#include "WatchSettingsFields.inc"
#undef WATCH_SETTING
    constexpr Field fields[]{
#define WATCH_SETTING(type, member, section, key, initial, minimum, maximum) \
        {section, key, minimum, maximum, std::is_same_v<type, bool>, \
         [](const Settings &s) -> uint32_t { return s.member; }, \
         [](Settings &s, uint32_t value) { s.member = static_cast<type>(value); }},
#include "WatchSettingsFields.inc"
#undef WATCH_SETTING
    };
    constexpr size_t field_count = sizeof(fields) / sizeof(fields[0]);

    bool valid(const Settings &s) {
        for (const auto &field : fields) {
            const auto value = field.read(s);
            if (value < field.minimum || value > field.maximum) return false;
        }
        return true;
    }
    bool equal(const Settings &a, const Settings &b) {
        for (const auto &field : fields) if (field.read(a) != field.read(b)) return false;
        return true;
    }
    esp_err_t apply_settings(const Settings &next, Settings &accepted) {
        auto err = display::set_brightness(navigation::requested() == SCREEN_ID_CHARGING ? next.charging_brightness_percent : next.brightness_percent);
        if(err != ESP_OK){
            return err;
        }
        accepted.brightness_percent = next.brightness_percent;
        accepted.charging_brightness_percent = next.charging_brightness_percent;

        err = input::set_touch_wake_enabled(next.touch_wake);
        if(err != ESP_OK){
            return err;
        }
        accepted.touch_wake = next.touch_wake;

        err = input::set_source_enabled(input::Source::Wrist, next.wrist_wake);
        if(err != ESP_OK){
            return err;
        }
        accepted.wrist_wake = next.wrist_wake;

        auto gestures = input::get_gesture_settings();
        if(next.double_tap_ms != gestures.double_tap_ms){
            gestures.double_tap_ms = next.double_tap_ms;
            err = input::configure_gestures(gestures);
            if(err != ESP_OK){
                return err;
            }
        }

        // All framework requests were accepted. This also copies future
        // application-only fields without another persistence/apply path.
        accepted = next;
        return ESP_OK;
    }

    bool storage_allowed() {
        if (!is_owner_task()) return false;
        const auto status = power::get_status();
        return !status.ui_suspend_requested &&
            (status.phase == power::Phase::idle || status.phase == power::Phase::failed);
    }
    bool new_storage_allowed() { return storage_allowed() && !meshcore::power::usb_storage_active(); }
    void schedule_release() {
        const auto err = timer::start(release_timer, release_retry_ms, false, TimerMode::Always);
        if (err != ESP_OK) ESP_LOGE(tag, "SD release retry not scheduled: %s", esp_err_to_name(err));
    }
    esp_err_t release_sd() {
        if (!request_held) return ESP_OK;
        const auto err = sd::release(consumer);
        // A timeout before unmount preserves ownership; a failed unmount may consume it.
        request_held = err != ESP_OK && sd::has_request(consumer);
        if (request_held) schedule_release();
        else if (timer::is_running(release_timer)) (void)timer::stop(release_timer);
        if (err != ESP_OK) ESP_LOGW(tag, "SD release failed: %s", esp_err_to_name(err));
        return err;
    }
    template<class Operation> esp_err_t with_sd(Operation operation) {
        if (!new_storage_allowed()) return ESP_ERR_INVALID_STATE;
        auto err = release_sd(); // Retry any retained ownership before a new request.
        if (err != ESP_OK) return err;
        if (!new_storage_allowed()) return ESP_ERR_INVALID_STATE;
        err = sd::request(consumer);
        if (err != ESP_OK) return err;
        request_held = true;
        {
            sd::Session session(consumer);
            err = session.ok() ? operation() : session.error();
        } // All FILEs and the exclusive session are closed before release.
        const auto cleanup = release_sd();
        if (cleanup != ESP_OK && err != ESP_OK)
            ESP_LOGW(tag, "Settings I/O also failed: %s", esp_err_to_name(err));
        return cleanup != ESP_OK ? cleanup : err;
    }

    char *trim(char *s) {
        while (*s == ' ' || *s == '\t' || *s == '\r') ++s;
        size_t n = std::strlen(s);
        while (n && (s[n-1] == ' ' || s[n-1] == '\t' || s[n-1] == '\r')) s[--n] = '\0';
        return s;
    }
    bool parse_value(const Field &field, const char *s, uint32_t &value) {
        if (field.boolean) {
            if (std::strcmp(s, "true") == 0 || std::strcmp(s, "1") == 0) value = 1;
            else if (std::strcmp(s, "false") == 0 || std::strcmp(s, "0") == 0) value = 0;
            else return false;
        } else {
            if (!*s) return false;
            value = 0;
            for (; *s; ++s) {
                if (*s < '0' || *s > '9') return false;
                const uint32_t digit = uint32_t(*s - '0');
                if (value > (UINT32_MAX - digit) / 10) return false;
                value = value * 10 + digit;
            }
        }
        return value >= field.minimum && value <= field.maximum;
    }
    // Read bounded text, including a final line without a newline. No truncation.
    esp_err_t read_line(FILE *file, char (&line)[max_line_bytes + 1], size_t &total, bool &done) {
        size_t n = 0;
        int c;
        while ((c = std::fgetc(file)) != EOF) {
            if (++total > max_file_bytes) return ESP_ERR_INVALID_SIZE;
            if (c == '\n') break;
            if (c == 0 || c == 127 || (n && line[n-1] == '\r') ||
                (c < 32 && c != '\t' && c != '\r')) return ESP_ERR_INVALID_RESPONSE;
            if (n == max_line_bytes) return ESP_ERR_INVALID_SIZE;
            line[n++] = static_cast<char>(c);
        }
        if (std::ferror(file)) return ESP_FAIL;
        done = c == EOF && n == 0;
        line[n] = '\0';
        return ESP_OK;
    }
    esp_err_t read_file(const char *path, Settings &out) {
        FILE *file = std::fopen(path, "rb");
        if (!file) return errno == ENOENT ? ESP_ERR_NOT_FOUND : ESP_FAIL;
        Settings decoded{};
        bool seen[field_count]{};
        char section[max_line_bytes + 1]{}, line[max_line_bytes + 1];
        size_t total = 0;
        bool first = true;
        esp_err_t err = ESP_OK;
        for (;;) {
            bool done = false;
            err = read_line(file, line, total, done);
            if (err != ESP_OK || done) break;
            char *text = line;
            if (first && std::strncmp(text, "\xef\xbb\xbf", 3) == 0) text += 3;
            first = false;
            text = trim(text);
            if (!*text || *text == '#' || *text == ';') continue;
            if (*text == '[') {
                char *end = std::strchr(text + 1, ']');
                if (!end || end[1]) { err = ESP_ERR_INVALID_RESPONSE; break; }
                *end = '\0';
                const char *name = trim(text + 1);
                if (!*name) { err = ESP_ERR_INVALID_RESPONSE; break; }
                std::strcpy(section, name); // At most max_line_bytes, same-size buffer.
                continue;
            }
            char *separator = std::strchr(text, '=');
            if (!separator || !*section) { err = ESP_ERR_INVALID_RESPONSE; break; }
            *separator = '\0';
            const char *key = trim(text), *value_text = trim(separator + 1);
            if (!*key) { err = ESP_ERR_INVALID_RESPONSE; break; }
            for (size_t i = 0; i < field_count; ++i) {
                const auto &field = fields[i];
                if (std::strcmp(section, field.section) || std::strcmp(key, field.key)) continue;
                uint32_t value = 0;
                if (seen[i] || !parse_value(field, value_text, value)) { err = ESP_ERR_INVALID_RESPONSE; break; }
                field.write(decoded, value);
                seen[i] = true;
                break;
            }
            if (err != ESP_OK) break;
        }
        if (std::fclose(file) != 0 && err == ESP_OK) err = ESP_FAIL;
        if (err == ESP_OK) out = decoded;
        return err;
    }
    esp_err_t ensure_directory() {
        if (mkdir(directory, 0777) == 0) return ESP_OK;
        if (errno != EEXIST) return ESP_FAIL;
        struct stat st{};
        return stat(directory, &st) == 0 && S_ISDIR(st.st_mode) ? ESP_OK : ESP_FAIL;
    }
    esp_err_t file_exists(const char *path, bool &exists) {
        struct stat st{};
        if (stat(path, &st) == 0) {
            exists = true;
            return S_ISREG(st.st_mode) ? ESP_OK : ESP_ERR_INVALID_STATE;
        }
        exists = false;
        return errno == ENOENT ? ESP_OK : ESP_FAIL;
    }
    esp_err_t write_temporary(const Settings &s) {
        FILE *file = std::fopen(temporary, "wb");
        if (!file) return ESP_FAIL;
        bool ok = std::fputs("# MeshCore Watch application settings\n", file) >= 0;
        // Group fields by section, even when new fields are appended to the schema.
        for (size_t i = 0; ok && i < field_count; ++i) {
            const char *section = fields[i].section;
            bool emitted = false;
            for (size_t j = 0; j < i; ++j) if (std::strcmp(fields[j].section, section) == 0) emitted = true;
            if (emitted) continue;
            ok = std::fprintf(file, "\n[%s]\n", section) >= 0;
            for (const auto &field : fields) {
                if (!ok || std::strcmp(field.section, section)) continue;
                const auto value = field.read(s);
                if (field.boolean) ok = std::fprintf(file, "%s=%s\n", field.key, value ? "true" : "false") >= 0;
                else ok = std::fprintf(file, "%s=%lu\n", field.key, static_cast<unsigned long>(value)) >= 0;
            }
        }
        if (ok) ok = std::fflush(file) == 0 && fsync(fileno(file)) == 0;
        if (std::fclose(file) != 0) ok = false;
        return ok ? ESP_OK : ESP_FAIL;
    }
    esp_err_t replace_file(const Settings &s) {
        auto err = ensure_directory();
        if (err != ESP_OK) return err;
        bool old_exists = false, backup_exists = false, temp_exists = false;
        if ((err = file_exists(primary, old_exists)) != ESP_OK ||
            (err = file_exists(backup, backup_exists)) != ESP_OK ||
            (err = file_exists(temporary, temp_exists)) != ESP_OK) return err;
        err = write_temporary(s);
        if (err != ESP_OK) return err; // Never replace a file with incomplete data.
        Settings verified{};
        err = read_file(temporary, verified);
        if (err != ESP_OK) return err;
        if (!equal(s, verified)) return ESP_ERR_INVALID_RESPONSE;
        if (old_exists) {
            // FAT rename need not replace an existing destination. The primary
            // remains intact until it is moved to the backup name.
            if (backup_exists && std::remove(backup) != 0) return ESP_FAIL;
            if (std::rename(primary, backup) != 0) return ESP_FAIL;
        }
        if (std::rename(temporary, primary) != 0) {
            if (old_exists && std::rename(backup, primary) != 0)
                ESP_LOGE(tag, "Primary restore failed; backup retained if available");
            return ESP_FAIL;
        }
        return ESP_OK; // Keep previous settings as the recovery copy.
    }
}

Settings get_settings() { return live; }
bool settings_dirty() { return !primary_confirmed || !equal(live, persisted); }

esp_err_t set_settings(const Settings &next) {
    if (!is_owner_task()) return ESP_ERR_INVALID_STATE;
    if (!valid(next)) return ESP_ERR_INVALID_ARG;
    const auto phase = usb::get_status().phase;
    // Do not admit edits between the settings save and the SD handoff.
    if (phase == usb::Phase::saving_settings || phase == usb::Phase::preparing || phase == usb::Phase::starting) return ESP_ERR_INVALID_STATE;
    return apply_settings(next, live);
}
esp_err_t reset_settings() { return set_settings(Settings{}); }

esp_err_t load_settings() {
    if (!new_storage_allowed()) return ESP_ERR_INVALID_STATE;
    Settings decoded{};
    bool from_backup = false;
    const auto err = with_sd([&] {
        auto result = read_file(primary, decoded);
        if (result == ESP_ERR_NOT_FOUND) {
            result = read_file(backup, decoded);
            from_backup = result == ESP_OK;
        }
        return result;
    });
    primary_confirmed = false;
    if (err != ESP_OK) return err;
    persisted = decoded;
    primary_confirmed = !from_backup;
    if (from_backup) ESP_LOGW(tag, "Loaded backup settings; explicit save restores primary");
    // No hardware or UI calls while SD owns the shared SPI bus.
    return set_settings(decoded);
}
esp_err_t save_settings() {
    if (!new_storage_allowed()) return ESP_ERR_INVALID_STATE;
    const Settings snapshot = live;
    if (!valid(snapshot)) return ESP_ERR_INVALID_ARG;
    const auto err = with_sd([&] { return replace_file(snapshot); });
    primary_confirmed = err == ESP_OK;
    if (primary_confirmed) {
        persisted = snapshot;
        ESP_LOGI(tag, "Application settings saved");
    } else ESP_LOGW(tag, "Save failed: %s", esp_err_to_name(err));
    return err;
}

namespace application::settings_store {
    const Settings &current() { return live; }
    void prepare_usb_storage() {
        static uint32_t handled_request = 0;
        const auto status = usb::get_status();
        if (status.phase != usb::Phase::saving_settings || status.settings_request == 0 || status.settings_request == handled_request) return;
        handled_request = status.settings_request;
        esp_err_t err = ESP_ERR_INVALID_STATE;
        if (new_storage_allowed()) err = settings_dirty() ? save_settings() : release_sd();
        (void)usb::report_settings_saved(status.settings_request, err);
    }
    bool on_timer(TimerId id) {
        if (id != release_timer) return false;
        if (request_held) {
            if (storage_allowed()) (void)release_sd();
            else schedule_release();
        }
        return true;
    }
}
}
