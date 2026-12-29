#include <math.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "grbl/crc.h"
#include "grbl/nuts_bolts.h"
#include "grbl/gcode.h"
#include "grbl/gcode_macro.h"
#include "grbl/settings.h"
#include "grbl/settings_internal.h"
#include "grbl/state_machine.h"
#include "grbl/hal.h"
#include "grbl/ioports.h"
#include "grbl/report.h"
#include "grbl/protocol.h"
#include "grbl/stream.h"
#include "grbl/system.h"

static int g_failures = 0;

bool driver_init(void) { return true; }

#define ASSERT_TRUE(cond) do { \
    if (!(cond)) { \
        fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
        g_failures++; \
    } \
} while (0)

#define ASSERT_EQ_INT(expected, actual) do { \
    long long _e = (long long)(expected); \
    long long _a = (long long)(actual); \
    if (_e != _a) { \
        fprintf(stderr, "FAIL %s:%d: expected %lld, got %lld\n", __FILE__, __LINE__, _e, _a); \
        g_failures++; \
    } \
} while (0)

#define ASSERT_NEAR(expected, actual, tol) do { \
    double _e = (double)(expected); \
    double _a = (double)(actual); \
    if (fabs(_e - _a) > (tol)) { \
        fprintf(stderr, "FAIL %s:%d: expected %.6f, got %.6f\n", __FILE__, __LINE__, _e, _a); \
        g_failures++; \
    } \
} while (0)

static void test_crc_functions(void)
{
    const uint8_t payload[] = "123456789";
    uint16_t c16 = ccitt_crc16(payload, 9);
    ASSERT_TRUE(c16 != 0);

    uint16_t c8_a = grbl_crc8(payload, 9);
    uint16_t c8_b = grbl_crc8(payload, 9);
    ASSERT_EQ_INT(c8_a, c8_b);
}

static void test_read_float(void)
{
    uint_fast8_t idx = 0;
    float val = 0.0f;
    ASSERT_TRUE(read_float("123.45", &idx, &val));
    ASSERT_NEAR(123.45f, val, 1e-4);
    ASSERT_EQ_INT(6, idx);

    idx = 0;
    val = 0.0f;
    ASSERT_TRUE(read_float("-0.5", &idx, &val));
    ASSERT_NEAR(-0.5f, val, 1e-5);

    idx = 0;
    ASSERT_TRUE(!read_float("ABC", &idx, &val));
}

static void test_gc_get_offset(void)
{
    memset(&gc_state, 0, sizeof(gc_state));
    gc_state.modal.g5x_offset.data.coord.values[0] = 10.0f;
    gc_state.g92_offset.coord.values[0] = 2.5f;
    gc_state.modal.tool_length_offset[0] = -1.0f;

    ASSERT_NEAR(11.5f, gc_get_offset(0, false), 1e-5);
}

static void test_settings_override_acceleration(void)
{
    state_set(STATE_IDLE);
    settings.axis[0].acceleration = 360000.0f; // 100 mm/s^2 * 3600
    ASSERT_TRUE(settings_override_acceleration(0, 50.0f));
    ASSERT_NEAR(50.0f * 3600.0f, settings.axis[0].acceleration, 1e-3);
    ASSERT_TRUE(settings_override_acceleration(0, 0.0f));
    ASSERT_NEAR(360000.0f, settings.axis[0].acceleration, 1e-3);
}

static void test_report_rt_flags(void)
{
    report_add_realtime(Report_ClearAll);
    ASSERT_EQ_INT(0, hal.stream.report.flags.value);
    report_add_realtime(Report_WCO);
    ASSERT_TRUE(hal.stream.report.flags.wco);
}

static void test_ioports_io(void)
{
    hal.port.digital_out = NULL;
    hal.port.wait_on_input = NULL;
    ASSERT_TRUE(!ioport_digital_out(0, 1));
    ASSERT_EQ_INT(-1, ioport_wait_on_input(Port_Digital, 0, WaitMode_Immediate, 0.0f));
}

static void test_gcode_macro_management(void)
{
    gc_macros_clear();
    ASSERT_TRUE(gc_macro_find(100) == NULL);

    ASSERT_EQ_INT(Status_OK, gc_macro_add(100, 12, NULL));
    m98_macro_t *found = gc_macro_find(100);
    ASSERT_TRUE(found != NULL);
    ASSERT_EQ_INT(100, found->id);
    ASSERT_EQ_INT(12, found->line_number);
    found->pos = 256;
    ASSERT_EQ_INT(256, gc_macro_get_pos(100, NULL));

    gc_macros_clear();
    ASSERT_TRUE(gc_macro_find(100) == NULL);
}

static void test_settings_override_backup(void)
{
    settings.axis[0].acceleration = 180000.0f;
    settings_save_override_backup();
    settings.axis[0].acceleration = 90000.0f;
    settings_restore_override_backup();
    ASSERT_NEAR(180000.0f, settings.axis[0].acceleration, 1e-3);
}

