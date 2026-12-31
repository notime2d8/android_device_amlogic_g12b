#include <linux/uinput.h>
#include <linux/input.h>
#include <fcntl.h>
#include <unistd.h>
#include <iostream>
#include <cmath>
#include <thread>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <poll.h>
#include <dirent.h>
#include <string>
#include <sys/ioctl.h>
#include <sys/system_properties.h>

// The joypad's /dev/input/eventN number changes from boot to boot, so find it
// by name instead of hard-coding a node. RGB10 Max 3 Pro: the odroid-gou-joypad
// driver registers "GO-Ultra Gamepad" (joypad-name in the DT). persist.sys.max3pro.joymouse.device overrides it.
const char* JOY_NAME_DEFAULT = "GO-Ultra Gamepad";
const char* PROP_JOY_NAME = "persist.sys.max3pro.joymouse.device";
const int JOY_RETRY_MS = 500;

// Full stick deflection in raw units, read from the device (EVIOCGABS) when it
// is opened.
std::atomic<int> maxStick(3600);

// Right-stick axes. odroid-gou-joypad reports the right stick on ABS_Z/ABS_RZ
// (Android's AXIS_Z/AXIS_RZ); other pads use ABS_RX/ABS_RY. Picked per device
// in openJoystick().
std::atomic<int> rightXCode(ABS_Z);
std::atomic<int> rightYCode(ABS_RZ);

// Settings, re-read every SETTINGS_RELOAD_MS (set with setprop or a settings app):
//   persist.sys.max3pro.joymouse.enabled   0/1   (default 1) L3+R3 toggle allowed
//   persist.sys.max3pro.joymouse.speed     1-10  (default 4) max pixels per poll
//   persist.sys.max3pro.joymouse.deadzone  5-50  (default 28) % of stick travel
const char* PROP_ENABLED  = "persist.sys.max3pro.joymouse.enabled";
const char* PROP_SPEED    = "persist.sys.max3pro.joymouse.speed";
const char* PROP_DEADZONE = "persist.sys.max3pro.joymouse.deadzone";
const int SETTINGS_RELOAD_MS = 500;

struct MouseSettings {
    bool enabled = true;
    int maxMove = 4;        // max pixels per poll
    int deadzone = 500;     // raw stick units
};

const int POLL_INTERVAL_MS = 8;
const int R3_KEY_CODE = 318;
const int L3_KEY_CODE = 317;
const int R1_KEY_CODE = 311;
const int L1_KEY_CODE = 310;
const int R2_KEY_CODE = 313;
const int LONGPRESS_MS = 300;

std::atomic<int> rx(0), ry(0);
std::atomic<bool> running(true), mouseMode(false);
std::atomic<bool> r1Pressed(false), l1Pressed(false), r3Pressed(false), l3Pressed(false), r2Pressed(false);

// Modern Linux kernel fills input_event timestamps automatically when emitted from userspace.
void emitEvent(int fd, uint16_t type, uint16_t code, int32_t value) {
    struct input_event ev{};
    ev.type = type;
    ev.code = code;
    ev.value = value;
    write(fd, &ev, sizeof(ev));
}

static int propInt(const char* name, int def, int lo, int hi) {
    char value[PROP_VALUE_MAX] = {};
    if (__system_property_get(name, value) <= 0)
        return def;
    char* end = nullptr;
    long v = strtol(value, &end, 10);
    if (end == value)
        return def;
    return static_cast<int>(std::clamp<long>(v, lo, hi));
}

static MouseSettings loadSettings() {
    MouseSettings s;
    s.enabled = propInt(PROP_ENABLED, 1, 0, 1) != 0;
    s.maxMove = propInt(PROP_SPEED, 4, 1, 10);
    s.deadzone = propInt(PROP_DEADZONE, 28, 5, 50) * maxStick.load() / 100;
    return s;
}

// Name of the joypad to follow (property override or the built-in default)
static std::string joyName() {
    char value[PROP_VALUE_MAX] = {};
    if (__system_property_get(PROP_JOY_NAME, value) > 0)
        return value;
    return JOY_NAME_DEFAULT;
}

// Some boards report the right stick's Y axis upside down. Set
// persist.sys.max3pro.joymouse.invert_ry=1 to flip it.
bool detectInvertRY() {
    return propInt("persist.sys.max3pro.joymouse.invert_ry", 0, 0, 1) != 0;
}

int stickToSpeed(int val, int deadzone, int maxMove) {
    int absVal = std::abs(val);
    if (absVal <= deadzone)
        return 0;

    int sign = (val >= 0) ? 1 : -1;
    int adj = absVal - deadzone;
    int maxAdj = maxStick.load(std::memory_order_relaxed) - deadzone;

    // Prevent potential division by zero
    if (maxAdj <= 0)
        return sign * maxMove;

    float norm = std::min(1.0f, static_cast<float>(adj) / maxAdj);
    float speed;

    if (norm < 0.9f)
        speed = norm * maxMove * 0.5f;
    else
        speed = maxMove;

    int result = static_cast<int>(speed) * sign;
    if (result == 0)
        result = sign;

    return result;
}

