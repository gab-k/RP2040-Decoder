// Startup controller in core1.c.
#include <setjmp.h>
#include "core1.c"
#include "shared.c"
#include "CV.h"
#include "check.h"

static uint8_t cvs[1024];
const uint8_t *CV_ARRAY_FLASH = cvs;
static controller_parameter_t ctrl;

static void setup(void) {
    cvs[8] = 150;  // 25 kHz motor PWM
    speed_step_target = SPEED_STEP_FORWARD_015;
    ctrl.direction = DIRECTION_FORWARD;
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
    ctrl.startup.base_pwm_arr[1] = 900;
    CHECK_EQ(get_initial_level(&ctrl), 600);
}

static void first_start_ramps_from_zero(void) {
    setup();
    for (int i = 1; i < 10; i++) {
        controller_startup_mode(&ctrl);
        CHECK_EQ(stub_pwm_level[MOTOR_FWD_PIN], i * MAX_LEVEL / 250);
    }
}

static void setup_defaults(void) {
    memcpy(cvs, CV_ARRAY_DEFAULT, sizeof(cvs));
    cvs[172 - 1] = 10;  // ADC offset
    setup();
    init_controller(&ctrl);
    speed_helper(&ctrl);
}

// The motor must stay powered when it starts to move, and the level which moved it is saved.
static void motor_starts_moving(void) {
    setup_defaults();
    stub_adc_value = 10;  // standing still
    for (int i = 0; i < 30; i++) controller_general(&ctrl);
    const int applied_level = stub_pwm_level[MOTOR_FWD_PIN];
    CHECK_EQ(applied_level > 0, true);
    stub_adc_value = 30;  // moving
    controller_general(&ctrl);
    CHECK_EQ(ctrl.mode, PID_MODE);
    CHECK_EQ(ctrl.startup.base_pwm_arr[0], applied_level);
    CHECK_EQ((int) ctrl.base_level, applied_level * cvs[47 - 1] / 255);
    CHECK_EQ(stub_pwm_level[MOTOR_FWD_PIN] >= (int) (ctrl.base_level + get_feed_fwd(&ctrl)), true);
}

// The same measurements must lead to the same duty cycle, no matter what the clock and the PWM frequency are.
static void independent_of_clock(void) {
    static const struct { uint32_t clock_hz; uint8_t cv_9; int pwm_max_level; } configs[] = {
        {125000000, 150, 5000}, {125000000, 0, 12500}, {48000000, 150, 1920}, {24000000, 150, 960}, {12000000, 150, 480}};
    static int expected[150];
    for (size_t c = 0; c < sizeof(configs) / sizeof(configs[0]); c++) {
        setup_defaults();
        cvs[9 - 1] = configs[c].cv_9;
        stub_clock_hz = configs[c].clock_hz;
        for (int i = 0; i < 150; i++) {
            stub_adc_value = i < 100 ? 10 : 30 + i;  // standing still, then moving
            controller_general(&ctrl);
            if (c == 0) expected[i] = stub_pwm_level[MOTOR_FWD_PIN];
            CHECK_EQ(stub_pwm_level[MOTOR_FWD_PIN], expected[i] * configs[c].pwm_max_level / 5000);
        }
        CHECK_EQ(ctrl.mode, PID_MODE);
        CHECK_EQ(expected[99], 100 * 5000 / 250);
    }
}

// The feed forward value follows the setpoint. Together with the base level it reaches the maximum at the highest speed step.
static void feed_forward_line(void) {
    setup_defaults();
    ctrl.base_level = 1000;
    ctrl.setpoint = 0;
    CHECK_EQ(get_feed_fwd(&ctrl), 0);
    ctrl.setpoint = ctrl.speed_table[126] / 2;
    CHECK_EQ(get_feed_fwd(&ctrl), (MAX_LEVEL - 1000) / 2);
    ctrl.setpoint = ctrl.speed_table[126];
    CHECK_EQ(get_feed_fwd(&ctrl), MAX_LEVEL - 1000);
}

