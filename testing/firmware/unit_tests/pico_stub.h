// Minimal Pico SDK stand-in for compiling the decoder sources on a PC.
// Hardware calls do nothing unless a test needs to observe or control them.
#pragma once
#include <math.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define LOGLEVEL 0
#define LOG_WAIT 0
#define FLASH_SECTOR_SIZE 4096u
#define FLASH_PAGE_SIZE 256u
#define XIP_BASE 0x10000000u
#include "RP2040-Decoder-board-Legacy.h"

#define __unused __attribute__((unused))
typedef unsigned int uint;
typedef uint64_t absolute_time_t;
struct repeating_timer { int unused; };
typedef struct repeating_timer repeating_timer_t;
typedef bool (*repeating_timer_callback_t)(repeating_timer_t *);

enum { PICO_OK = 0, PICO_ERROR_TIMEOUT = -1 };
enum { GPIO_IN = 0, GPIO_OUT = 1, GPIO_FUNC_PWM = 4 };
enum { GPIO_IRQ_EDGE_FALL = 4, GPIO_IRQ_EDGE_RISE = 8 };
enum { IO_IRQ_BANK0 = 13, HARDFAULT_EXCEPTION = -13 };

// Observed and controlled by tests
static uint16_t stub_pwm_level[32];
static uint32_t stub_gpio_output;       // one bit per GPIO
static uint16_t stub_pwm_wrap[8];
static uint8_t stub_pwm_divider[8];
static int stub_gpio_function[32];
static uint16_t stub_adc_value;
static uint32_t stub_clock_hz = 125000000;
static unsigned stub_pwm_pulses[32];    // times a nonzero level was set
static uint64_t stub_time_us;
static uint8_t *stub_flash_sector;      // CV sector, flash writes panic when unset
static unsigned stub_flash_writes;

static inline void pwm_set_gpio_level(uint gpio, uint16_t level) {
    stub_pwm_level[gpio] = level;
    if (level) stub_pwm_pulses[gpio]++;
}
static uint stub_adc_channel;
static uint16_t (*stub_adc)(void);      // replaces stub_adc_value when set
static inline uint16_t adc_fifo_get_blocking(void) { return stub_adc ? stub_adc() : stub_adc_value; }

static inline absolute_time_t get_absolute_time(void) { return stub_time_us; }
static inline int64_t absolute_time_diff_us(absolute_time_t a, absolute_time_t b) { return (int64_t)(b - a); }
static inline uint32_t to_ms_since_boot(absolute_time_t t) { return (uint32_t)(t / 1000); }
enum { clk_sys = 5 };
static inline uint32_t clock_get_hz(uint clock) { return clock == clk_sys ? stub_clock_hz : 0; }
static inline void set_sys_clock_48mhz(void) { stub_clock_hz = 48000000; }
static inline uint get_core_num(void) { return 0; }
static inline uint32_t save_and_disable_interrupts(void) { return 0; }
static inline void restore_interrupts(uint32_t status) { (void)status; }
static inline void busy_wait_ms(uint32_t ms) { stub_time_us += ms * 1000ull; }
static inline void busy_wait_us(uint64_t us) { stub_time_us += us; }
static inline int getchar_timeout_us(uint32_t us) { (void)us; return PICO_ERROR_TIMEOUT; }
static inline bool add_repeating_timer_ms(int32_t ms, repeating_timer_callback_t callback, void *data,
                                          repeating_timer_t *out) {
    (void)ms; (void)callback; (void)data; (void)out;
    return true;
}
static inline void panic(const char *message, ...) { fprintf(stderr, "panic: %s\n", message); abort(); }

static inline void gpio_init(uint gpio) { (void)gpio; }
static inline void gpio_init_mask(uint32_t mask) { (void)mask; }
static inline void gpio_pull_up(uint gpio) { (void)gpio; }
static inline void gpio_put(uint gpio, bool value) { (void)gpio; (void)value; }
static inline void gpio_put_masked(uint32_t mask, uint32_t value) {
    stub_gpio_output = (stub_gpio_output & ~mask) | (value & mask);
}
static inline void gpio_set_dir(uint gpio, bool out) { (void)gpio; (void)out; }
static inline void gpio_set_dir_out_masked(uint32_t mask) { (void)mask; }
static inline void gpio_set_function(uint gpio, int function) { stub_gpio_function[gpio] = function; }
static inline void gpio_set_irq_callback(void (*callback)(uint, uint32_t)) { (void)callback; }
static inline void gpio_set_irq_enabled(uint gpio, uint32_t events, bool enabled) {
    (void)gpio; (void)events; (void)enabled;
}
static inline void irq_set_enabled(uint irq, bool enabled) { (void)irq; (void)enabled; }
static inline void exception_set_exclusive_handler(int exception, void (*handler)(void)) {
    (void)exception; (void)handler;
}

