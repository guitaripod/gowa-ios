#pragma once

#ifdef __cplusplus
extern "C" {
#endif

/** The boot harness's main (runtime/ppu/tests/boot_main.cpp), renamed on iOS: the app's own main starts UIKit and
 *  runs this on a thread of its own with the game's EBOOT.ELF as argv[1]. */
int ps3_harness_main(int argc, char** argv);

#ifdef __cplusplus
}
#endif
