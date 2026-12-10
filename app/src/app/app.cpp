/*
 * Dice roller application shell. Display/simulator setup is from M5Stack's CardputerZero
 * Template (MIT); input, entropy and the dice screen are this app's own.
 */

#include "app.h"

#include "dice_controller.h"
#include "dice_screen.h"
#include "lab_screen.h"
#include "entropy.h"
#include "logger.h"
#include "audio.h"
#include "presets.h"
#include "settings.h"
#include "raw_keys.h"
#include "theme.h"

#include <cstdlib>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>

#if USE_DESKTOP
#include "asset_manager.h"
#include "desktop_simulator_frame.h"
#include "screenshot_service.h"

#include <cstdlib>
#include <map>
#include <vector>
#else
#include "src/drivers/display/fb/lv_linux_fbdev.h"
#endif

#ifndef APP_FRAMEBUFFER_DEVICE
#define APP_FRAMEBUFFER_DEVICE "/dev/fb0"
#endif

namespace app {
namespace {

#if !USE_DESKTOP
// The internal LCD shows up as "panel-mipi-dbid" on the current image (fb_st7789v on older
// ones). Don't assume /dev/fb0: HDMI can take that slot.
std::string find_lcd_framebuffer() {
    std::ifstream f("/proc/fb");
    std::string line;
    while (std::getline(f, line)) {
        std::istringstream ss(line);
        int index = -1;
        std::string name;
        ss >> index >> name;
        if (index >= 0 && (name.find("panel-mipi-dbid") != std::string::npos ||
                           name.find("st7789") != std::string::npos)) {
            return "/dev/fb" + std::to_string(index);
        }
    }
    return APP_FRAMEBUFFER_DEVICE;
}

lv_display_t* init_device_display() {
    auto* display = lv_linux_fbdev_create();
    if (!display) return nullptr;
    const std::string fb = find_lcd_framebuffer();
    LOG_INFO("framebuffer: {}", fb);
    if (lv_linux_fbdev_set_file(display, fb.c_str()) != LV_RESULT_OK) {
        lv_display_delete(display);
        return nullptr;
    }
    return display;
}
#endif

#if USE_DESKTOP
// Desktop-only scripted input, for UI tests and Application Store screenshots:
//   DICE_SCRIPT="4 4 5 8 a ret w:900 shot h:8 f f r:8 w:200 shot quit"
// Tokens: a key name taps it; h:<key>/r:<key> hold/release; w:<ms> waits; shot saves a
// 320x170 PNG to $HOME/Pictures/Screenshots; quit exits.
class Script {
public:
    explicit Script(const char* text) {
        std::istringstream ss(text ? text : "");
        std::string tok;
        while (ss >> tok) steps_.push_back(tok);
        if (!steps_.empty()) timer_ = lv_timer_create(cb, 20, this);
    }
    bool quit() const { return quit_; }

private:
    static uint16_t code(const std::string& n) {
        namespace k = platform::keys;
        static const std::map<std::string, uint16_t> m = {
            {"1", k::k1}, {"2", k::k2}, {"3", k::k3}, {"4", k::k4}, {"5", k::k5}, {"6", k::k6},
            {"7", k::k7}, {"8", k::k8}, {"9", k::k9}, {"0", k::k0}, {"a", k::kA}, {"d", k::kD},
            {"e", k::kE}, {"p", k::kP}, {"f1", k::kF1}, {"f2", k::kF2}, {"volup", k::kVolumeUp}, {"voldown", k::kVolumeDown}, {"f", k::kF}, {"x", k::kX}, {"ret", k::kEnter}, {"spc", k::kSpace},
            {"bksp", k::kBackspace}, {"tab", k::kTab}, {"esc", k::kEsc}, {"shift", k::kLeftShift},
            {"shake", k::kSimShake}};
        auto it = m.find(n);
        if (it != m.end()) return it->second;
        // Any other single lowercase letter: its evdev code (for typing preset names).
        static const std::string rows[3] = {"qwertyuiop", "asdfghjkl", "zxcvbnm"};
        static const uint16_t base[3] = {16, 30, 44};
        if (n.size() == 1)
            for (int r = 0; r < 3; ++r)
                if (auto pos = rows[r].find(n[0]); pos != std::string::npos) return uint16_t(base[r] + pos);
        return 0;
    }
    static void cb(lv_timer_t* t) { static_cast<Script*>(lv_timer_get_user_data(t))->step(); }
    void step() {
        const uint32_t now = lv_tick_get();
        if (now < wait_until_ || index_ >= steps_.size()) return;
        const std::string tok = steps_[index_++];
        const uint64_t us = platform::keys::now_us();
        if (tok == "quit") {
            quit_ = true;
        } else if (tok == "shot") {
            auto r = platform::screenshot::capture_active_screen();
            LOG_INFO("script shot: {}", r.success ? r.path : r.error);
        } else if (tok.rfind("w:", 0) == 0) {
            wait_until_ = now + std::atoi(tok.c_str() + 2);
        } else if (tok.rfind("h:", 0) == 0 || tok.rfind("r:", 0) == 0) {
            if (auto c = code(tok.substr(2))) platform::keys::push({c, tok[0] == 'h', us});
            wait_until_ = now + 60;
        } else if (auto c = code(tok)) {
            platform::keys::push({c, true, us});
            platform::keys::push({c, false, us + 80000});
            wait_until_ = now + 120;
        } else {
            LOG_WARN("script: unknown token {}", tok);
        }
    }
    std::vector<std::string> steps_;
    size_t index_ = 0;
    uint32_t wait_until_ = 0;
    bool quit_ = false;
    lv_timer_t* timer_ = nullptr;
};
#endif

}  // namespace

int Application::run() {
    logger::Logger::init();
    logger::Logger::set_tag("dice");
    lv_init();

#if USE_DESKTOP
    AssetManager assets;  // simulator shell images
    DesktopSimulatorFrame simulator_frame(assets);
    auto* display = simulator_frame.display();
#else
    auto* display = init_device_display();
#endif
    if (!display) {
        LOG_ERROR("failed to initialize display");
        return 1;
    }
    view::apply_lvgl_theme(display, true, &lv_font_montserrat_12);
#if LV_USE_PERF_MONITOR
    lv_sysmon_hide_performance(display);  // P toggles it
#endif

    if (!platform::keys::init()) LOG_WARN("keyboard not found; only the desktop simulator can send keys");

    platform::Entropy entropy;
    entropy.start();
    LOG_INFO("IMU: {}", entropy.has_imu() ? "BMI270 found" : "none");

    dice::PresetStore presets;
    presets.load();
    LOG_INFO("presets: {} from {}", presets.items().size(), dice::PresetStore::default_path());
    dice::Settings settings = dice::Settings::load();
    LOG_INFO("audio: {}", platform::audio::init() ? "on" : "unavailable");
    DiceController controller(entropy, presets, settings);
    // DICE_LAB=1: the hidden 3D lab (one large d20) instead of the roller.
    const bool lab_mode = std::getenv("DICE_LAB") != nullptr;
    std::unique_ptr<view::DiceScreen> screen;
    std::unique_ptr<view::LabScreen> lab;
    if (lab_mode) lab = std::make_unique<view::LabScreen>(entropy);
    else screen = std::make_unique<view::DiceScreen>(controller);
#if USE_DESKTOP
    Script script(std::getenv("DICE_SCRIPT"));
#endif

    while (!controller.quit_requested() && !(lab && lab->quit_requested())
#if USE_DESKTOP
           && simulator_frame.process_events() && !script.quit()
#endif
    ) {
        lv_timer_handler();
        lv_delay_ms(5);
    }
    entropy.stop();
    platform::audio::shutdown();
    return 0;
}

}  // namespace app
