#include "led_driver.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <getopt.h>
#include <unistd.h>
#include <signal.h>

static volatile bool keep_running = true;
extern "C" void handle_signal(int) { keep_running = false; }

struct Options {
    int duration_sec   = 10;
    int dac_addr       = 0x61;
    const char* i2c    = "/dev/i2c-1";
    int gpio1          = 12;
    int gpio2          = 13;
    int chip_num       = 0;
    int dac_value      = 128;
    int blink1_on      = 500;
    int blink1_off     = 500;
    int blink2_on      = 200;
    int blink2_off     = 800;
    int steady         = -1;   // -1 = blink, 0=off, 1=on
};

static void usage(const char* prog) {
    fprintf(stderr,
        "Usage: %s [options]\n"
        "  -d <sec>     Duration in seconds (default 10)\n"
        "  -a <hex>     DAC I2C address (default 0x61)\n"
        "  -i <path>    I2C bus path (default /dev/i2c-1)\n"
        "  -c <num>     GPIO chip number (default 0)\n"
        "  -v <0-255>   DAC value / current level (default 128)\n"
        "  -1 <on,off>  Blink pattern for LED 1 (ms, default 500,500)\n"
        "  -2 <on,off>  Blink pattern for LED 2 (ms, default 200,800)\n"
        "  -s <0|1>     Steady mode: 0=off, 1=on (overrides blink)\n"
        "  -h           Show help\n",
        prog);
}

static int parse_pair(const char* arg, int& a, int& b) {
    char buf[64];
    strncpy(buf, arg, sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = 0;
    char* comma = strchr(buf, ',');
    if (!comma) return -1;
    *comma = 0;
    a = atoi(buf);
    b = atoi(comma + 1);
    return 0;
}

int main(int argc, char** argv) {
    Options opts;
    int opt;

    while ((opt = getopt(argc, argv, "d:a:i:c:v:1:2:s:h")) != -1) {
        switch (opt) {
        case 'd': opts.duration_sec = atoi(optarg);          break;
        case 'a': opts.dac_addr    = strtol(optarg,0,0);     break;
        case 'i': opts.i2c         = optarg;                  break;
        case 'c': opts.chip_num    = atoi(optarg);            break;
        case 'v': opts.dac_value   = atoi(optarg) & 0xFF;    break;
        case '1': parse_pair(optarg, opts.blink1_on, opts.blink1_off); break;
        case '2': parse_pair(optarg, opts.blink2_on, opts.blink2_off); break;
        case 's': opts.steady      = atoi(optarg) ? 1 : 0;   break;
        case 'h': default: usage(argv[0]); return 1;
        }
    }

    signal(SIGINT,  handle_signal);
    signal(SIGTERM, handle_signal);

    LEDDriver drv(static_cast<uint8_t>(opts.dac_addr),
                  opts.gpio1, opts.gpio2, opts.chip_num);

    if (!drv.begin(opts.i2c)) {
        fprintf(stderr, "Failed to initialise LED driver\n");
        return 1;
    }

    if (!drv.setCurrent(static_cast<uint8_t>(opts.dac_value)))
        fprintf(stderr, "Warning: DAC write failed\n");

    fprintf(stderr, "LED driver started:\n"
                    "  DAC addr=0x%02X value=%d i2c=%s\n"
                    "  LED1 GPIO=%d  LED2 GPIO=%d  chip=%d\n",
            opts.dac_addr, opts.dac_value, opts.i2c,
            opts.gpio1, opts.gpio2, opts.chip_num);

    if (opts.steady >= 0) {
        if (opts.steady) {
            drv.on(0);
            drv.on(1);
            drv.setCurrent(static_cast<uint8_t>(opts.dac_value));
            fprintf(stderr, "Steady ON  for %d s (DAC=%d)\n",
                    opts.duration_sec, opts.dac_value);
        } else {
            drv.off(0);
            drv.off(1);
            drv.setCurrent(0);
            fprintf(stderr, "Steady OFF for %d s\n", opts.duration_sec);
        }
    } else {
        fprintf(stderr, "Blinking for %d s:\n"
                        "  LED1: %dms on, %dms off\n"
                        "  LED2: %dms on, %dms off\n",
                opts.duration_sec,
                opts.blink1_on, opts.blink1_off,
                opts.blink2_on, opts.blink2_off);
        drv.blink(0, opts.blink1_on, opts.blink1_off);
        drv.blink(1, opts.blink2_on, opts.blink2_off);
    }

    // Run for the requested duration
    for (int i = 0; i < opts.duration_sec && keep_running; ++i)
        sleep(1);

    fprintf(stderr, "\nShutting down...\n");
    drv.stopAll();
    drv.end();
    fprintf(stderr, "Done.\n");
    return 0;
}
