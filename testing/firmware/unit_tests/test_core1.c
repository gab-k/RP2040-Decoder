// Startup controller in core1.c.
#include <setjmp.h>
#include "core1.c"
#include "shared.c"
#include "check.h"

static uint8_t cvs[1024];
const uint8_t *CV_ARRAY_FLASH = cvs;
static controller_parameter_t ctrl;
static const uint16_t MAX_LEVEL = 5000;  // 125 MHz / 25 kHz

static void setup(void) {
    cvs[8] = 150;  // 25 kHz motor PWM
    speed_step_target = speed_step_target_prev = SPEED_STEP_FORWARD_015;
}

static void empty_history(void) {
    CHECK_EQ(get_initial_level(&ctrl), 0);
}

static void partial_history(void) {
    ctrl.startup.base_pwm_arr[0] = 300;
    ctrl.startup.base_pwm_arr[1] = 600;
    CHECK_EQ(get_initial_level(&ctrl), 300);
}

static void full_history(void) {
    for (int i = 0; i < BASE_PWM_ARR_LEN; i++) ctrl.startup.base_pwm_arr[i] = 900;
    CHECK_EQ(get_initial_level(&ctrl), 600);
}

static void zero_entry_in_history(void) {
    // A motor that is still turning can finish startup at level 0.
    ctrl.startup.base_pwm_arr[1] = 900;
    CHECK_EQ(get_initial_level(&ctrl), 600);
}

static void first_start_ramps_from_zero(void) {
    setup();
    controller_startup_mode(&ctrl);
    CHECK_EQ(stub_pwm_level[MOTOR_FWD_PIN], 0);
    controller_startup_mode(&ctrl);
    CHECK_EQ(stub_pwm_level[MOTOR_FWD_PIN], MAX_LEVEL / 250);
}

static void stalled_motor_stays_within_limit(void) {
    setup();
    uint16_t highest = 0;
    for (int i = 0; i < 1000; i++) {
        controller_startup_mode(&ctrl);
        if (stub_pwm_level[MOTOR_FWD_PIN] > highest) highest = stub_pwm_level[MOTOR_FWD_PIN];
    }
    CHECK_EQ(highest, MAX_LEVEL);
    CHECK_EQ(ctrl.mode, STARTUP_MODE);
}

// Core 1 must report the controller, but never update the watchdog itself.
static jmp_buf core1_stopped;

static void core1_idle(void) {
    static int step;
    switch (step++) {
        case 0: CHECK_EQ(motor_control_ran, false); break;
        case 1: speed_helper_timer_callback(NULL); break;
        case 2:
            CHECK_EQ(speed_helper_flag, false);
            CHECK_EQ(motor_control_ran, false);  // the speed helper alone doesn't control the motor
            controller_timer_callback(NULL);
            break;
        default:
            CHECK_EQ(controller_flag, false);
            CHECK_EQ(motor_control_ran, true);
            longjmp(core1_stopped, 1);
    }
}

static void core1_reports_controller(void) {
    setup();
    cv_setup_check_done = true;
    stub_idle = core1_idle;
    if (!setjmp(core1_stopped)) core1_entry();
    CHECK_EQ(stub_watchdog_updates, 0);
}

int main(int argc, char **argv) {
    static const unit_test_t tests[] = {
        {"empty_history", empty_history}, {"partial_history", partial_history},
        {"full_history", full_history}, {"zero_entry_in_history", zero_entry_in_history},
        {"first_start_ramps_from_zero", first_start_ramps_from_zero},
        {"core1_reports_controller", core1_reports_controller},
        {"stalled_motor_stays_within_limit", stalled_motor_stays_within_limit},
    };
    return run_tests(argc, argv, tests, sizeof(tests) / sizeof(tests[0]));
}
