#include "platform/config.h"

#include <cstdlib>
#include <fstream>
#include <sstream>

namespace osaka::platform {

namespace {

bool is_ascii_digit(uint8_t b) {
    return b >= '0' && b <= '9';
}

// Original Shift-JIS (CP932) comment header on line 0 from CfgFile_Save (VA 0x00506EFC).
constexpr uint8_t kLine0ShiftJis[] = {
    '/', '/', ' ', 'S', 'h', 'a', 'd', 'e', 'r', 'M', 'o', 'd', 'e', '(', '0', ':',
    0x83, 0x6E, 0x81, 0x5B, 0x83, 0x68, 0x83, 0x45, 0x83, 0x46, 0x83, 0x41, 0x82, 0xAA,
    0x97, 0x98, 0x97, 0x70, 0x89, 0xC2, 0x94, 0x5C, 0x82, 0xC5, 0x82, 0xA0, 0x82, 0xEA,
    0x82, 0xCE, 0x97, 0x98, 0x97, 0x70, 0x82, 0xB7, 0x82, 0xE9, ' ', '1', ':',
    0x8F, 0xED, 0x82, 0xC9, 0x83, 0x5C, 0x83, 0x74, 0x83, 0x67, 0x83, 0x45, 0x83, 0x46,
    0x83, 0x41, 0x8E, 0xC0, 0x8D, 0x73, ')', '\r', '\n',
};

void append_str(std::vector<uint8_t>& out, const char* s) {
    while (*s != '\0') {
        out.push_back(static_cast<uint8_t>(*s++));
    }
}

void append_int_crlf(std::vector<uint8_t>& out, int32_t value) {
    const std::string text = std::to_string(value);
    for (char c : text) {
        out.push_back(static_cast<uint8_t>(c));
    }
    out.push_back('\r');
    out.push_back('\n');
}

} // namespace

AppConfig AppConfig::defaults(int32_t screen_w, int32_t screen_h, bool default_clip_mode) {
    AppConfig cfg{};
    cfg.shader_mode = 0;
    cfg.window_config = 0;
    cfg.window_mode = default_clip_mode ? 0 : 1;
    cfg.topmost_mode = 0;
    cfg.fix_mode = 0;
    cfg.init_x = screen_w / 2;
    cfg.init_y = screen_h / 2;
    cfg.sound_mode = 1;
    cfg.camera_mode = 1;
    cfg.hirahira_mode = 1;
    cfg.clear_mode = 0;
    cfg.free_view_mode = 0;
    return cfg;
}

bool AppConfig::is_valid() const {
    return (shader_mode >= 0 && shader_mode <= 1) &&
           (window_config >= 0 && window_config <= 2) &&
           (window_mode >= 0 && window_mode <= 2) &&
           (topmost_mode >= 0 && topmost_mode <= 1) &&
           (fix_mode >= 0 && fix_mode <= 1) &&
           (sound_mode >= 0 && sound_mode <= 1) &&
           (camera_mode >= 0 && camera_mode <= 1) &&
           (hirahira_mode >= 0 && hirahira_mode <= 1) &&
           (clear_mode >= 0 && clear_mode <= 1) &&
           (free_view_mode >= 0 && free_view_mode <= 1);
}

int32_t AppConfig::window_width() const {
    // Matches Config_GetWidth (VA 0x0045A430).
    if (is_clipper_mode()) {
        switch (window_config) {
        case 2:
            return 1200;
        case 1:
            return 800;
        default:
            return 640;
        }
    }
    switch (window_config) {
    case 2:
        return 1280;
    case 1:
        return 800;
    default:
        return 640;
    }
}

int32_t AppConfig::window_height() const {
    // Matches Config_GetHeight (VA 0x0045A480).
    if (is_clipper_mode()) {
        switch (window_config) {
        case 2:
            return 1200;
        case 1:
            return 800;
        default:
            return 640;
        }
    }
    switch (window_config) {
    case 2:
        return 1024;
    case 1:
        return 600;
    default:
        return 480;
    }
}

bool parse_cfg_bytes(std::span<const uint8_t> bytes,
                     AppConfig& out_cfg,
                     std::string* error_out) {
    AppConfig parsed{};
    int32_t* const fields[12] = {
        &parsed.shader_mode,
        &parsed.window_config,
        &parsed.window_mode,
        &parsed.topmost_mode,
        &parsed.fix_mode,
        &parsed.init_x,
        &parsed.init_y,
        &parsed.sound_mode,
        &parsed.camera_mode,
        &parsed.hirahira_mode,
        &parsed.clear_mode,
        &parsed.free_view_mode, // optional 12th parameter (absent in original files)
    };

    size_t field_idx = 0;
    size_t pos = 0;
    while (pos < bytes.size() && field_idx < 12u) {
        size_t line_end = pos;
        while (line_end < bytes.size() && bytes[line_end] != '\n') {
            ++line_end;
        }
        const size_t line_len = line_end - pos;

        // Matches CfgFile_Load (VA 0x00415A00): skip lines beginning with "//".
        const bool is_comment = (line_len >= 2u && bytes[pos] == '/' && bytes[pos + 1u] == '/');
        if (!is_comment) {
            for (size_t i = pos; i < line_end; ++i) {
                const uint8_t b = bytes[i];
                const bool is_neg =
                    (b == '-' && i + 1u < line_end && is_ascii_digit(bytes[i + 1u]));
                if (is_ascii_digit(b) || is_neg) {
                    std::string num_str;
                    size_t j = i;
                    if (is_neg) {
                        num_str.push_back('-');
                        ++j;
                    }
                    while (j < line_end && is_ascii_digit(bytes[j])) {
                        num_str.push_back(static_cast<char>(bytes[j]));
                        ++j;
                    }
                    *fields[field_idx] = static_cast<int32_t>(std::strtol(num_str.c_str(), nullptr, 10));
                    ++field_idx;
                    break;
                }
            }
        }

        pos = (line_end < bytes.size()) ? (line_end + 1u) : bytes.size();
    }

    if (field_idx != 11u && field_idx != 12u) {
        if (error_out) {
            *error_out = "Incomplete tsu_han.cfg: parsed " + std::to_string(field_idx) +
                         " of 11 parameters";
        }
        return false;
    }

    if (!parsed.is_valid()) {
        if (error_out) {
            *error_out = "tsu_han.cfg contains out-of-range parameter values";
        }
        return false;
    }

    out_cfg = parsed;
    return true;
}

bool load_cfg_file(const std::filesystem::path& path,
                   AppConfig& out_cfg,
                   std::string* error_out) {
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) {
        if (error_out) {
            *error_out = "Failed to open config file: " + path.string();
        }
        return false;
    }
    const std::vector<uint8_t> data((std::istreambuf_iterator<char>(ifs)),
                                    std::istreambuf_iterator<char>());
    return parse_cfg_bytes(data, out_cfg, error_out);
}

