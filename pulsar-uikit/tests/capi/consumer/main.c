/* Minimal consumer of the installed C API: proves the header, the .pc file and the CMake package work. */
#include <stdio.h>
#include <uikit/uikit_c.h>

int main(void) {
    if (!UIKIT_C_CHECK_ABI()) {
        fprintf(stderr, "ABI mismatch: built against %#x, library is %#x\n", UIKIT_C_ABI_VERSION, uikit_c_abi_version());
        return 1;
    }
    printf("uikit C ABI %u.%u, pulsar-uikit %s\n", uikit_c_abi_version() >> 16, uikit_c_abi_version() & 0xffff,
           uikit_version_string());
    return 0;
}
