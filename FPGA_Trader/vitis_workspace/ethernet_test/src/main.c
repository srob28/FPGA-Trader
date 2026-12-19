#include "xemaclite.h"
#include "xil_printf.h"
#include "xstatus.h"
#include "sleep.h"

extern XEmacLite_Config XEmacLite_ConfigTable[];

#define ETH_BASE_ADDRESS 0x40E00000U

static XEmacLite Ethernet;

int main(void)
{
    XEmacLite_Config *config;
    u16 id1, id2, status;
    int result;
    int phy_address = -1;

    xil_printf("\r\n--- Ethernet PHY test ---\r\n");

    xil_printf("Diagnostic build 1\r\n");

xil_printf("Requested base: %08x\r\n",
           (unsigned int)ETH_BASE_ADDRESS);

xil_printf("Table[0]: name pointer=%08x base=%08x MDIO=%u\r\n",
           (unsigned int)(UINTPTR)XEmacLite_ConfigTable[0].Name,
           (unsigned int)XEmacLite_ConfigTable[0].BaseAddress,
           (unsigned int)XEmacLite_ConfigTable[0].MdioInclude);

    config = XEmacLite_LookupConfig((UINTPTR)ETH_BASE_ADDRESS);

    if (config == NULL) {
        xil_printf("ERROR: EthernetLite configuration not found.\r\n");
        return 1;
    }

    if (!config->MdioInclude) {
        xil_printf("ERROR: MDIO is disabled in the hardware.\r\n");
        return 1;
    }

    result = XEmacLite_CfgInitialize(
        &Ethernet, config, config->BaseAddress);

    if (result != XST_SUCCESS) {
        xil_printf("ERROR: EthernetLite initialization failed: %d\r\n",
                   result);
        return 1;
    }

    sleep(1);

    xil_printf("Scanning PHY addresses 0 through 31...\r\n");

    for (int address = 0; address < 32; address++) {
        result = XEmacLite_PhyRead(&Ethernet, address, 2, &id1);
        if (result != XST_SUCCESS) {
            xil_printf("MDIO read failed at address %d: %d\r\n",
                       address, result);
            return 1;
        }

        result = XEmacLite_PhyRead(&Ethernet, address, 3, &id2);
        if (result != XST_SUCCESS) {
            xil_printf("MDIO read failed at address %d: %d\r\n",
                       address, result);
            return 1;
        }

        if (id1 == 0x0000 || id1 == 0xFFFF ||
            id2 == 0x0000 || id2 == 0xFFFF) {
            continue;
        }

        xil_printf("PHY found: address=%d, ID1=0x%04x, ID2=0x%04x\r\n",
                   address, (unsigned int)id1, (unsigned int)id2);

        phy_address = address;
        break;
    }

    if (phy_address < 0) {
        xil_printf("No PHY found. Check PHY clock, reset and MDIO.\r\n");
        return 1;
    }

    xil_printf("Checking link for 10 seconds...\r\n");

    for (int sample = 0; sample < 10; sample++) {
        result = XEmacLite_PhyRead(&Ethernet, phy_address, 1, &status);

        if (result == XST_SUCCESS) {
            result = XEmacLite_PhyRead(
                &Ethernet, phy_address, 1, &status);
        }

        if (result != XST_SUCCESS) {
            xil_printf("ERROR: Status read failed: %d\r\n", result);
            return 1;
        }

        xil_printf("BMSR=0x%04x  Link=%s  Auto-negotiation=%s\r\n",
                   (unsigned int)status,
                   (status & 0x0004) ? "UP" : "DOWN",
                   (status & 0x0020) ? "COMPLETE" : "NOT COMPLETE");

        sleep(1);
    }

    xil_printf("PHY test finished.\r\n");
    return 0;
}