// Returns an O_NONBLOCK fd for the input device named joyName(), or -1.
static int openJoystick() {
    const std::string wanted = joyName();
    DIR* dir = opendir("/dev/input");
    if (!dir)
        return -1;

    int found = -1;
    struct dirent* de;
    while ((de = readdir(dir)) != nullptr) {
        if (strncmp(de->d_name, "event", 5) != 0)
            continue;
        std::string path = std::string("/dev/input/") + de->d_name;
        int fd = open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0)
            continue;
        char name[256] = {};
        if (ioctl(fd, EVIOCGNAME(sizeof(name) - 1), name) >= 0 &&
            wanted == name) {
            // Which axes carry the right stick: Z/RZ if the device has them,
            // else RX/RY. Use the stick's real range for scaling.
            struct input_absinfo abs{};
            int xCode = ABS_Z, yCode = ABS_RZ;
            if (!(ioctl(fd, EVIOCGABS(ABS_Z), &abs) == 0 && abs.maximum > 0)) {
                xCode = ABS_RX;
                yCode = ABS_RY;
            }
            rightXCode.store(xCode, std::memory_order_relaxed);
            rightYCode.store(yCode, std::memory_order_relaxed);
            if (ioctl(fd, EVIOCGABS(xCode), &abs) == 0 && abs.maximum > 0)
                maxStick.store(abs.maximum, std::memory_order_relaxed);
            found = fd;
            break;
        }
        close(fd);
    }
    closedir(dir);
    return found;
}

void readJoystick() {
    int joy_fd = -1;
    struct input_event ev;

    while (running.load(std::memory_order_relaxed)) {
        // Wait for the joypad to appear (or reappear) instead of exiting.
        if (joy_fd < 0) {
            joy_fd = openJoystick();
            if (joy_fd < 0) {
                std::this_thread::sleep_for(std::chrono::milliseconds(JOY_RETRY_MS));
                continue;
            }
        }

        struct pollfd pfd{ joy_fd, POLLIN, 0 };
        // Timeout every 50ms to evaluate the 'running' flag safely
        int ret = poll(&pfd, 1, 50);
        if (ret > 0 && (pfd.revents & (POLLERR | POLLHUP | POLLNVAL))) {
            close(joy_fd);
            joy_fd = -1;
            continue;
        }
        if (ret > 0 && (pfd.revents & POLLIN)) {
            while (read(joy_fd, &ev, sizeof(ev)) == sizeof(ev)) {
                if (ev.type == EV_ABS) {
                    if (ev.code == rightXCode.load(std::memory_order_relaxed))
                        rx.store(ev.value, std::memory_order_relaxed);
                    if (ev.code == rightYCode.load(std::memory_order_relaxed))
                        ry.store(ev.value, std::memory_order_relaxed);
                }
                else if (ev.type == EV_KEY) {
                    if (ev.code == R3_KEY_CODE) r3Pressed.store(ev.value, std::memory_order_relaxed);
                    if (ev.code == L3_KEY_CODE) l3Pressed.store(ev.value, std::memory_order_relaxed);
                    if (ev.code == R1_KEY_CODE) r1Pressed.store(ev.value, std::memory_order_relaxed);
                    if (ev.code == L1_KEY_CODE) l1Pressed.store(ev.value, std::memory_order_relaxed);
                    if (ev.code == R2_KEY_CODE) r2Pressed.store(ev.value, std::memory_order_relaxed);
                }
            }
        }
    }

    if (joy_fd >= 0)
        close(joy_fd);
}

