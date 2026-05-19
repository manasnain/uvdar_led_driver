#include "led_driver.hpp"

#include <cstdio>
#include <cstring>
#include <cerrno>
#include <unistd.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <linux/gpio.h>
#include <linux/i2c-dev.h>

// ═══════════════════════════════════════════════════════════
//  MCP4706 – 8-bit DAC
// ═══════════════════════════════════════════════════════════

MCP4706::MCP4706(uint8_t addr)
    : addr_(addr) {}

MCP4706::~MCP4706() { close(); }

bool MCP4706::open(const char* path) {
    close();
    fd_ = ::open(path, O_RDWR);
    if (fd_ < 0) {
        std::perror("MCP4706: open");
        return false;
    }
    if (ioctl(fd_, I2C_SLAVE, addr_) < 0) {
        std::perror("MCP4706: ioctl I2C_SLAVE");
        ::close(fd_);
        fd_ = -1;
        return false;
    }
    return true;
}

void MCP4706::close() {
    if (fd_ >= 0) {
        ::close(fd_);
        fd_ = -1;
    }
}

bool MCP4706::write(uint8_t value) {
    uint8_t buf[2] = {0x00, value};
    if (::write(fd_, buf, 2) != 2) {
        std::perror("MCP4706: write");
        return false;
    }
    return true;
}

// ═══════════════════════════════════════════════════════════
//  LEDChannel – single GPIO with blink-thread
// ═══════════════════════════════════════════════════════════

LEDChannel::LEDChannel(int gpio, int chip_num)
    : gpio_(gpio), chip_num_(chip_num) {}

LEDChannel::~LEDChannel() { release(); }

bool LEDChannel::gpio_init() {
    char chip_path[64];
    std::snprintf(chip_path, sizeof(chip_path),
                  "/dev/gpiochip%d", chip_num_);

    int chip_fd = ::open(chip_path, O_RDWR);
    if (chip_fd < 0) {
        std::fprintf(stderr, "LEDChannel: cannot open %s: %s\n",
                     chip_path, std::strerror(errno));
        return false;
    }

    struct gpio_v2_line_request req = {};
    req.offsets[0] = static_cast<__u32>(gpio_);
    req.num_lines  = 1;
    req.config.flags = GPIO_V2_LINE_FLAG_OUTPUT;
    std::strncpy(req.consumer, "led-driver", sizeof(req.consumer) - 1);

    if (ioctl(chip_fd, GPIO_V2_GET_LINE_IOCTL, &req) < 0) {
        std::fprintf(stderr, "LEDChannel: GPIO_V2_GET_LINE_IOCTL "
                             "(gpio%d): %s\n",
                     gpio_, std::strerror(errno));
        ::close(chip_fd);
        return false;
    }

    line_fd_ = req.fd;      // take ownership of the line fd
    ::close(chip_fd);       // chip fd no longer needed

    gpio_set(false);         // start in OFF state
    return true;
}

void LEDChannel::gpio_release() {
    if (line_fd_ >= 0) {
        gpio_set(false);
        ::close(line_fd_);
        line_fd_ = -1;
    }
}

void LEDChannel::gpio_set(bool value) {
    if (line_fd_ < 0) return;
    struct gpio_v2_line_values vals = {};
    vals.mask = 1;
    vals.bits = value ? 1 : 0;
    ioctl(line_fd_, GPIO_V2_LINE_SET_VALUES_IOCTL, &vals);
}

bool LEDChannel::init() {
    release();
    if (!gpio_init()) return false;
    running_ = true;
    thread_ = std::thread(&LEDChannel::loop, this);
    return true;
}

void LEDChannel::release() {
    running_ = false;
    if (thread_.joinable())
        thread_.join();
    gpio_release();
}

void LEDChannel::on()  { mode_.store(1); }
void LEDChannel::off() { mode_.store(0); }

void LEDChannel::blink(int on_ms, int off_ms) {
    on_ms_.store(on_ms > 0 ? on_ms : 500);
    off_ms_.store(off_ms > 0 ? off_ms : 500);
    mode_.store(2);
}

void LEDChannel::loop() {
    while (running_.load()) {
        int m = mode_.load();

        switch (m) {
        case 0:                     // steady OFF
            gpio_set(false);
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
            break;

        case 1:                     // steady ON
            gpio_set(true);
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
            break;

        case 2: {                   // BLINK pattern
            gpio_set(true);
            int on   = on_ms_.load();
            int off  = off_ms_.load();
            auto deadline = std::chrono::steady_clock::now()
                          + std::chrono::milliseconds(on);
            while (running_.load() && mode_.load() == 2
                   && std::chrono::steady_clock::now() < deadline)
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            if (!running_.load() || mode_.load() != 2)
                break;
            gpio_set(false);
            deadline = std::chrono::steady_clock::now()
                     + std::chrono::milliseconds(off);
            while (running_.load() && mode_.load() == 2
                   && std::chrono::steady_clock::now() < deadline)
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            break;
        }
        }
    }
    gpio_set(false);
}

// ═══════════════════════════════════════════════════════════
//  LEDDriver – high-level interface
// ═══════════════════════════════════════════════════════════

LEDDriver::LEDDriver(uint8_t dac_addr,
                      int gpio1, int gpio2,
                      int chip_num)
    : dac_(dac_addr)
    , ch1_(gpio1, chip_num)
    , ch2_(gpio2, chip_num) {}

bool LEDDriver::begin(const char* i2c_path) {
    if (!dac_.open(i2c_path)) {
        std::fprintf(stderr, "LEDDriver: DAC open failed on %s\n", i2c_path);
        return false;
    }
    if (!ch1_.init()) {
        std::fprintf(stderr, "LEDDriver: channel 1 init failed\n");
        end();
        return false;
    }
    if (!ch2_.init()) {
        std::fprintf(stderr, "LEDDriver: channel 2 init failed\n");
        end();
        return false;
    }
    return true;
}

void LEDDriver::end() {
    ch2_.release();
    ch1_.release();
    dac_.close();
}

bool LEDDriver::setCurrent(uint8_t value) {
    return dac_.write(value);
}

void LEDDriver::on(int ch) {
    (ch == 0 ? ch1_ : ch2_).on();
}

void LEDDriver::off(int ch) {
    (ch == 0 ? ch1_ : ch2_).off();
}

void LEDDriver::blink(int ch, int on_ms, int off_ms) {
    (ch == 0 ? ch1_ : ch2_).blink(on_ms, off_ms);
}

void LEDDriver::stopAll() {
    ch1_.off();
    ch2_.off();
}
