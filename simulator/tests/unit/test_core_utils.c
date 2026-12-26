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

    if (g_failures == 0) {
        printf("PASS: unit_tests (9 suites)\n");
        return 0;
    }
    fprintf(stderr, "FAIL: %d assertion(s) failed\n", g_failures);
    return 1;
}