// Without a control error the output is base level + feed forward value, also after the setpoint has changed.
static void feed_forward_is_applied(void) {
    setup_defaults();
    ctrl.mode = PID_MODE;
    ctrl.base_level = 1000;
    for (int step = 1; step <= 126; step += 25) {
        ctrl.setpoint = ctrl.speed_table[step];
        ctrl.measurement = ctrl.measurement_prev = 0;
        ctrl.pid.e = 0;
        controller_pid_mode(&ctrl);
        CHECK_EQ(stub_pwm_level[MOTOR_FWD_PIN], (int) (1000 + (MAX_LEVEL - 1000.0) * ctrl.setpoint / ctrl.speed_table[126]));
    }
}

// Restart while the motor is still coasting: No startup level was needed, so none is saved.
static void motor_already_moving(void) {
    setup_defaults();
    ctrl.startup.base_pwm_arr[0] = 900;
    ctrl.startup.base_pwm_arr_i = 1;
    ctrl.measurement_prev = 1000;  // from before the stop
    stub_adc_value = 30;
    controller_general(&ctrl);
    CHECK_EQ(ctrl.mode, PID_MODE);
    CHECK_EQ(ctrl.startup.base_pwm_arr[1], 0);
    CHECK_EQ(get_initial_level(&ctrl), 600);
    CHECK_EQ(stub_pwm_level[MOTOR_FWD_PIN] >= 600 * cvs[47 - 1] / 255, true);
    CHECK_EQ(ctrl.pid.d_prev == 0, true);  // the old measurement must not cause a jump
}

// Runs the controller until the motor is switched off, returns the number of calls (0 if it stays on).
static int calls_until_blocked(void) {
    uint16_t highest = 0;
    for (int i = 1; i <= 2000; i++) {
        controller_general(&ctrl);
        if (stub_pwm_level[MOTOR_FWD_PIN] > highest) highest = stub_pwm_level[MOTOR_FWD_PIN];
        if (ctrl.mode == BLOCKED_MODE) {
            CHECK_EQ(highest, MAX_LEVEL);
            CHECK_EQ(stub_pwm_level[MOTOR_FWD_PIN], 0);
            return i;
        }
    }
    return 0;
}

static void check_stays_off(void) {
    for (int i = 0; i < 1000; i++) {
        speed_helper(&ctrl);  // the command station repeats the same speed
        controller_general(&ctrl);
        CHECK_EQ(stub_pwm_level[MOTOR_FWD_PIN], 0);
        CHECK_EQ(stub_pwm_level[MOTOR_REV_PIN], 0);
    }
}

static void check_tries_again(speed_step_t target) {
    speed_step_target = target;
    speed_helper(&ctrl);
    CHECK_EQ(ctrl.mode, STARTUP_MODE);
    CHECK_EQ(calls_until_blocked() > 500, true);  // all attempts again
}

// The motor is switched off after three failed starts, only a new speed command starts it again.
static void blocked_motor_is_switched_off(void) {
    setup_defaults();
    stub_adc_value = 10;  // standing still
    CHECK_EQ(calls_until_blocked(), 3 * 251);  // 250 calls up to the maximum level, about 3.8 s in total
    check_stays_off();
    check_tries_again(SPEED_STEP_FORWARD_016);
    check_stays_off();
    check_tries_again(SPEED_STEP_FORWARD_015);
    check_stays_off();
}

static void blocked_motor_direction_change(void) {
    setup_defaults();
    stub_adc_value = 10;
    calls_until_blocked();
    speed_step_target = SPEED_STEP_REVERSE_015;
    speed_helper(&ctrl);
    controller_general(&ctrl);
    CHECK_EQ(ctrl.mode, STARTUP_MODE);
    CHECK_EQ(stub_pwm_level[MOTOR_REV_PIN], MAX_LEVEL / 250);
}