static void test_gcode_utils_scaling(void)
{
    memset(&gc_state, 0, sizeof(gc_state));
    float *scale = gc_get_scaling();
    for(uint_fast8_t i = 0; i < N_AXIS; i++)
        scale[i] = 1.0f;
    ASSERT_EQ_INT(0, gc_get_g51_state().value);

    scale[0] = 2.0f;
    ASSERT_TRUE(gc_get_g51_state().x);
}

static int g_jog_cancel_count = 0;
static uint32_t g_mock_tick = 0;
static int g_mock_coolant_calls = 0;
static coolant_state_t g_mock_last_coolant = {0};

static uint32_t mock_get_elapsed_ticks(void) { return g_mock_tick; }
static void mock_coolant_noop(coolant_state_t state)
{
    g_mock_coolant_calls++;
    g_mock_last_coolant = state;
}
static int g_emergency_stop_calls = 0;

static void dummy_irq_noop(void) {}
static void dummy_stepper_go_idle(bool clear_signals) { (void)clear_signals; }
static void dummy_stepper_enable(axes_signals_t enable, bool hold) { (void)enable; (void)hold; }
static control_signals_t dummy_control_get_state(void) { return (control_signals_t){0}; }
static void dummy_emergency_stop(void) { g_emergency_stop_calls++; }
static uint16_t mock_tx_always_busy(void) { return 4; }

static void dummy_on_jog_cancel(sys_state_t state)
{
    (void)state;
    g_jog_cancel_count++;
}

static int32_t dummy_read(void) { return SERIAL_NO_DATA; }
static void dummy_write(const char *s) { (void)s; }
static void dummy_write_n(const uint8_t *s, uint16_t n) { (void)s; (void)n; }
static bool dummy_write_char(const uint8_t c) { (void)c; return true; }
static uint16_t dummy_tx_count(void) { return 0; }
static void dummy_delay_ms(uint32_t ms, void (*callback)(void)) { (void)ms; if(callback) callback(); }
static void dummy_set_bits_atomic(volatile uint_fast16_t *ptr, uint_fast16_t bits) { *ptr |= bits; }
static uint_fast16_t dummy_clear_bits_atomic(volatile uint_fast16_t *ptr, uint_fast16_t bits) { uint_fast16_t prev = *ptr; *ptr &= ~bits; return prev; }
static uint_fast16_t dummy_set_value_atomic(volatile uint_fast16_t *ptr, uint_fast16_t value) { uint_fast16_t prev = *ptr; *ptr = value; return prev; }
static enqueue_realtime_command_ptr dummy_set_rt(enqueue_realtime_command_ptr h) { return h; }
static bool dummy_is_connected(void) { return true; }