int main() {
    // Cache system property check once on startup instead of inside main loop
    const bool invertRY = detectInvertRY();

    std::thread joyThread(readJoystick);

    int uinput_fd = open("/dev/uinput", O_WRONLY | O_NONBLOCK);
    if (uinput_fd < 0) {
        perror("Failed to open uinput");
        running.store(false, std::memory_order_relaxed);
        joyThread.join();
        return 1;
    }

    ioctl(uinput_fd, UI_SET_EVBIT, EV_REL);
    ioctl(uinput_fd, UI_SET_RELBIT, REL_X);
    ioctl(uinput_fd, UI_SET_RELBIT, REL_Y);

    ioctl(uinput_fd, UI_SET_EVBIT, EV_KEY);
    ioctl(uinput_fd, UI_SET_KEYBIT, BTN_LEFT);

    ioctl(uinput_fd, UI_SET_EVBIT, EV_KEY);
    ioctl(uinput_fd, UI_SET_KEYBIT, BTN_RIGHT);

    ioctl(uinput_fd, UI_SET_EVBIT, EV_KEY);
    ioctl(uinput_fd, UI_SET_KEYBIT, BTN_MIDDLE);

    struct uinput_user_dev uidev{};
    snprintf(uidev.name, UINPUT_MAX_NAME_SIZE, "steamdeck_joymouse");

    uidev.id.bustype = BUS_USB;
    uidev.id.vendor  = 0x46D;
    uidev.id.product = 0xC510;
    uidev.id.version = 1;

    write(uinput_fd, &uidev, sizeof(uidev));
    ioctl(uinput_fd, UI_DEV_CREATE);

    bool lastR3 = false;
    bool lastL3 = false;
    bool lastR1 = false;
    bool lastL1 = false;
    bool lastR2 = false;
    bool longpressHandled = false;
    
    bool lastBtnStatel = false;
    bool lastBtnStateR = false;
    bool lastBtnStateM = false;

    auto pressStart = std::chrono::steady_clock::now();

    MouseSettings settings = loadSettings();
    auto settingsLoaded = std::chrono::steady_clock::now();

    float smoothX = 0;
    float smoothY = 0;

    while (running.load(std::memory_order_relaxed)) {

        auto loopNow = std::chrono::steady_clock::now();
        if (std::chrono::duration_cast<std::chrono::milliseconds>(loopNow - settingsLoaded)
                .count() >= SETTINGS_RELOAD_MS) {
            settings = loadSettings();
            settingsLoaded = loopNow;
        }

        // Turned off in settings: leave mouse mode and release any held buttons.
        if (!settings.enabled && mouseMode.load(std::memory_order_relaxed)) {
            mouseMode.store(false, std::memory_order_relaxed);
            if (lastBtnStatel) emitEvent(uinput_fd, EV_KEY, BTN_LEFT, 0);
            if (lastBtnStateR) emitEvent(uinput_fd, EV_KEY, BTN_RIGHT, 0);
            if (lastBtnStateM) emitEvent(uinput_fd, EV_KEY, BTN_MIDDLE, 0);
            emitEvent(uinput_fd, EV_SYN, SYN_REPORT, 0);
            lastBtnStatel = lastBtnStateR = lastBtnStateM = false;
            smoothX = smoothY = 0;
        }

        bool curR3 = r3Pressed.load(std::memory_order_relaxed);
        bool curL3 = l3Pressed.load(std::memory_order_relaxed);
        bool curR1 = r1Pressed.load(std::memory_order_relaxed);
        bool curL1 = l1Pressed.load(std::memory_order_relaxed);
        bool curR2 = r2Pressed.load(std::memory_order_relaxed);

        // Detect simultaneous press start
        if (curR3 && curL3 && !(lastR3 && lastL3)) {
            pressStart = std::chrono::steady_clock::now();
            longpressHandled = false;
        }

        // Long press toggle for simultaneous R3+L3
        if (settings.enabled && curR3 && curL3 && !longpressHandled) {
            auto now = std::chrono::steady_clock::now();
            auto held = std::chrono::duration_cast<std::chrono::milliseconds>(now - pressStart).count();

            if (held >= LONGPRESS_MS) {
                bool currentMode = mouseMode.load(std::memory_order_relaxed);
                mouseMode.store(!currentMode, std::memory_order_relaxed);
                longpressHandled = true;
            }
        }

        lastR3 = curR3;
        lastL3 = curL3;
        lastR1 = curR1;
        lastL1 = curL1;
        lastR2 = curR2;

        if (mouseMode.load(std::memory_order_relaxed)) {

            int mx = stickToSpeed(rx.load(std::memory_order_relaxed), settings.deadzone,
                                  settings.maxMove);

            int my = stickToSpeed(ry.load(std::memory_order_relaxed), settings.deadzone,
                                  settings.maxMove);
            if (invertRY) {
                my = -my;
            }

            // Smoothing filter for ADC jitter
            smoothX = smoothX * 0.6f + mx * 0.4f;
            smoothY = smoothY * 0.6f + my * 0.4f;

            mx = static_cast<int>(smoothX);
            my = static_cast<int>(smoothY);

            bool btnLeft  = curL1 || curL3;
            bool btnRight = curR1 || curR3;
            bool btnMid   = curR2;

            if (btnLeft != lastBtnStatel) {
                emitEvent(uinput_fd, EV_KEY, BTN_LEFT, btnLeft ? 1 : 0);
                emitEvent(uinput_fd, EV_SYN, SYN_REPORT, 0);
                lastBtnStatel = btnLeft;
            }

            if (btnRight != lastBtnStateR) {
                emitEvent(uinput_fd, EV_KEY, BTN_RIGHT, btnRight ? 1 : 0);
                emitEvent(uinput_fd, EV_SYN, SYN_REPORT, 0);
                lastBtnStateR = btnRight;
            }

            if (btnMid != lastBtnStateM) {
                emitEvent(uinput_fd, EV_KEY, BTN_MIDDLE, btnMid ? 1 : 0);
                emitEvent(uinput_fd, EV_SYN, SYN_REPORT, 0);
                lastBtnStateM = btnMid;
            }

            if (mx || my) {
                emitEvent(uinput_fd, EV_REL, REL_X, mx);
                emitEvent(uinput_fd, EV_REL, REL_Y, my);
                emitEvent(uinput_fd, EV_SYN, SYN_REPORT, 0);
            }
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(POLL_INTERVAL_MS));
    }

    ioctl(uinput_fd, UI_DEV_DESTROY);
    close(uinput_fd);

    running.store(false, std::memory_order_relaxed);
    joyThread.join();

    return 0;
}
