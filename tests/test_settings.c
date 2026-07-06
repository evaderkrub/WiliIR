#include "test_util.h"
#include "app/settings.h"
#include <string.h>

int main(void) {
    settings_init();
    ASSERT_TRUE(settings_carrier_hz() == 38000);
    ASSERT_TRUE(settings_repeat() == 1);

    ASSERT_TRUE(settings_set_carrier(56000));
    ASSERT_TRUE(!settings_set_carrier(455000));   // outside the allowed set
    ASSERT_TRUE(settings_carrier_hz() == 56000);
    ASSERT_TRUE(settings_set_repeat(5));
    ASSERT_TRUE(!settings_set_repeat(0));
    ASSERT_TRUE(!settings_set_repeat(6));
    ASSERT_TRUE(settings_repeat() == 5);

    char buf[64];
    uint32_t n = settings_format(buf, sizeof buf);
    ASSERT_TRUE(n > 0);
    ASSERT_TRUE(strcmp(buf, "carrier: 56000\nrepeat: 5\n") == 0);

    settings_init();                              // back to defaults, then re-parse
    ASSERT_TRUE(settings_parse_line("carrier: 56000\n"));
    ASSERT_TRUE(settings_parse_line("repeat: 5\n"));
    ASSERT_TRUE(settings_carrier_hz() == 56000 && settings_repeat() == 5);
    ASSERT_TRUE(!settings_parse_line("carrier: 12\n"));   // invalid value: state kept
    ASSERT_TRUE(settings_carrier_hz() == 56000);
    ASSERT_TRUE(!settings_parse_line("bogus: 1\n"));      // unknown key: ignored
    ASSERT_TRUE(settings_format(buf, 8) == 0);            // buffer too small

    TEST_RETURN();
}
