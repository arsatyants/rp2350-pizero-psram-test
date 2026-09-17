// PSRAM detect + full-region test for the Waveshare RP2350-PiZero.
//
// CS pin confirmed via schematic: GPIO47 -> net PSRAM_CS. Chip is an
// APS6404L-compatible 8-pin QSPI PSRAM sharing the QSPI_SD0-3/SCLK bus
// with onboard flash (separate chip-select, RP2350 QMI CS1). Note: the
// stock RP2350-PiZero ships with an UNPOPULATED PSRAM pad - this only
// works if a chip has been soldered onto it.
//
// Register-poke sequence adapted from earlephilhower/arduino-pico
// cores/rp2040/psram.c. Kept in ONE translation unit deliberately: this
// exact structure (detect phase and config phase each in their own
// save_and_disable_interrupts()/restore_interrupts() scope, single file,
// no cross-TU extern call into the RAM-resident code) was proven to work
// across multiple bisection builds. A functionally-identical version split
// into a separate driver .c file + extern declaration reproducibly hung
// the board - suspected linker veneer issue specific to that combination,
// never fully root-caused since there's no SWD probe on hand to inspect
// the stuck PC. This single-file layout sidesteps it. See README.md for
// the full debugging story.
#include <stdio.h>
#include <stdint.h>
#include <stdbool.h>
#include "pico/stdlib.h"
#include "hardware/gpio.h"
#include "hardware/clocks.h"
#include "hardware/structs/qmi.h"
#include "hardware/structs/xip_ctrl.h"
#include "hardware/sync.h"

#define PSRAM_CS_PIN 47
#define PSRAM_BASE   0x11000000u
#define SPIN_LIMIT   2000000u

static bool __no_inline_not_in_flash_func(wait_while)(volatile uint32_t *reg, uint32_t mask) {
    uint32_t spins = 0;
    while ((*reg & mask) != 0) {
        if (++spins > SPIN_LIMIT) return false;
    }
    return true;
}

static uint8_t __no_inline_not_in_flash_func(run_detect)(uint8_t *kgd_out, uint8_t *eid_out) {
    qmi_hw->direct_csr = 30 << QMI_DIRECT_CSR_CLKDIV_LSB | QMI_DIRECT_CSR_EN_BITS;
    if (!wait_while(&qmi_hw->direct_csr, QMI_DIRECT_CSR_BUSY_BITS)) return 0;

    qmi_hw->direct_csr |= QMI_DIRECT_CSR_ASSERT_CS1N_BITS;
    qmi_hw->direct_tx = QMI_DIRECT_TX_OE_BITS | QMI_DIRECT_TX_IWIDTH_VALUE_Q << QMI_DIRECT_TX_IWIDTH_LSB | 0xf5;
    if (!wait_while(&qmi_hw->direct_csr, QMI_DIRECT_CSR_BUSY_BITS)) return 0;
    (void)qmi_hw->direct_rx;

    qmi_hw->direct_csr &= ~(QMI_DIRECT_CSR_ASSERT_CS1N_BITS);
    qmi_hw->direct_csr |= QMI_DIRECT_CSR_ASSERT_CS1N_BITS;

    uint8_t kgd = 0, eid = 0;
    for (size_t i = 0; i < 7; i++) {
        qmi_hw->direct_tx = (i == 0) ? 0x9f : 0xff;
        if (!wait_while(&qmi_hw->direct_csr, QMI_DIRECT_CSR_BUSY_BITS)) return 0;
        if (i == 5) kgd = qmi_hw->direct_rx;
        else if (i == 6) eid = qmi_hw->direct_rx;
        else (void)qmi_hw->direct_rx;
    }
    qmi_hw->direct_csr &= ~(QMI_DIRECT_CSR_ASSERT_CS1N_BITS | QMI_DIRECT_CSR_EN_BITS);

    *kgd_out = kgd;
    *eid_out = eid;
    return 1;
}

