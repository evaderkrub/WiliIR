#include "test_util.h"
#include "ir_file.h"
#include <string.h>
#include <stdio.h>

static const char *k_lines[] = {
    "Filetype: IR signals file",
    "Version: 1",
    "#",
    "name: Power",
    "type: parsed",
    "protocol: NEC",
    "address: 04 00 00 00",
    "command: 08 00 00 00",
    "#",
    "name: Vol_up",
    "type: parsed",
    "protocol: NECext",
    "address: EE 87 00 00",
    "command: 5D A2 00 00",
    "#",
    "name: Raw_1",
    "type: raw",
    "frequency: 38000",
    "duty_cycle: 0.330000",
    "data: 8996 4515 542 591 542 1701 542",
    "#",
    "name: Odd",                   // NEC42 is unsupported -> skipped
    "type: parsed",
    "protocol: NEC42",
    "address: 01 00 00 00",
    "command: 02 00 00 00",
    "#",
    "name: Broken",                // malformed address -> skipped
    "type: parsed",
    "protocol: NEC",
    "address: ZZ 00 00 00",
    "command: 02 00 00 00",
    "#",
    "name: Rc5x_btn",
    "type: parsed",
    "protocol: RC5X",
    "address: 10 00 00 00",
    "command: 4A 00 00 00",
};

int main(void) {
    ir_file_parser_t p;
    ir_file_entry_t e[8];
    unsigned n = 0;

    ir_file_parser_init(&p);
    for (unsigned i = 0; i < sizeof k_lines / sizeof k_lines[0]; i++)
        if (ir_file_parser_line(&p, k_lines[i], &e[n])) n++;
    if (ir_file_parser_finish(&p, &e[n])) n++;

    ASSERT_EQ(n, 4);
    ASSERT_EQ(p.skipped, 2);                       // NEC42 + broken address

    ASSERT_TRUE(strcmp(e[0].name, "Power") == 0);
    ASSERT_TRUE(!e[0].is_raw);
    ASSERT_EQ(e[0].msg.protocol, IR_PROTO_NEC);
    ASSERT_EQ(e[0].msg.address, 0x04);
    ASSERT_EQ(e[0].msg.command, 0x08);

    ASSERT_EQ(e[1].msg.protocol, IR_PROTO_NECEXT);
    ASSERT_EQ(e[1].msg.address, 0x87EE);           // little-endian bytes
    ASSERT_EQ(e[1].msg.command, 0xA25D);

    ASSERT_TRUE(e[2].is_raw);
    ASSERT_EQ(e[2].frequency, 38000);
    ASSERT_EQ(e[2].timing_count, 7);
    ASSERT_EQ(e[2].timings[0], 8996);
    ASSERT_EQ(e[2].timings[6], 542);

    ASSERT_EQ(e[3].msg.protocol, IR_PROTO_RC5);    // RC5X folds into RC5
    ASSERT_EQ(e[3].msg.command, 0x4A);

    // Windows line endings tolerated.
    ir_file_parser_init(&p);
    ir_file_entry_t w;
    ASSERT_TRUE(!ir_file_parser_line(&p, "name: CrLf\r", &w));
    ASSERT_TRUE(!ir_file_parser_line(&p, "type: parsed\r", &w));
    ASSERT_TRUE(!ir_file_parser_line(&p, "protocol: NEC\r", &w));
    ASSERT_TRUE(!ir_file_parser_line(&p, "address: 01 00 00 00\r", &w));
    ASSERT_TRUE(!ir_file_parser_line(&p, "command: 02 00 00 00\r", &w));
    ASSERT_TRUE(ir_file_parser_finish(&p, &w));
    ASSERT_TRUE(strcmp(w.name, "CrLf") == 0);
    ASSERT_EQ(w.msg.address, 0x01);

    // Oversized raw data caps at IR_MAX_TIMINGS, excess ignored, entry kept.
    static char big[8192];
    int off = snprintf(big, sizeof big, "data:");
    for (int i = 0; i < 600; i++) off += snprintf(big + off, sizeof big - off, " 500");
    ir_file_parser_init(&p);
    ir_file_parser_line(&p, "name: Big", &w);
    ir_file_parser_line(&p, "type: raw", &w);
    ir_file_parser_line(&p, "frequency: 38000", &w);
    ir_file_parser_line(&p, big, &w);
    ASSERT_TRUE(ir_file_parser_finish(&p, &w));
    ASSERT_EQ(w.timing_count, IR_MAX_TIMINGS);

    // Protocol name mapping directly.
    ASSERT_EQ(ir_file_protocol_from_name("Samsung32"), IR_PROTO_SAMSUNG32);
    ASSERT_EQ(ir_file_protocol_from_name("SIRC20"), IR_PROTO_SIRC20);
    ASSERT_EQ(ir_file_protocol_from_name("NEC42"), IR_PROTO_UNKNOWN);
    ASSERT_EQ(ir_file_protocol_from_name("Kaseikyo"), IR_PROTO_KASEIKYO);

    TEST_RETURN();
}
