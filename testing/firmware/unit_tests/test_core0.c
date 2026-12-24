// DCC packet handling in core0.c. Static functions are reached by inclusion.
#define main firmware_main
#include "core0.c"
#undef main
#include "shared.c"
#include "check.h"

void core1_entry(void) {}

static const speed_step_t RUNNING = SPEED_STEP_FORWARD_015;

static void setup(void) {
    CV_ARRAY_FLASH = CV_ARRAY_DEFAULT;  // short address 3
    speed_step_target = speed_step_target_prev = RUNNING;
}

static void setup_long(uint16_t address) {
    setup();
    CV_ARRAY_DEFAULT[28] |= 0x20;
    CV_ARRAY_DEFAULT[16] = 0xC0 | (address >> 8);
    CV_ARRAY_DEFAULT[17] = address & 0xFF;
}

// Takes bytes in transmission order and appends the checksum.
static void send(const uint8_t *bytes, size_t count) {
    dcc_packet_t packet = {.length = count + 1};
    uint8_t checksum = 0;
    for (size_t i = 0; i < count; i++) {
        packet.data[count - i] = bytes[i];
        checksum ^= bytes[i];
    }
    packet.data[0] = checksum;
    evaluate_packet(&packet);
}
#define SEND(...) send((const uint8_t[]){__VA_ARGS__}, sizeof((const uint8_t[]){__VA_ARGS__}))

// Maps F13 to GPIO 2 (PWM, level 100) in both directions so it can be observed.
static void map_f13(void) {
    memset(&CV_ARRAY_DEFAULT[256], 0, 256);
    CV_ARRAY_DEFAULT[111 + 3] = 1u << 2;
    CV_ARRAY_DEFAULT[13 * 8 + 256 + 3] = CV_ARRAY_DEFAULT[13 * 8 + 260 + 3] = 1u << 2;
    level_table[2] = 100;
}

static void speed_short(void) {
    setup();
    SEND(3, 0x3F, 0x85);
    CHECK_EQ(speed_step_target, 0x85);
    CHECK_EQ(speed_step_target_prev, RUNNING);
}

static void speed_long(void) {
    setup_long(1000);
    SEND(0xC3, 0xE8, 0x3F, 0x85);
    CHECK_EQ(speed_step_target, 0x85);
}

static void truncated_speed_short(void) {
    setup();
    SEND(3, 0x3F);  // the checksum 0x3C must not become the speed
    CHECK_EQ(speed_step_target, RUNNING);
    CHECK_EQ(speed_step_target_prev, RUNNING);
}

static void truncated_speed_long(void) {
    setup_long(1000);
    SEND(0xC3, 0xE8, 0x3F);
    CHECK_EQ(speed_step_target, RUNNING);
    CHECK_EQ(speed_step_target_prev, RUNNING);
}

static void long_address_only(void) {
    setup_long(255);
    SEND(0xC0, 0xFF);  // checksum 0x3F looks like a speed instruction
    CHECK_EQ(speed_step_target, RUNNING);
    CHECK_EQ(speed_step_target_prev, RUNNING);
}

static void function_f13(void) {
    setup();
    map_f13();
    SEND(3, 0xDE, 0x01);
    CHECK_EQ(stub_pwm_level[2], 100);
    SEND(3, 0xDE, 0x00);
    CHECK_EQ(stub_pwm_level[2], 0);
}

static void truncated_function(void) {
    setup();
    map_f13();
    SEND(3, 0xDE);  // checksum 0xDD has bit 0 set and would enable F13
    CHECK_EQ(stub_pwm_level[2], 0);
}

static void function_one_byte(void) {
    setup();
    memset(&CV_ARRAY_DEFAULT[256], 0, 256);
    CV_ARRAY_DEFAULT[111 + 3] = 1u << 2;
    CV_ARRAY_DEFAULT[256 + 3] = CV_ARRAY_DEFAULT[260 + 3] = 1u << 2;
    level_table[2] = 100;
    SEND(3, 0x90);  // F0 on is a complete three byte packet
    CHECK_EQ(stub_pwm_level[2], 100);
}

int main(int argc, char **argv) {
    static const unit_test_t tests[] = {
        {"speed_short", speed_short}, {"speed_long", speed_long},
        {"truncated_speed_short", truncated_speed_short},
        {"truncated_speed_long", truncated_speed_long},
        {"long_address_only", long_address_only},
        {"function_f13", function_f13}, {"truncated_function", truncated_function},
        {"function_one_byte", function_one_byte},
    };
    return run_tests(argc, argv, tests, sizeof(tests) / sizeof(tests[0]));
}