std::vector<uint8_t> serialize_cfg_bytes(const AppConfig& cfg) {
    std::vector<uint8_t> out;
    out.reserve(512);

    out.insert(out.end(), std::begin(kLine0ShiftJis), std::end(kLine0ShiftJis));
    append_int_crlf(out, cfg.shader_mode);

    append_str(out, "// WindowConfig(0:640x640 1:800x800 2:1200x1200)\r\n");
    append_int_crlf(out, cfg.window_config);

    append_str(out, "// WindowMode(0:Window&Clip 1:Window 2:Fullscreen)\r\n");
    append_int_crlf(out, cfg.window_mode);

    append_str(out, "// TopmostMode(0:Not topmost 1:Topmost)\r\n");
    append_int_crlf(out, cfg.topmost_mode);

    append_str(out, "// FixMode(0:Not fix 1:Fix)\r\n");
    append_int_crlf(out, cfg.fix_mode);

    append_str(out, "// InitX\r\n");
    append_int_crlf(out, cfg.init_x);

    append_str(out, "// InitY\r\n");
    append_int_crlf(out, cfg.init_y);

    append_str(out, "// SoundMode(0:Off 1:On)\r\n");
    append_int_crlf(out, cfg.sound_mode);

    append_str(out, "// CameraMode(0:Manual 1:Auto)\r\n");
    append_int_crlf(out, cfg.camera_mode);

    append_str(out, "// HirahiraMode(0:Off 1:On)\r\n");
    append_int_crlf(out, cfg.hirahira_mode);

    append_str(out, "// ClearMode(0:Not clear data 1:Clear data)\r\n");
    append_int_crlf(out, cfg.clear_mode);

    if (cfg.free_view_mode != 0) {
        append_str(out, "// FreeViewMode(0:Off 1:On)\r\n");
        append_int_crlf(out, cfg.free_view_mode);
    }

    return out;
}

bool save_cfg_file(const std::filesystem::path& path,
                   const AppConfig& cfg,
                   std::string* error_out) {
    if (!cfg.is_valid()) {
        if (error_out) {
            *error_out = "Refusing to save invalid AppConfig";
        }
        return false;
    }
    const auto bytes = serialize_cfg_bytes(cfg);
    std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
    if (!ofs) {
        if (error_out) {
            *error_out = "Failed to open config file for writing: " + path.string();
        }
        return false;
    }
    ofs.write(reinterpret_cast<const char*>(bytes.data()),
              static_cast<std::streamsize>(bytes.size()));
    if (!ofs.good()) {
        if (error_out) {
            *error_out = "Write failed for config file: " + path.string();
        }
        return false;
    }
    return true;
}

} // namespace osaka::platform