// The motor must stay off while the speed is ramped down, but the same speed as before works after a stop.
static void blocked_motor_stop(void) {
    setup_defaults();
    cvs[3 - 1] = cvs[4 - 1] = 5;
    for (int i = 0; i < 100; i++) speed_helper(&ctrl);
    stub_adc_value = 10;
    calls_until_blocked();
    speed_step_target = SPEED_STEP_FORWARD_STOP;
    speed_helper(&ctrl);
    CHECK_EQ(ctrl.setpoint > 0, true);
    check_stays_off();
    CHECK_EQ(ctrl.setpoint, 0);
    speed_step_target = SPEED_STEP_FORWARD_015;
    for (int i = 0; i < 5; i++) speed_helper(&ctrl);
    CHECK_EQ(calls_until_blocked() > 500, true);
}

// With an acceleration ramp the setpoint changes all the time, this isn't a new speed command.
static void blocked_motor_acceleration_ramp(void) {
    setup_defaults();
    cvs[3 - 1] = 200;
    speed_step_target = SPEED_STEP_FORWARD_126;
    speed_helper(&ctrl);
    stub_adc_value = 10;
    calls_until_blocked();
    const uint32_t setpoint = ctrl.setpoint;
    check_stays_off();
    CHECK_EQ(ctrl.setpoint > setpoint, true);
}

// A motor which starts in a later attempt isn't blocked, and failed starts don't add up over several starts.
static void hard_start_is_not_blocked(void) {
    setup_defaults();
    for (int start = 0; start < 3; start++) {
        stub_adc_value = 10;
        for (int i = 0; i < 400; i++) controller_general(&ctrl);
        CHECK_EQ(ctrl.mode, STARTUP_MODE);
        stub_adc_value = 30;
        controller_general(&ctrl);
        CHECK_EQ(ctrl.mode, PID_MODE);
        speed_step_target = SPEED_STEP_FORWARD_STOP;
        speed_helper(&ctrl);
        controller_general(&ctrl);
        speed_step_target = SPEED_STEP_FORWARD_015;
        speed_helper(&ctrl);
    }
}

static uint16_t adc_with_ripple(void) {
    static int reads;
    return 1000 + 10 * (reads++ % 5);
}

static void emf_average(void) {
    setup();
    stub_adc = adc_with_ripple;
    CHECK_EQ(measure(50, 0, DIRECTION_FORWARD), 1020);
    CHECK_EQ(measure(255, 0, DIRECTION_FORWARD), 1020);
    CHECK_EQ(measure(1, 0, DIRECTION_FORWARD), 1000);
    CHECK_EQ(10 * measure(4, 0, DIRECTION_FORWARD), 10250);
    CHECK_EQ(10 * measure(3, 0, DIRECTION_FORWARD), 10100);
    CHECK_EQ(10 * measure(8, 0, DIRECTION_FORWARD), 10212);  // 1021.25, decimals are kept
    stub_adc = NULL;
    stub_adc_value = 4095;
    CHECK_EQ(measure(255, 0, DIRECTION_FORWARD), 4095);
}

static uint64_t first_adc_read;

static uint16_t adc_with_time(void) {
    if (!first_adc_read) first_adc_read = stub_time_us;
    return 0;
}

// The delay begins when the running PWM period has ended, so it doesn't depend on the PWM position.
static void emf_delay_begins_after_pwm_period(void) {
    setup();
    stub_adc = adc_with_time;
    for (int remaining = 0; remaining <= 40; remaining += 10) {
        stub_pwm_remaining_us = remaining;
        first_adc_read = 0;
        stub_pwm_level[MOTOR_FWD_PIN] = 1000;
        const uint64_t start = stub_time_us = 1000;
        measure(50, 100, DIRECTION_FORWARD);
        CHECK_EQ(first_adc_read - start, remaining + 100);
        CHECK_EQ(stub_pwm_level[MOTOR_FWD_PIN], 0);
    }
}

static void setup_speed_table(int v_min, int v_mid, int v_max) {
    cvs[2 - 1] = v_min;
    cvs[6 - 1] = v_mid;
    cvs[5 - 1] = v_max;
    init_controller(&ctrl);
}

static void speed_table(void) {
    setup();
    setup_speed_table(8, 63, 100);  // default values
    CHECK_EQ(ctrl.speed_table[0], 0);
    CHECK_EQ(ctrl.speed_table[1], 8);
    CHECK_EQ(ctrl.speed_table[32], 508);  // halfway between steps 1 and 63
    CHECK_EQ(ctrl.speed_table[63], 63 * 16);
    CHECK_EQ(ctrl.speed_table[64], 1017);
    CHECK_EQ(ctrl.speed_table[126], 100 * 16);
}

