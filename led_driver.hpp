#pragma once

#include <cstdint>
#include <atomic>
#include <thread>
#include <chrono>

/// 8-bit I2C DAC (MCP4706A1T-E/CH, address 0x61) that sets the reference
/// current for the MAX20051 LED drivers. Both LED channels share the same DAC.
class MCP4706 {
    int fd_{-1};
    uint8_t addr_;
public:
    explicit MCP4706(uint8_t addr = 0x61);
    ~MCP4706();

    MCP4706(const MCP4706&) = delete;
    MCP4706& operator=(const MCP4706&) = delete;

    bool open(const char* path = "/dev/i2c-1");
    void close();
    bool write(uint8_t value); ///< 0–255 → 0–VREF voltage
};

/// One PWM-controlled LED channel (GPIO12 or GPIO13).
/// Uses the Linux GPIO v2 character-device uAPI directly (no libgpiod needed).
/// Runs a background thread for blink patterns.
class LEDChannel {
    int gpio_;
    int chip_num_;
    int line_fd_{-1};

    std::thread thread_;
    std::atomic<bool> running_{false};

    // 0 = steady OFF, 1 = steady ON, 2 = blinking
    std::atomic<int> mode_{0};
    std::atomic<int> on_ms_{500};
    std::atomic<int> off_ms_{500};

    void loop();
    void gpio_set(bool value);
    bool gpio_init();
    void gpio_release();

public:
    LEDChannel(int gpio, int chip_num = 0);
    ~LEDChannel();

    LEDChannel(const LEDChannel&) = delete;
    LEDChannel& operator=(const LEDChannel&) = delete;

    /// Request GPIO line and start the control thread.
    bool init();
    /// Stop thread and release GPIO line.
    void release();

    void on();
    void off();
    void blink(int on_ms, int off_ms);
};

/// High-level driver: MCP4706 DAC + 2 LED blink channels.
class LEDDriver {
    MCP4706 dac_;
    LEDChannel ch1_;
    LEDChannel ch2_;

public:
    LEDDriver(uint8_t dac_addr = 0x61,
              int gpio1 = 12, int gpio2 = 13,
              int chip_num = 0);

    bool begin(const char* i2c_path = "/dev/i2c-1");
    void end();

    bool setCurrent(uint8_t value);

    void on(int ch);                   ///< Steady on (ch 0 or 1)
    void off(int ch);                  ///< Steady off
    void blink(int ch, int on_ms, int off_ms); ///< Blink pattern
    void stopAll();
};