static uint8_t __no_inline_not_in_flash_func(run_config)(
    int divisor, int rxdelay, int max_select, int min_deselect) {

    qmi_hw->direct_csr = 10 << QMI_DIRECT_CSR_CLKDIV_LSB |
                         QMI_DIRECT_CSR_EN_BITS |
                         QMI_DIRECT_CSR_AUTO_CS1N_BITS;
    if (!wait_while(&qmi_hw->direct_csr, QMI_DIRECT_CSR_BUSY_BITS)) return 0;

    const uint CMD_QPI_EN = 0x35;
    qmi_hw->direct_tx = QMI_DIRECT_TX_NOPUSH_BITS | CMD_QPI_EN;
    if (!wait_while(&qmi_hw->direct_csr, QMI_DIRECT_CSR_BUSY_BITS)) return 0;

    qmi_hw->m[1].timing = 1 << QMI_M1_TIMING_COOLDOWN_LSB |
                          QMI_M1_TIMING_PAGEBREAK_VALUE_1024 << QMI_M1_TIMING_PAGEBREAK_LSB |
                          max_select << QMI_M1_TIMING_MAX_SELECT_LSB |
                          min_deselect << QMI_M1_TIMING_MIN_DESELECT_LSB |
                          rxdelay << QMI_M1_TIMING_RXDELAY_LSB |
                          divisor << QMI_M1_TIMING_CLKDIV_LSB;

    qmi_hw->m[1].rfmt =
        QMI_M0_RFMT_PREFIX_WIDTH_VALUE_Q << QMI_M0_RFMT_PREFIX_WIDTH_LSB |
        QMI_M0_RFMT_ADDR_WIDTH_VALUE_Q << QMI_M0_RFMT_ADDR_WIDTH_LSB |
        QMI_M0_RFMT_SUFFIX_WIDTH_VALUE_Q << QMI_M0_RFMT_SUFFIX_WIDTH_LSB |
        QMI_M0_RFMT_DUMMY_WIDTH_VALUE_Q << QMI_M0_RFMT_DUMMY_WIDTH_LSB |
        QMI_M0_RFMT_DATA_WIDTH_VALUE_Q << QMI_M0_RFMT_DATA_WIDTH_LSB |
        QMI_M0_RFMT_PREFIX_LEN_VALUE_8 << QMI_M0_RFMT_PREFIX_LEN_LSB |
        6 << QMI_M0_RFMT_DUMMY_LEN_LSB;

    qmi_hw->m[1].rcmd = 0xEB;

    qmi_hw->m[1].wfmt =
        QMI_M0_WFMT_PREFIX_WIDTH_VALUE_Q << QMI_M0_WFMT_PREFIX_WIDTH_LSB |
        QMI_M0_WFMT_ADDR_WIDTH_VALUE_Q << QMI_M0_WFMT_ADDR_WIDTH_LSB |
        QMI_M0_WFMT_SUFFIX_WIDTH_VALUE_Q << QMI_M0_WFMT_SUFFIX_WIDTH_LSB |
        QMI_M0_WFMT_DUMMY_WIDTH_VALUE_Q << QMI_M0_WFMT_DUMMY_WIDTH_LSB |
        QMI_M0_WFMT_DATA_WIDTH_VALUE_Q << QMI_M0_WFMT_DATA_WIDTH_LSB |
        QMI_M0_WFMT_PREFIX_LEN_VALUE_8 << QMI_M0_WFMT_PREFIX_LEN_LSB;

    qmi_hw->m[1].wcmd = 0x38;

    qmi_hw->direct_csr = 0;
    return 1;
}