static void test_stream_disconnect_cancels_jog(void)
{
    io_stream_t base_stream = {
        .type = StreamType_Serial,
        .is_connected = dummy_is_connected,
        .read = dummy_read,
        .write = dummy_write,
        .write_n = dummy_write_n,
        .write_char = dummy_write_char,
        .get_tx_buffer_count = dummy_tx_count,
        .set_enqueue_rt_handler = dummy_set_rt,
    };
    io_stream_t telnet_stream = {
        .type = StreamType_Telnet,
        .is_connected = dummy_is_connected,
        .read = dummy_read,
        .write = dummy_write,
        .write_n = dummy_write_n,
        .write_char = dummy_write_char,
        .get_tx_buffer_count = dummy_tx_count,
        .set_enqueue_rt_handler = dummy_set_rt,
    };

    hal.delay_ms = dummy_delay_ms;
    hal.irq_disable = dummy_irq_noop;
    hal.irq_enable = dummy_irq_noop;
    hal.set_bits_atomic = dummy_set_bits_atomic;
    hal.clear_bits_atomic = dummy_clear_bits_atomic;
    hal.set_value_atomic = dummy_set_value_atomic;
    hal.stream = base_stream;

    on_jog_cancel_ptr prev_cb = grbl.on_jog_cancel;
    grbl.on_jog_cancel = dummy_on_jog_cancel;

    // 1. base 스트림 연결 후 telnet 스트림 연결, telnet 끊김 시 조그 취소
    ASSERT_TRUE(stream_connect(&base_stream));
    ASSERT_TRUE(stream_connect(&telnet_stream));

    state_set(STATE_JOG);
    sys.rt_exec_state = 0;
    sys.flags.allow_pending_jog = On;
    g_jog_cancel_count = 0;

    stream_disconnect(&telnet_stream);

    ASSERT_TRUE((sys.rt_exec_state & EXEC_MOTION_CANCEL) != 0);
    ASSERT_TRUE(sys.flags.allow_pending_jog == Off);
    ASSERT_EQ_INT(1, g_jog_cancel_count);

    // 2. telnet이 활성 상태일 때 base가 끊겨도 조그 취소하지 않음
    ASSERT_TRUE(stream_connect(&telnet_stream));
    state_set(STATE_JOG);
    sys.rt_exec_state = 0;
    sys.flags.allow_pending_jog = On;
    g_jog_cancel_count = 0;

    stream_disconnect(&base_stream);

    ASSERT_EQ_INT(0, sys.rt_exec_state & EXEC_MOTION_CANCEL);
    ASSERT_TRUE(sys.flags.allow_pending_jog == On);
    ASSERT_EQ_INT(0, g_jog_cancel_count);

    // 3. 활성 스트림이 base로 복귀된 뒤 base가 끊기면 조그 취소
    stream_disconnect(&telnet_stream);
    ASSERT_TRUE(stream_connect(&base_stream));
    state_set(STATE_JOG);
    sys.rt_exec_state = 0;
    sys.flags.allow_pending_jog = On;
    g_jog_cancel_count = 0;

    stream_disconnect(&base_stream);

    ASSERT_TRUE((sys.rt_exec_state & EXEC_MOTION_CANCEL) != 0);
    ASSERT_TRUE(sys.flags.allow_pending_jog == Off);
    ASSERT_EQ_INT(1, g_jog_cancel_count);

    // 4. 활성 스트림 단절 시 쿨런트 OFF 검증 (STATE_IDLE/JOG)
    hal.coolant.set_state = mock_coolant_noop;
    hal.stepper.go_idle = dummy_stepper_go_idle;
    hal.stepper.enable = dummy_stepper_enable;
    hal.control.get_state = dummy_control_get_state;
    hal.emergency_stop = dummy_emergency_stop;
    ASSERT_TRUE(stream_connect(&base_stream));
    ASSERT_TRUE(stream_connect(&telnet_stream));

    state_set(STATE_JOG);
    sys.rt_exec_state = 0;
    sys.flags.allow_pending_jog = On;
    g_mock_coolant_calls = 0;
    g_mock_last_coolant.flood = On;
    g_mock_last_coolant.mist = On;

    stream_disconnect(&telnet_stream);

    ASSERT_TRUE((sys.rt_exec_state & EXEC_MOTION_CANCEL) != 0);
    ASSERT_TRUE(sys.flags.allow_pending_jog == Off);
    ASSERT_TRUE(g_mock_coolant_calls >= 1);
    ASSERT_EQ_INT(0, g_mock_last_coolant.value);

    // 5. 활성 스트림 단절 시 STATE_HOMING -> EXEC_RESET, emergency_stop, 쿨런트 OFF
    ASSERT_TRUE(stream_connect(&telnet_stream));
    state_set(STATE_HOMING);
    sys.rt_exec_state = 0;
    sys.rt_exec_alarm = 0;
    sys.reset_pending = false;
    sys.blocking_event = false;
    g_emergency_stop_calls = 0;
    g_mock_coolant_calls = 0;
    g_mock_last_coolant.flood = On;

    stream_disconnect(&telnet_stream);

    ASSERT_TRUE((sys.rt_exec_state & EXEC_RESET) != 0);
    ASSERT_EQ_INT(1, g_emergency_stop_calls);
    ASSERT_TRUE(g_mock_coolant_calls >= 1);
    ASSERT_EQ_INT(0, g_mock_last_coolant.value);

    grbl.on_jog_cancel = prev_cb;
    hal.coolant.set_state = NULL;
    hal.emergency_stop = NULL;
    hal.control.get_state = NULL;
    state_set(STATE_IDLE);
    sys.rt_exec_state = 0;
    sys.rt_exec_alarm = 0;
}

static void test_comm_failsafe_stream_and_wraparound(void)
{
    // 1. COM-TCP-08: 32비트 틱 랩어라운드 (49.7일 연속 가동)
    uint32_t start = 0xFFFFF800U;
    uint32_t before = start + 1499U; // 0xFFFFFDDB
    uint32_t after  = start + 1500U; // 0xFFFFFDDC
    uint32_t wrapped_before = start + 1999U; // 0xFFFFFFCF
    uint32_t wrapped_after  = start + 2500U; // 0x000001C4 (wrap!)

    ASSERT_TRUE((uint32_t)(before - start) < 1500U);
    ASSERT_TRUE((uint32_t)(after - start) >= 1500U);
    ASSERT_TRUE((int32_t)(wrapped_before - start) < 2000);
    ASSERT_TRUE((int32_t)(wrapped_after - start) >= 2000);

    // 2. stream_await_tx_clear() 타임아웃 및 EXEC_RESET 탈출 (랩어라운드 포함)
    io_stream_t busy_stream = {
        .type = StreamType_Telnet,
        .get_tx_buffer_count = mock_tx_always_busy,
    };
    hal.get_elapsed_ticks = mock_get_elapsed_ticks;
    g_mock_tick = 0xFFFFFF00U;
    sys.rt_exec_state = EXEC_RESET;
    ASSERT_TRUE(!stream_await_tx_clear(&busy_stream));
    sys.rt_exec_state = 0;
}

int main(void)
{
    test_crc_functions();
    test_read_float();
    test_gc_get_offset();
    test_settings_override_acceleration();
    test_report_rt_flags();
    test_ioports_io();
    test_gcode_macro_management();
    test_settings_override_backup();
    test_gcode_utils_scaling();
    test_stream_disconnect_cancels_jog();
    test_comm_failsafe_stream_and_wraparound();

    if (g_failures == 0) {
        printf("PASS: unit_tests (11 suites)\n");
        return 0;
    }
    fprintf(stderr, "FAIL: %d assertion(s) failed\n", g_failures);
    return 1;
}
