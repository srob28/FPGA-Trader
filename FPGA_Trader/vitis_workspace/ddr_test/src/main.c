#include "xil_cache.h"
#include "xil_printf.h"
#include "xil_types.h"

#define DDR_BASE   0x80000000U
#define TEST_BYTES 0x08000000U
#define TEST_WORDS (TEST_BYTES / sizeof(u32))

static int test_pattern(u32 seed)
{
    volatile u32 * const ddr = (volatile u32 *)DDR_BASE;
    u32 i;

    xil_printf("Writing pattern %08x...\r\n", seed);

    for (i = 0; i < TEST_WORDS; ++i) {
        ddr[i] = (DDR_BASE + i * 4U) ^ seed;
    }

    xil_printf("Checking...\r\n");

    for (i = 0; i < TEST_WORDS; ++i) {
        u32 expected = (DDR_BASE + i * 4U) ^ seed;
        u32 actual = ddr[i];

        if (actual != expected) {
            xil_printf(
                "FAIL at %08x: expected %08x, read %08x\r\n",
                DDR_BASE + i * 4U, expected, actual);
            return 1;
        }
    }

    xil_printf("PASS\r\n");
    return 0;
}

int main(void)
{
    xil_printf("\r\nDDR test starting from local BRAM\r\n");

    Xil_DCacheDisable();

    xil_printf("Testing 0x80000000 through 0x87FFFFFF\r\n");

    if (test_pattern(0x55555555U) != 0 ||
        test_pattern(0xAAAAAAAAU) != 0) {
        xil_printf("DDR TEST FAILED\r\n");
        return 1;
    }

    xil_printf("DDR TEST PASSED: 128 MiB, two patterns\r\n");

    while (1) {
    }
}