static void setup_ramp(int accel_rate, int decel_rate) {
    setup();
    setup_speed_table(8, 63, 100);
    cvs[3 - 1] = accel_rate;
    cvs[4 - 1] = decel_rate;
}

// Calls speed_helper() several times, the speed step must only change in the last call.
static void check_step(int calls, int step_before, int step_after) {
    for (int i = 0; i < calls; i++) {
        CHECK_EQ(ctrl.setpoint, ctrl.speed_table[step_before]);
        speed_helper(&ctrl);
    }
    CHECK_EQ(ctrl.setpoint, ctrl.speed_table[step_after]);
}

static void ramp_rates(void) {
    static const int rates[] = {1, 2, 5, 255};
    for (size_t i = 0; i < sizeof(rates) / sizeof(rates[0]); i++) {
        setup_ramp(rates[i], rates[i]);
        for (int step = 0; step < 15; step++) check_step(rates[i], step, step + 1);
        check_step(300, 15, 15);  // target reached
        speed_step_target = SPEED_STEP_FORWARD_STOP;
        for (int step = 15; step > 0; step--) check_step(rates[i], step, step - 1);
        check_step(300, 0, 0);
    }
}

static void ramp_disabled(void) {
    setup_ramp(0, 0);
    check_step(1, 0, 15);
    speed_step_target = SPEED_STEP_FORWARD_STOP;
    check_step(1, 15, 0);
}

// CV 3 and CV 4 can be changed while a ramp is running.
static void ramp_rate_lowered(void) {
    setup_ramp(10, 10);
    check_step(8, 0, 0);
    cvs[3 - 1] = 5;
    check_step(1, 0, 1);
    check_step(5, 1, 2);
}

// Reversing while driving switches the motor off and ramps up from zero in the new direction.
static void reverse_while_driving_with_ramp(void) {
    setup_ramp(5, 5);
    for (int step = 0; step < 10; step++) check_step(5, step, step + 1);
    speed_step_target = SPEED_STEP_REVERSE_015;
    check_step(1, 10, 0);
    CHECK_EQ(ctrl.direction, DIRECTION_REVERSE);
    check_step(4, 0, 1);
    for (int step = 1; step < 15; step++) check_step(5, step, step + 1);
}

// Direction and speed can change in the same command.
static void start_in_other_direction_with_ramp(void) {
    setup_ramp(5, 5);
    speed_step_target = SPEED_STEP_FORWARD_STOP;
    check_step(300, 0, 0);
    speed_step_target = SPEED_STEP_REVERSE_015;
    for (int step = 0; step < 15; step++) check_step(5, step, step + 1);
    CHECK_EQ(ctrl.direction, DIRECTION_REVERSE);
    speed_step_target = SPEED_STEP_REVERSE_STOP;
    for (int step = 15; step > 0; step--) check_step(5, step, step - 1);
    speed_step_target = SPEED_STEP_FORWARD_015;
    for (int step = 0; step < 15; step++) check_step(5, step, step + 1);
    CHECK_EQ(ctrl.direction, DIRECTION_FORWARD);
}

static void check_motor(int forward_level, int reverse_level) {
    CHECK_EQ(stub_pwm_level[MOTOR_FWD_PIN], forward_level);
    CHECK_EQ(stub_pwm_level[MOTOR_REV_PIN], reverse_level);
}

// A direction change resets the controller exactly once, no matter when speed packets arrive.
static void direction_change_resets_once(void) {
    static const int STEP = 5000 / 250;  // the startup controller increases the level by this much
    memcpy(cvs, CV_ARRAY_DEFAULT, sizeof(cvs));
    setup();
    init_controller(&ctrl);
    speed_helper(&ctrl);
    for (int i = 1; i <= 10; i++) {
        controller_general(&ctrl);
        check_motor(i * STEP, 0);
    }
    speed_step_target = SPEED_STEP_REVERSE_015;
    controller_general(&ctrl);  // direction and setpoint must change together in speed_helper()
    check_motor(11 * STEP, 0);
    speed_helper(&ctrl);
    check_motor(0, 0);
    for (int i = 1; i <= 10; i++) {
        controller_general(&ctrl);
        check_motor(0, i * STEP);
        speed_helper(&ctrl);
    }
}

