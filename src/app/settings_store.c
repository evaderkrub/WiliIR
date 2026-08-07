// src/app/settings_store.c – /appdata/wiliir persistence over FatFs.
#include "app/settings.h"
#include "usb/usb_store.h"
#include "ff.h"

static bool ensure_data_dir(void) {
    FRESULT fr = f_mkdir("0:/appdata");
    if (fr != FR_OK && fr != FR_EXIST) return false;
    fr = f_mkdir(WILIIR_DATA_DIR);
    return fr == FR_OK || fr == FR_EXIST;
}

bool settings_load(void) {
    if (!usb_store_mounted()) return false;
    FIL f;
    if (f_open(&f, SETTINGS_PATH, FA_READ) != FR_OK) return false;
    char line[48];
    while (f_gets(line, sizeof line, &f))
        settings_parse_line(line);        // unknown/invalid lines are ignored
    f_close(&f);
    return true;
}

bool settings_save(void) {
    if (!usb_store_mounted()) return false;
    if (!ensure_data_dir()) return false;
    char buf[48];
    uint32_t n = settings_format(buf, sizeof buf);
    if (!n) return false;
    FIL f;
    if (f_open(&f, SETTINGS_PATH, FA_WRITE | FA_CREATE_ALWAYS) != FR_OK) return false;
    UINT bw = 0;
    FRESULT fr = f_write(&f, buf, n, &bw);
    f_close(&f);
    return fr == FR_OK && bw == n;
}