static inline uint pwm_gpio_to_slice_num(uint gpio) { return (gpio >> 1) & 7; }
static inline uint pwm_gpio_to_channel(uint gpio) { return gpio & 1; }
static inline void pwm_set_clkdiv_int_frac(uint slice, uint8_t integer, uint8_t fraction) {
    stub_pwm_divider[slice] = integer; (void)fraction;
}
// A new PWM level only takes effect when the running period ends, which sets the interrupt flag of the slice.
typedef struct { uint32_t intr; } pwm_hw_t;
static uint64_t stub_pwm_remaining_us;  // time until the running period ends
static uint64_t stub_pwm_period_end;
static inline void pwm_clear_irq(uint slice) { (void)slice; stub_pwm_period_end = stub_time_us + stub_pwm_remaining_us; }
static inline pwm_hw_t *stub_pwm_hw(void) {
    static pwm_hw_t hw;
    hw.intr = (stub_time_us >= stub_pwm_period_end) ? 0xff : 0;
    if (!hw.intr) stub_time_us++;
    return &hw;
}
#define pwm_hw stub_pwm_hw()
static inline void pwm_set_enabled(uint slice, bool enabled) { (void)slice; (void)enabled; }
static inline void pwm_set_wrap(uint slice, uint16_t wrap) { stub_pwm_wrap[slice] = wrap; }

static inline void adc_init(void) {}
static inline void adc_fifo_drain(void) {}
static inline void adc_fifo_setup(bool a, bool b, uint16_t c, bool d, bool e) {
    (void)a; (void)b; (void)c; (void)d; (void)e;
}
static inline void adc_gpio_init(uint gpio) { (void)gpio; }
static inline void adc_run(bool run) { (void)run; }
static inline void adc_select_input(uint input) { stub_adc_channel = input; }

// Only the CV sector is simulated. Any other flash access must fail loudly.
static inline void flash_do_cmd(const uint8_t *tx, uint8_t *rx, size_t count) {
    (void)tx; (void)rx; (void)count;
    panic("unexpected flash command");
}
static bool stub_flash_erased;             // erased, but not programmed yet
static inline void flash_range_erase(uint32_t offset, size_t count) {
    if (!stub_flash_sector || offset != FLASH_TARGET_OFFSET || count != FLASH_SECTOR_SIZE)
        panic("unexpected flash erase");
    memset(stub_flash_sector, 0xFF, count);
    stub_flash_erased = true;
    stub_time_us += 45000;
}
static inline void flash_range_program(uint32_t offset, const uint8_t *data, size_t count) {
    if (!stub_flash_sector || offset != FLASH_TARGET_OFFSET || count > FLASH_SECTOR_SIZE)
        panic("unexpected flash program");
    for (size_t i = 0; i < count; i++) stub_flash_sector[i] &= data[i];
    stub_flash_writes++;
    stub_flash_erased = false;
}
static inline int flash_safe_execute(void (*function)(void *), void *data, uint32_t timeout) {
    (void)timeout;
    function(data);
    if (stub_flash_erased) panic("core1 continues while the CVs are erased");
    return PICO_OK;
}
static inline bool flash_safe_execute_core_init(void) { return true; }

static inline void multicore_launch_core1(void (*entry)(void)) { (void)entry; }
static inline bool watchdog_caused_reboot(void) { return false; }
static void (*stub_startup_done)(void);   // called when main() enables the watchdog, before its endless loop
static inline void watchdog_enable(uint32_t ms, bool pause) {
    (void)ms; (void)pause;
    if (stub_startup_done) stub_startup_done();
}
static inline void watchdog_reboot(uint32_t pc, uint32_t sp, uint32_t ms) { (void)pc; (void)sp; (void)ms; }
static int stub_watchdog_updates;
static void (*stub_watchdog_updated)(void);
static inline void watchdog_update(void) {
    stub_watchdog_updates++;
    if (stub_watchdog_updated) stub_watchdog_updated();
}
// Runs whenever a core has nothing to do, lets a test act as the other core or as an interrupt.
static void (*stub_idle)(void);
static inline void tight_loop_contents(void) { if (stub_idle) stub_idle(); }
static inline void __wfe(void) { if (stub_idle) stub_idle(); }
static int stub_wake_ups;
static inline void __sev(void) { stub_wake_ups++; }