static size_t psram_init(uint cs_pin) {
    gpio_set_function(cs_pin, GPIO_FUNC_XIP_CS1);

    uint32_t intr_stash = save_and_disable_interrupts();
    uint8_t kgd = 0, eid = 0;
    uint8_t det_ok = run_detect(&kgd, &eid);
    restore_interrupts(intr_stash);

    if (!det_ok) return (size_t)-1;
    if (kgd != 0x5D) return 0;

    size_t psram_size = 1024 * 1024;
    uint8_t size_id = eid >> 5;
    if (size_id == 4) psram_size *= 16;
    else if (eid == 0x26 || size_id == 2 || size_id == 3) psram_size *= 8;
    else if (size_id == 0) psram_size *= 2;
    else if (size_id == 1) psram_size *= 4;

    const int max_psram_freq = 109000000;
    const int clock_hz = clock_get_hz(clk_sys);
    int divisor = (clock_hz + max_psram_freq - 1) / max_psram_freq;
    if (divisor == 1 && clock_hz > 100000000) divisor = 2;
    int rxdelay = divisor;
    if (clock_hz / divisor > 100000000) rxdelay += 1;
    const int clock_period_fs = 1000000000000000ll / clock_hz;
    const int max_select = (125 * 1000000) / clock_period_fs;
    const int min_deselect = (18 * 1000000 + (clock_period_fs - 1)) / clock_period_fs - (divisor + 1) / 2;

    intr_stash = save_and_disable_interrupts();
    uint8_t cfg_ok = run_config(divisor, rxdelay, max_select, min_deselect);
    if (cfg_ok) {
        hw_set_bits(&xip_ctrl_hw->ctrl, XIP_CTRL_WRITABLE_M1_BITS);
    }
    restore_interrupts(intr_stash);

    if (!cfg_ok) return (size_t)-1;
    return psram_size;
}

static size_t test_region(volatile uint32_t *base, size_t nwords) {
    size_t errors = 0;

    for (size_t i = 0; i < nwords; i++) {
        base[i] = (uint32_t)i ^ 0xA5A5A5A5u ^ (i * 2654435761u);
    }
    __asm volatile("dsb");

    for (size_t i = 0; i < nwords; i++) {
        uint32_t expect = (uint32_t)i ^ 0xA5A5A5A5u ^ (i * 2654435761u);
        uint32_t got = base[i];
        if (got != expect) {
            errors++;
            if (errors <= 8) {
                printf("  MISMATCH @0x%08x: wrote 0x%08x read 0x%08x\n",
                       (unsigned)((uintptr_t)&base[i] - PSRAM_BASE), (unsigned)expect, (unsigned)got);
            }
        }
    }
    return errors;
}

int main(void) {
    stdio_init_all();
    for (int i = 0; i < 50 && !stdio_usb_connected(); i++) sleep_ms(100);
    sleep_ms(300);

    printf("\n=== RP2350-PiZero PSRAM test ===\n");
    printf("CS pin: GPIO%d\n", PSRAM_CS_PIN);
    stdio_flush();
    sleep_ms(50);

    size_t psram_size = psram_init(PSRAM_CS_PIN);

    if (psram_size == (size_t)-1) {
        printf("RESULT: FAIL - QMI direct-mode transfer timed out.\n");
        printf("Check: CS on GPIO%d, chip VDD/GND, DI/DO/CLK wiring to QSPI_SD0-3/QSPI_SCLK.\n", PSRAM_CS_PIN);
        while (1) { printf("halted (timeout)\n"); sleep_ms(1000); }
    }
    if (psram_size == 0) {
        printf("RESULT: FAIL - no PSRAM detected (bad KGD id on JEDEC read).\n");
        printf("Check: chip soldered correctly, CS on GPIO%d, VDD/GND, DI/DO/CLK wiring.\n", PSRAM_CS_PIN);
        while (1) { printf("halted (no chip)\n"); sleep_ms(1000); }
    }

    printf("Detected PSRAM size: %u bytes (%u MB)\n",
           (unsigned)psram_size, (unsigned)(psram_size / (1024 * 1024)));
    stdio_flush();

    volatile uint32_t *psram = (volatile uint32_t *)PSRAM_BASE;
    size_t total_words = psram_size / sizeof(uint32_t);

    printf("Running full-region write/readback test (%u words)...\n", (unsigned)total_words);
    stdio_flush();
    size_t errors = test_region(psram, total_words);

    if (errors == 0) {
        printf("RESULT: PASS - %u bytes verified, 0 errors.\n", (unsigned)psram_size);
    } else {
        printf("RESULT: FAIL - %u word mismatches out of %u.\n", (unsigned)errors, (unsigned)total_words);
    }

    while (1) {
        printf("done, idle\n");
        sleep_ms(1000);
    }
}