static void emergency_stop_without_ramp(void) {
    setup_ramp(1, 5);
    for (int step = 0; step < 15; step++) check_step(1, step, step + 1);
    speed_step_target = SPEED_STEP_FORWARD_EMERGENCY_STOP;
    check_step(1, 15, 0);
}

// Core 1 must report the controller, but never update the watchdog itself.
static jmp_buf core1_stopped;

static void core1_idle(void) {
    static int step;
    switch (step++) {
        case 0: CHECK_EQ(motor_control_ran, false); break;
        case 1:
            speed_helper_timer_callback(NULL);
            CHECK_EQ(stub_wake_ups, 1);  // otherwise core 1 would keep sleeping
            break;
        case 2:
            CHECK_EQ(speed_helper_flag, false);
            CHECK_EQ(motor_control_ran, false);  // the speed helper alone doesn't control the motor
            controller_timer_callback(NULL);
            CHECK_EQ(stub_wake_ups, 2);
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

// CVs can be changed while the motor is running. The new values must be used, but the controller must not start again.
static void reload_keeps_motor_running(void) {
    setup_defaults();
    stub_adc_value = 30;
    for (int i = 0; i < 20; i++) controller_general(&ctrl);
    CHECK_EQ(ctrl.mode, PID_MODE);
    const controller_parameter_t before = ctrl;
    CHECK_EQ(before.pid.i_prev != 0, true);
    const int level_before = stub_pwm_level[MOTOR_FWD_PIN];

    load_controller_cvs(&ctrl);  // nothing has changed
    CHECK_EQ(memcmp(&before, &ctrl, sizeof(ctrl)), 0);

    cvs[5 - 1]++;       // speed at the highest speed step
    cvs[9 - 1] = 250;   // 35 kHz
    cvs[47 - 1]++;      // feed forward
    cvs[49 - 1]++;      // sampling time, the timer isn't changed
    cvs[50 - 1] += 10;  // integral factor
    load_controller_cvs(&ctrl);
    CHECK_EQ(ctrl.speed_table[126], cvs[5 - 1] * 16);
    CHECK_EQ(ctrl.startup.k_ff > before.startup.k_ff, true);
    CHECK_EQ(ctrl.pid.ci_0 != before.pid.ci_0, true);
    CHECK_EQ(ctrl.pid.t == before.pid.t, true);
    CHECK_EQ(ctrl.mode, PID_MODE);
    CHECK_EQ(ctrl.base_level == before.base_level, true);
    CHECK_EQ(ctrl.pid.i_prev == before.pid.i_prev, true);
    CHECK_EQ(ctrl.setpoint, before.setpoint);
    CHECK_EQ(stub_pwm_level[MOTOR_FWD_PIN], level_before);  // the motor stays on
}

// The PWM level must always match the frequency which is set in the hardware.
static void check_full_power(int max_level) {
    adjust_pwm_level(MAX_LEVEL, DIRECTION_FORWARD);
    CHECK_EQ(stub_pwm_level[MOTOR_FWD_PIN], max_level);
    CHECK_EQ(stub_pwm_wrap[pwm_gpio_to_slice_num(MOTOR_FWD_PIN)], max_level - 1);
    CHECK_EQ(stub_pwm_wrap[pwm_gpio_to_slice_num(MOTOR_REV_PIN)], max_level - 1);
}

static void reload_pwm_frequency(void) {
    stub_clock_hz = 48000000;
    setup_defaults();
    check_full_power(1920);
    cvs[9 - 1] = 250;
    load_controller_cvs(&ctrl);
    check_full_power(1371);
    cvs[9 - 1] = 0;
    load_controller_cvs(&ctrl);
    check_full_power(4800);
}

// Core 1 loads the CVs once, before the next run of the controller.
static void core1_idle_reload(void) {
    const uint slice = pwm_gpio_to_slice_num(MOTOR_FWD_PIN);
    static int step;
    switch (step++) {
        case 0:
            cvs[9 - 1] = 250;
            cvs_changed = true;
            speed_helper_timer_callback(NULL);
            break;
        case 1:
            CHECK_EQ(stub_pwm_wrap[slice], 1919);
            controller_timer_callback(NULL);
            break;
        case 2:
            CHECK_EQ(stub_pwm_wrap[slice], 1370);
            CHECK_EQ(cvs_changed, false);
            cvs[9 - 1] = 0;  // without the flag nothing is loaded
            controller_timer_callback(NULL);
            break;
        default:
            CHECK_EQ(stub_pwm_wrap[slice], 1370);
            longjmp(core1_stopped, 1);
    }
}

static void core1_reloads_cvs(void) {
    stub_clock_hz = 48000000;
    memcpy(cvs, CV_ARRAY_DEFAULT, sizeof(cvs));
    setup();
    cv_setup_check_done = true;
    stub_idle = core1_idle_reload;
    if (!setjmp(core1_stopped)) core1_entry();
}

// The controller timer expires again while the controller is still measuring.
static int adc_reads;
static uint16_t adc_with_timer(void) {
    if (adc_reads++ == 0) controller_timer_callback(NULL);
    return 0;
}

static void core1_idle_overlapping_timer(void) {
    static int step;
    switch (step++) {
        case 0: speed_helper_timer_callback(NULL); break;   // sets the setpoint
        case 1: controller_timer_callback(NULL); break;
        default: longjmp(core1_stopped, 1);
    }
}

static void overlapping_timer_is_not_lost(void) {
    memcpy(cvs, CV_ARRAY_DEFAULT, sizeof(cvs));
    setup();
    cv_setup_check_done = true;
    stub_adc = adc_with_timer;
    stub_idle = core1_idle_overlapping_timer;
    if (!setjmp(core1_stopped)) core1_entry();
    CHECK_EQ(adc_reads, 2 * cvs[61 - 1]);  // two controller runs
}

int main(int argc, char **argv) {
    static const unit_test_t tests[] = {
        {"empty_history", empty_history}, {"partial_history", partial_history},
        {"full_history", full_history}, {"zero_entry_in_history", zero_entry_in_history},
        {"first_start_ramps_from_zero", first_start_ramps_from_zero},
        {"motor_starts_moving", motor_starts_moving}, {"motor_already_moving", motor_already_moving},
        {"independent_of_clock", independent_of_clock},
        {"feed_forward_line", feed_forward_line}, {"feed_forward_is_applied", feed_forward_is_applied},
        {"emf_average", emf_average}, {"emf_delay_begins_after_pwm_period", emf_delay_begins_after_pwm_period},
        {"speed_table", speed_table},
        {"ramp_rates", ramp_rates}, {"ramp_disabled", ramp_disabled},
        {"ramp_rate_lowered", ramp_rate_lowered},
        {"reverse_while_driving_with_ramp", reverse_while_driving_with_ramp},
        {"start_in_other_direction_with_ramp", start_in_other_direction_with_ramp},
        {"direction_change_resets_once", direction_change_resets_once},
        {"emergency_stop_without_ramp", emergency_stop_without_ramp},
        {"core1_reports_controller", core1_reports_controller},
        {"reload_keeps_motor_running", reload_keeps_motor_running},
        {"reload_pwm_frequency", reload_pwm_frequency}, {"core1_reloads_cvs", core1_reloads_cvs},
        {"overlapping_timer_is_not_lost", overlapping_timer_is_not_lost},
        {"blocked_motor_is_switched_off", blocked_motor_is_switched_off},
        {"blocked_motor_direction_change", blocked_motor_direction_change}, {"blocked_motor_stop", blocked_motor_stop},
        {"blocked_motor_acceleration_ramp", blocked_motor_acceleration_ramp},
        {"hard_start_is_not_blocked", hard_start_is_not_blocked},
    };
    return run_tests(argc, argv, tests, sizeof(tests) / sizeof(tests[0]));
}
